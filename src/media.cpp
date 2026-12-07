#include "media.hpp"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <numbers>
#include <ostream>
#include <stdexcept>

namespace dancing_ninja {
namespace {

constexpr int sampleRate = 48'000;
constexpr int channels = 2;
constexpr int bytesPerFrame = channels * sizeof(float);
constexpr Microseconds tail = 750'000;

struct MenuTone { int delayMs, durationMs; double frequency; float level; };

std::vector<float> buildMenuCue(std::initializer_list<MenuTone> tones)
{
    std::vector<float> samples;
    for (const auto& tone : tones) {
        const int start = tone.delayMs * sampleRate / 1000;
        const int length = tone.durationMs * sampleRate / 1000;
        samples.resize(std::max(samples.size(), static_cast<std::size_t>(start + length)));
        const auto phase = 2 * std::numbers::pi * tone.frequency / sampleRate;
        for (int i = 0; i < length; ++i) {
            const float attack = std::min(1.0f, i / (sampleRate * .004f));
            const float decay = 1 - i / static_cast<float>(length);
            samples[start + i] += tone.level * attack * decay * decay
                * static_cast<float>(.86 * std::sin(phase * i) + .14 * std::sin(phase * i * 2));
        }
    }
    return samples;
}

void check(int code, const char* operation)
{
    if (code >= 0) return;
    std::array<char, AV_ERROR_MAX_STRING_SIZE> message{};
    av_strerror(code, message.data(), message.size());
    throw std::runtime_error(std::string(operation) + ": " + message.data());
}

std::runtime_error sdlError(const char* operation)
{
    return std::runtime_error(std::string(operation) + ": " + SDL_GetError());
}

void closeFormat(AVFormatContext* value) { avformat_close_input(&value); }
void freeCodec(AVCodecContext* value) { avcodec_free_context(&value); }
void freeFrame(AVFrame* value) { av_frame_free(&value); }
void freePacket(AVPacket* value) { av_packet_free(&value); }
void freeResampler(SwrContext* value) { swr_free(&value); }
void freeFilterGraph(AVFilterGraph* value) { avfilter_graph_free(&value); }

using Format = std::unique_ptr<AVFormatContext, decltype(&closeFormat)>;

Format openMedia(const std::filesystem::path& path, const char* picture = nullptr)
{
    AVDictionary* options{};
    av_dict_set(&options, "protocol_whitelist", "file", 0);
    av_dict_set(&options, "format_whitelist",
        picture ? picture : "avi,mov,matroska,webm,ogg,wav,mp3,mpeg,mpegts,flac,aac,asf,flv,aiff", 0);
    AVFormatContext* raw{};
    const auto name = path.u8string();
    const auto* input = picture ? av_find_input_format(picture) : nullptr;
    const auto result = avformat_open_input(&raw, reinterpret_cast<const char*>(name.c_str()), input, &options);
    av_dict_free(&options);
    Format format(raw, closeFormat);
    check(result, "Open media");
    return format;
}

class Decoder {
public:
    Decoder(const std::filesystem::path& path, AVMediaType type, const char* picture = nullptr)
        : format_(openMedia(path, picture))
    {
        check(avformat_find_stream_info(format_.get(), nullptr), "Read stream info");
        const AVCodec* codec{};
        index_ = av_find_best_stream(format_.get(), type, -1, -1, &codec, 0);
        check(index_, "Find media stream");
        codec_.reset(avcodec_alloc_context3(codec));
        if (!codec_ || !packet_ || !frame_) throw std::bad_alloc();
        check(avcodec_parameters_to_context(codec_.get(), stream().codecpar), "Copy stream parameters");
        codec_->thread_count = type == AVMEDIA_TYPE_VIDEO ? 2 : 1;
        if (picture) codec_->max_pixels = 8'192LL * 512;
        check(avcodec_open2(codec_.get(), codec, nullptr), "Open decoder");
    }

    const AVStream& stream() const { return *format_->streams[index_]; }

    void seekNear(Microseconds at)
    {
        if (at <= 0 || stream().start_time == AV_NOPTS_VALUE) return;
        const auto pts = stream().start_time + av_rescale_q(at, AVRational{1, 1'000'000}, stream().time_base);
        if (av_seek_frame(format_.get(), index_, pts, AVSEEK_FLAG_BACKWARD) >= 0)
            avcodec_flush_buffers(codec_.get());
    }

    template <class Consume>
    void run(Consume consume)
    {
        const auto receive = [&]() {
            for (;;) {
                const auto result = avcodec_receive_frame(codec_.get(), frame_.get());
                if (result == AVERROR(EAGAIN) || result == AVERROR_EOF) return true;
                check(result, "Decode frame");
                const bool more = consume(*frame_);
                av_frame_unref(frame_.get());
                if (!more) return false;
            }
        };
        for (;;) {
            const auto result = av_read_frame(format_.get(), packet_.get());
            if (result == AVERROR_EOF) break;
            check(result, "Read packet");
            if (packet_->stream_index == index_) {
                check(avcodec_send_packet(codec_.get(), packet_.get()), "Send packet");
                if (!receive()) return;
            }
            av_packet_unref(packet_.get());
        }
        check(avcodec_send_packet(codec_.get(), nullptr), "Flush decoder");
        receive();
    }

private:
    Format format_;
    std::unique_ptr<AVCodecContext, decltype(&freeCodec)> codec_{nullptr, freeCodec};
    std::unique_ptr<AVPacket, decltype(&freePacket)> packet_{av_packet_alloc(), freePacket};
    std::unique_ptr<AVFrame, decltype(&freeFrame)> frame_{av_frame_alloc(), freeFrame};
    int index_{};
};

struct SampleRange {
    Microseconds start{}, length{};
    const std::atomic_bool& cancel;
};

std::vector<float> decodeAudio(const std::filesystem::path& file, std::optional<SampleRange> range = {})
{
    Decoder decoder(file, AVMEDIA_TYPE_AUDIO);
    const AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    std::unique_ptr<SwrContext, decltype(&freeResampler)> resampler{nullptr, freeResampler};
    std::vector<float> samples;
    const auto firstFrame = range ? static_cast<std::size_t>(range->start * sampleRate / 1'000'000) : 0;
    const auto endFrame = range ? firstFrame + static_cast<std::size_t>(range->length * sampleRate / 1'000'000) : 0;
    std::size_t decoded{};
    std::vector<float> chunk;
    const auto convert = [&](const uint8_t** input, int frames) {
        const int capacity = swr_get_out_samples(resampler.get(), frames);
        check(capacity, "Size resample buffer");
        if (static_cast<std::size_t>(capacity) * channels + samples.size() > 10ULL * 60 * sampleRate * channels)
            throw std::runtime_error("Audio exceeds the prototype's 10 minute PCM limit");
        auto& buffer = range ? chunk : samples;
        const auto start = range ? 0 : samples.size();
        buffer.resize(start + capacity * channels);
        auto* output = reinterpret_cast<uint8_t*>(buffer.data() + start);
        const int count = swr_convert(resampler.get(), &output, capacity, input, frames);
        check(count, "Resample audio");
        if (range) {
            const auto begin = std::max(firstFrame, decoded);
            const auto end = std::min(endFrame, decoded + count);
            if (end > begin)
                samples.insert(samples.end(), chunk.begin() + (begin - decoded) * channels,
                               chunk.begin() + (end - decoded) * channels);
            decoded += count;
        } else {
            samples.resize(start + count * channels);
        }
    };
    decoder.run([&](const AVFrame& frame) {
        if (range && range->cancel.load(std::memory_order_relaxed)) return false;
        if (!resampler) {
            SwrContext* raw{};
            // FFmpeg 5 takes mutable layout pointers.
            AVChannelLayout source{};
            AVChannelLayout destination{};
            check(av_channel_layout_copy(&source, &frame.ch_layout), "Read audio channels");
            av_channel_layout_copy(&destination, &stereo);
            const int result = swr_alloc_set_opts2(&raw, &destination, AV_SAMPLE_FMT_FLT, sampleRate,
                &source, static_cast<AVSampleFormat>(frame.format), frame.sample_rate, 0, nullptr);
            av_channel_layout_uninit(&source);
            av_channel_layout_uninit(&destination);
            resampler.reset(raw);
            check(result, "Configure resampler");
            check(swr_init(resampler.get()), "Open resampler");
        }
        const int planes = av_sample_fmt_is_planar(static_cast<AVSampleFormat>(frame.format))
            ? frame.ch_layout.nb_channels : 1;
        std::vector<const uint8_t*> input(frame.extended_data, frame.extended_data + planes);
        convert(input.data(), frame.nb_samples);
        return !range || decoded < endFrame;
    });
    if (range && range->cancel.load(std::memory_order_relaxed)) return {};
    if (resampler && (!range || decoded < endFrame)) convert(nullptr, 0);
    if (samples.empty()) throw std::runtime_error("Audio is empty");
    return samples;
}

std::vector<float> stretchTempo(std::span<const float> samples, int rate)
{
    std::unique_ptr<AVFilterGraph, decltype(&freeFilterGraph)> graph(avfilter_graph_alloc(), freeFilterGraph);
    std::unique_ptr<AVFrame, decltype(&freeFrame)> input(av_frame_alloc(), freeFrame), output(av_frame_alloc(), freeFrame);
    if (!graph || !input || !output) throw std::bad_alloc();
    graph->nb_threads = 1;
    const auto makeFilter = [&](const char* type, const char* args) {
        const auto* filter = avfilter_get_by_name(type);
        if (!filter) throw std::runtime_error(std::string("FFmpeg filter unavailable: ") + type);
        AVFilterContext* context{};
        check(avfilter_graph_create_filter(&context, filter, type, args, nullptr, graph.get()), "Create audio filter");
        return context;
    };
    const auto hz = std::to_string(sampleRate);
    const auto sourceArgs = "time_base=1/" + hz + ":sample_rate=" + hz + ":sample_fmt=flt:channel_layout=stereo";
    const auto tempoArgs = "tempo=0." + std::to_string(rate);
    auto* source = makeFilter("abuffer", sourceArgs.c_str());
    auto* tempo = makeFilter("atempo", tempoArgs.c_str());
    auto* sink = makeFilter("abuffersink", nullptr);
    check(avfilter_link(source, 0, tempo, 0), "Connect tempo filter input");
    check(avfilter_link(tempo, 0, sink, 0), "Connect tempo filter output");
    check(avfilter_graph_config(graph.get(), nullptr), "Configure tempo filter");

    const auto total = samples.size() / channels;
    const auto target = static_cast<std::size_t>(av_rescale(total, 100, rate)) * channels;
    std::vector<float> stretched;
    stretched.reserve(target);
    const auto drain = [&] {
        while (true) {
            const int status = av_buffersink_get_frame(sink, output.get());
            if (status == AVERROR_EOF || status == AVERROR(EAGAIN)) return;
            check(status, "Read stretched audio");
            const auto count = std::min(target - stretched.size(), static_cast<std::size_t>(output->nb_samples) * channels);
            const auto* data = reinterpret_cast<const float*>(output->data[0]);
            stretched.insert(stretched.end(), data, data + count);
            av_frame_unref(output.get());
        }
    };
    constexpr int chunkFrames = 4096;
    // Give even a very short seek enough input for the overlap window.
    const auto filterFrames = std::max(total, static_cast<std::size_t>(chunkFrames));
    for (std::size_t first = 0; first < filterFrames; first += chunkFrames) {
        input->nb_samples = static_cast<int>(std::min<std::size_t>(chunkFrames, filterFrames - first));
        input->format = AV_SAMPLE_FMT_FLT;
        input->sample_rate = sampleRate;
        input->ch_layout = AV_CHANNEL_LAYOUT_STEREO;
        input->pts = static_cast<std::int64_t>(first);
        check(av_frame_get_buffer(input.get(), 0), "Allocate tempo input");
        const auto count = std::min(static_cast<std::size_t>(input->nb_samples), total - first);
        std::memcpy(input->data[0], samples.data() + first * channels, count * bytesPerFrame);
        std::memset(input->data[0] + count * bytesPerFrame, 0, (input->nb_samples - count) * bytesPerFrame);
        check(av_buffersrc_add_frame(source, input.get()), "Feed tempo filter");
        drain();
    }
    check(av_buffersrc_add_frame(source, nullptr), "Finish tempo filter");
    drain();
    // WSOLA can end within a fragment of the nominal duration. Keep the queue
    // length tied to chart time by trimming or padding the end at sample precision.
    stretched.resize(target);
    return stretched;
}

Microseconds framesToTime(int frames)
{
    return static_cast<Microseconds>(frames) * 1'000'000 / sampleRate;
}

using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;

Surface rgbaImage(const AVFrame& frame, int width, int height, int filter)
{
    Surface image(SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
    if (!image) throw sdlError("Create image surface");
    std::unique_ptr<SwsContext, decltype(&sws_freeContext)> scale(
        sws_getContext(frame.width, frame.height, static_cast<AVPixelFormat>(frame.format),
                       width, height, AV_PIX_FMT_RGBA, filter, nullptr, nullptr, nullptr),
        sws_freeContext);
    if (!scale) throw std::runtime_error("Convert image colors");
    uint8_t* output[] = {static_cast<uint8_t*>(image->pixels), nullptr, nullptr, nullptr};
    int pitches[] = {image->pitch, 0, 0, 0};
    check(sws_scale(scale.get(), frame.data, frame.linesize, 0, frame.height, output, pitches), "Convert image");
    return image;
}

}  // namespace

void printFFmpegLicenses(std::ostream& output)
{
    output << "libavcodec " << avcodec_license() << '\n'
           << "libavfilter " << avfilter_license() << '\n'
           << "libavformat " << avformat_license() << '\n'
           << "libavutil " << avutil_license() << '\n'
           << "libswresample " << swresample_license() << '\n'
           << "libswscale " << swscale_license() << '\n';
}

SDL_Surface* decodeArtwork(const std::filesystem::path& file, int maxSize)
{
    if (std::filesystem::file_size(file) > 32 * 1024 * 1024)
        throw std::runtime_error("Artwork exceeds 32 MiB");
    auto ext = file.extension().string();
    std::ranges::transform(ext, ext.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    const char* format = ext == ".png" ? "png_pipe" : ext == ".bmp" ? "bmp_pipe"
        : ext == ".webp" ? "webp_pipe" : "jpeg_pipe";
    Decoder decoder(file, AVMEDIA_TYPE_VIDEO, format);
    Surface image(nullptr, SDL_DestroySurface);
    decoder.run([&](const AVFrame& frame) {
        if (frame.width < 1 || frame.height < 1) return false;
        const double downscale = std::min(1.0, static_cast<double>(maxSize) / std::max(frame.width, frame.height));
        image = rgbaImage(frame, std::max(1, static_cast<int>(frame.width * downscale)),
                          std::max(1, static_cast<int>(frame.height * downscale)), SWS_BILINEAR);
        return false;
    });
    return image.release();
}

Microseconds probeAudioDuration(const std::filesystem::path& file)
{
    const auto format = openMedia(file);
    const auto audioStream = [&]() -> const AVStream* {
        const auto index = av_find_best_stream(format.get(), AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
        return index >= 0 ? format->streams[index] : nullptr;
    };
    const auto streamLength = [](const AVStream* stream) -> Microseconds {
        return stream && stream->duration > 0
            ? av_rescale_q(stream->duration, stream->time_base, AVRational{1, AV_TIME_BASE}) : 0;
    };
    if (const auto duration = streamLength(audioStream())) return duration;
    check(avformat_find_stream_info(format.get(), nullptr), "Read stream info");
    const auto* stream = audioStream();
    if (const auto duration = streamLength(stream)) return duration;
    return stream ? std::max<Microseconds>(0, format->duration) : 0;
}

SDL_Surface* decodeSpriteSheet(const std::filesystem::path& file, int atlasWidth, int atlasHeight)
{
    if (std::filesystem::file_size(file) > 32 * 1024 * 1024)
        throw std::runtime_error("Sprite sheet exceeds 32 MiB");
    Decoder decoder(file, AVMEDIA_TYPE_VIDEO, file.extension() == ".png" ? "png_pipe" : "bmp_pipe");
    Surface image(nullptr, SDL_DestroySurface);
    decoder.run([&](const AVFrame& frame) {
        if (atlasWidth && (frame.width != atlasWidth || frame.height != atlasHeight))
            throw std::runtime_error("Unexpected noteskin atlas size");
        if (!atlasWidth && (frame.height < 1 || frame.height > 512 || frame.width > 8192
            || frame.width < frame.height || frame.width % frame.height != 0))
            throw std::runtime_error("Expected a horizontal strip of square sprite frames");
        image = rgbaImage(frame, frame.width, frame.height, SWS_POINT);
        return false;
    });
    if (!image) throw std::runtime_error("Empty sprite sheet");
    return image.release();
}

Audio::Audio(const std::filesystem::path& file, Microseconds firstNote, int rate)
    : lead_(std::max<Microseconds>(1'500'000, -firstNote + 1'000'000)), rate_(rate)
{
    if (lead_ > 30'000'000) throw std::runtime_error("First note is too far before the music");
    queue(decodeAudio(file));
}

std::vector<float> Audio::decode(const std::filesystem::path& file)
{
    return decodeAudio(file);
}

Audio::Audio(const std::vector<float>& decoded, Microseconds from, Microseconds to, int rate, AudioCountIn countIn)
    : lead_(std::max<Microseconds>(0, -from)), origin_(std::max<Microseconds>(0, from)), rate_(rate)
{
    if (to <= origin_ || lead_ > 30'000'000)
        throw std::runtime_error("Invalid practice audio range");
    const auto index = [&](Microseconds at) {
        return std::min(static_cast<std::size_t>(at * sampleRate / 1'000'000) * channels, decoded.size());
    };
    const auto begin = decoded.begin() + index(origin_);
    const auto end = decoded.begin() + index(to);
    if (begin == end) throw std::runtime_error("Practice point is beyond the audio");
    queue(std::vector<float>(begin, end), countIn);
}

Audio::Audio(Microseconds beatPeriod, int beats) : lead_(1'500'000)
{
    if (beats < 1 || beatPeriod < 40'000 || beatPeriod > 600'000'000 / beats)
        throw std::runtime_error("Invalid click track length");
    const auto frames = beatPeriod * beats * sampleRate / 1'000'000;
    std::vector<float> samples(frames * channels);
    constexpr int clickFrames = sampleRate * 40 / 1000;
    for (int beat = 0; beat < beats; ++beat) {
        const auto start = beat * beatPeriod * sampleRate / 1'000'000;
        const auto pitch = beat % 4 == 0 ? 1350.0 : 960.0;
        for (int i = 0; i < clickFrames; ++i) {
            const double time = static_cast<double>(i) / sampleRate;
            const double attack = std::min(1.0, time * 1000.0);
            const double envelope = 0.56 * attack * std::exp(-90.0 * time);
            const auto sample = static_cast<float>(envelope * std::sin(2 * std::numbers::pi * pitch * time));
            const auto frame = (start + i) * channels;
            samples[frame] = samples[frame + 1] = sample;
        }
    }
    queue(std::move(samples));
}

std::vector<float> Audio::lessonBeat(Microseconds beatPeriod, int beats)
{
    if (beats < 1 || beatPeriod < 40'000 || beatPeriod > 600'000'000 / beats)
        throw std::runtime_error("Invalid lesson beat length");
    const auto frames = beatPeriod * beats * sampleRate / 1'000'000;
    std::vector<float> samples(frames * channels);
    constexpr double turn = 2 * std::numbers::pi;
    const auto voice = [](float seconds, const auto& sample) {
        std::vector<float> pcm(static_cast<std::size_t>(seconds * sampleRate));
        for (std::size_t i = 0; i < pcm.size(); ++i) {
            const double t = static_cast<double>(i) / sampleRate;
            const auto fade = std::clamp((seconds - t) * 200, 0.0, 1.0);
            pcm[i] = static_cast<float>(sample(t) * fade);
        }
        return pcm;
    };
    const auto kick = voice(.29f, [=](double t) {
        // A short pitch drop produces the drum attack without a metronome click.
        const double phase = turn * (53 * t + 3.2 * (1 - std::exp(-40 * t)));
        return std::min(1.0, t * 380) * std::exp(-16 * t) * (.9 * std::sin(phase) + .1 * std::sin(2 * phase));
    });
    const auto percussion = [&](float length, double decay, bool clap) {
        std::uint32_t random = 0x7a2152b1u;
        double smooth = 0;
        return voice(length, [&](double t) {
            random = 1664525u * random + 1013904223u;
            const double noise = static_cast<double>(random >> 8) / 8'388'608 - 1;
            smooth += (noise - smooth) * (clap ? .09 : .22);
            const double signal = clap ? smooth * 2.5 + .18 * std::sin(170 * turn * t) : noise - smooth;
            return signal * std::min(1.0, t * 650) * std::exp(-decay * t);
        });
    };
    const auto clap = percussion(.16f, 29, true);
    const auto hat = percussion(.08f, 65, false);
    constexpr std::array roots{55.0, 55.0, 65.4064, 48.9994};
    std::array<std::vector<float>, roots.size()> bass;
    const auto bassLength = static_cast<float>(std::min(.23, beatPeriod * .42 / 1'000'000));
    for (std::size_t bar = 0; bar < roots.size(); ++bar) {
        bass[bar] = voice(bassLength, [=](double t) {
            const auto phase = turn * roots[bar] * t;
            const double tone = .62 * std::sin(phase) + .27 * std::sin(phase * 2) + .11 * std::sin(phase * 3);
            return tone * std::min(1.0, t * 130) * std::exp(-8 * t);
        });
    }
    const auto mix = [&](Microseconds at, const std::vector<float>& pcm, float level, float pan = 0.0f) {
        const auto first = at * sampleRate / 1'000'000;
        const auto count = std::min(static_cast<std::size_t>(frames - first), pcm.size());
        for (std::size_t i = 0; i < count; ++i) {
            const auto frame = (static_cast<std::size_t>(first) + i) * channels;
            samples[frame] += pcm[i] * level * (1 - pan);
            samples[frame + 1] += pcm[i] * level * (1 + pan);
        }
    };
    for (int beat = 0; beat < beats; ++beat) {
        const auto at = beatPeriod * beat;
        const auto offbeat = at + beatPeriod / 2;
        mix(at, kick, beat % 4 == 0 ? .64f : .54f);
        if (beat % 2) mix(at, clap, .27f);
        if (beat < 4) continue;
        mix(offbeat, bass[(beat / 4 - 1) % bass.size()], .38f);
        mix(offbeat, hat, .105f, beat % 2 ? .2f : -.2f);
    }
    return samples;
}

void Audio::queue(std::vector<float> samples, AudioCountIn countIn)
{
    if (rate_ < 50 || rate_ > 100) throw std::runtime_error("Invalid song tempo");
    duration_ = origin_ + framesToTime(static_cast<int>(samples.size() / channels));
    if (rate_ != 100) samples = stretchTempo(samples, rate_);
    const auto silenceFrames = [&](Microseconds time) {
        return static_cast<int>(av_rescale(time, sampleRate * 100LL, 1'000'000LL * rate_));
    };
    const int leadFrames = silenceFrames(lead_), tailFrames = silenceFrames(tail);
    const int leadBytes = leadFrames * bytesPerFrame, tailBytes = tailFrames * bytesPerFrame;
    const int musicBytes = static_cast<int>(samples.size() * sizeof(float));
    std::vector<float> lead(leadFrames * channels);
    if (leadFrames && countIn.beatPeriod > 0) {
        const auto pulse = buildMenuCue({{0, 105, 105.0, .36f}});
        for (auto at = countIn.firstBeat - countIn.beatPeriod; at >= -lead_; at -= countIn.beatPeriod) {
            const int start = silenceFrames(lead_ + at);
            const int count = std::min(leadFrames - start, static_cast<int>(pulse.size()));
            for (int i = 0; i < count; ++i) {
                const int frame = (start + i) * channels;
                lead[frame] = lead[frame + 1] = pulse[i];
            }
        }
    }
    const std::vector<float> silence(tailFrames * channels);
    const SDL_AudioSpec input{SDL_AUDIO_F32, channels, sampleRate};
    std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)> stream(
        SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &input, nullptr, nullptr),
        SDL_DestroyAudioStream);
    if (!stream) throw sdlError("Open audio device");
    SDL_AudioSpec device{};
    int frames{};
    if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream.get()), &device, &frames)
        && device.freq > 0)
        deviceDelay_ = static_cast<Microseconds>(frames) * 1'000'000 / device.freq;
    totalBytes_ = leadBytes + musicBytes + tailBytes;
    if ((leadBytes && !SDL_PutAudioStreamData(stream.get(), lead.data(), leadBytes))
        || !SDL_PutAudioStreamData(stream.get(), samples.data(), musicBytes)
        || !SDL_PutAudioStreamData(stream.get(), silence.data(), tailBytes)
        || !SDL_FlushAudioStream(stream.get()))
        throw sdlError("Queue audio");
    stream_ = stream.release();
}

void MenuAudio::play(MenuCue cue, int volume)
{
    if (volume <= 0 || unavailable_) return;
    static const std::array sounds{
        buildMenuCue({{0, 75, 523.25, .22f}, {44, 102, 783.99, .24f}}),
        buildMenuCue({{0, 68, 587.33, .19f}, {38, 92, 392.00, .22f}}),
        buildMenuCue({{0, 52, 659.25, .16f}}),
    };
    if (!stream_) {
        const SDL_AudioSpec spec{SDL_AUDIO_F32, 1, sampleRate};
        stream_.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr));
        if (!stream_ || !SDL_ResumeAudioStreamDevice(stream_.get())) {
            stream_.reset();
            unavailable_ = true;
            return;
        }
    }
    const auto& samples = sounds[static_cast<int>(cue)];
    SDL_SetAudioStreamGain(stream_.get(), volume * .01f);
    SDL_ClearAudioStream(stream_.get());
    SDL_PutAudioStreamData(stream_.get(), samples.data(), static_cast<int>(samples.size() * sizeof(float)));
    SDL_FlushAudioStream(stream_.get());
}

void MenuAudio::reset()
{
    stream_.reset();
    unavailable_ = false;
}

Audio::~Audio() { stop(); }

void Audio::stop()
{
    if (stream_) SDL_DestroyAudioStream(stream_);
    stream_ = nullptr;
    paused_ = false;
}

void Audio::setVolume(int percent)
{
    if (!SDL_SetAudioStreamGain(stream_, percent / 100.0f)) throw sdlError("Set audio volume");
}

void Audio::start()
{
    anchor_ = origin_ - lead_ - mediaDelta(deviceDelay_);
    anchorTime_ = SDL_GetTicksNS();
    previousQueue_ = totalBytes_;
    if (!SDL_ResumeAudioStreamDevice(stream_)) throw sdlError("Start audio");
}

void Audio::pause()
{
    const auto now = SDL_GetTicksNS();
    update(now);
    if (!SDL_PauseAudioStreamDevice(stream_)) throw sdlError("Pause audio");
    anchor_ = position(now);
    anchorTime_ = now;
    paused_ = true;
}

void Audio::resume()
{
    if (!SDL_ResumeAudioStreamDevice(stream_)) throw sdlError("Resume audio");
    anchorTime_ = SDL_GetTicksNS();
    paused_ = false;
}

Microseconds Audio::position(Uint64 timestamp) const
{
    if (paused_) return anchor_;
    const auto delta = static_cast<Microseconds>(timestamp / 1000)
        - static_cast<Microseconds>(anchorTime_ / 1000);
    return anchor_ + mediaDelta(delta);
}

void Audio::update(Uint64 now)
{
    if (paused_) return;
    const auto queued = SDL_GetAudioStreamQueued(stream_);
    if (queued < 0) throw sdlError("Read audio queue");
    if (queued == previousQueue_) return;
    const auto observed = origin_ + mediaDelta(framesToTime((totalBytes_ - queued) / bytesPerFrame))
        - lead_ - mediaDelta(deviceDelay_);
    const auto projected = position(now);
    // The queue moves in device-sized bursts. Smooth their phase error while
    // preserving a monotonic clock for event timestamps and rendering.
    const auto correction = std::clamp<Microseconds>((observed - projected) / 8, -2'000, 2'000);
    anchor_ = std::max(anchor_, projected + correction);
    anchorTime_ = now;
    previousQueue_ = queued;
}

bool Audio::ended() const
{
    return previousQueue_ == 0 && position(SDL_GetTicksNS()) >= duration_ + tail;
}

SongPreview::~SongPreview()
{
    cancel_.store(true, std::memory_order_relaxed);
}

SongPreview::Assets SongPreview::load(const Song& song, bool withAudio, const std::atomic_bool& cancel)
{
    Assets result;
    for (const auto& path : song.previewArtwork) {
        if (cancel.load(std::memory_order_relaxed)) return result;
        if (path.empty()) continue;
        try {
            result.image.reset(decodeArtwork(path));
            if (result.image) break;
        } catch (const std::exception&) {
            // Try the next image when the pack's preferred art is unreadable.
        }
    }
    if (!withAudio || cancel.load(std::memory_order_relaxed)) return result;
    const auto length = std::min<Microseconds>(song.sampleLength, 30'000'000);
    try {
        if (song.sampleStart > 600'000'000) throw std::runtime_error("Preview start outside audio range");
        result.samples = decodeAudio(song.music, SampleRange{song.sampleStart, length, cancel});
    } catch (const std::exception&) {
        if (song.sampleStart > 0 && !cancel.load(std::memory_order_relaxed)) {
            try {
                result.samples = decodeAudio(song.music, SampleRange{0, length, cancel});
            } catch (const std::exception&) {}
        }
    }
    const auto frames = result.samples.size() / channels;
    const auto fade = std::min<std::size_t>(frames / 2, sampleRate / 12);
    for (std::size_t frame = 0; frame < fade; ++frame) {
        const auto gain = static_cast<float>(frame) / fade;
        for (int channel = 0; channel < channels; ++channel) {
            result.samples[frame * channels + channel] *= gain;
            result.samples[(frames - 1 - frame) * channels + channel] *= gain;
        }
    }
    return result;
}

const SongPreview::Cached* SongPreview::cached(const Song* song) const
{
    const auto entry = std::ranges::find(cache_, song, &Cached::song);
    return song && entry != cache_.end() ? &*entry : nullptr;
}

SDL_Texture* SongPreview::artwork() const
{
    const auto* entry = cached(selected_);
    return entry ? entry->image.get() : nullptr;
}

void SongPreview::silence()
{
    stream_.reset();
    sampleCursor_ = 0;
}

void SongPreview::play(const std::vector<float>& samples, int volume)
{
    const bool opening = !stream_;
    if (opening) {
        const SDL_AudioSpec spec{SDL_AUDIO_F32, channels, sampleRate};
        stream_.reset(SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr));
        if (!stream_ || !SDL_SetAudioStreamGain(stream_.get(), volume * .004f)) throw sdlError("Open preview audio");
    }
    const int queued = SDL_GetAudioStreamQueued(stream_.get());
    if (queued < 0) throw sdlError("Read preview queue");
    if (queued < sampleRate * bytesPerFrame / 10) {
        constexpr auto chunk = static_cast<std::size_t>(sampleRate * channels / 4);
        const auto count = std::min(chunk, samples.size() - sampleCursor_);
        if (!SDL_PutAudioStreamData(stream_.get(), samples.data() + sampleCursor_, static_cast<int>(count * sizeof(float))))
            throw sdlError("Queue preview audio");
        sampleCursor_ = (sampleCursor_ + count) % samples.size();
    }
    if (opening && !SDL_ResumeAudioStreamDevice(stream_.get())) throw sdlError("Start preview audio");
}

void SongPreview::update(SDL_Renderer* renderer, const std::array<const Song*, 3>& songs, bool audible, int volume)
{
    const auto wanted = [&](const Song* song) { return song && std::ranges::find(songs, song) != songs.end(); };
    if (songs.front() != selected_) {
        selected_ = songs.front();
        sampleCursor_ = 0;
        audioFailed_ = false;
        if (stream_ && !SDL_ClearAudioStream(stream_.get())) silence();
    }
    if (!audible || volume <= 0) silence();
    for (auto& entry : cache_)
        if (entry.song && !wanted(entry.song)) entry = {};

    if (task_.valid() && task_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const auto vacant = std::ranges::find(cache_, nullptr, &Cached::song);
        const bool keeping = wanted(pending_) && !cancel_.load(std::memory_order_relaxed) && vacant != cache_.end();
        try {
            auto next = task_.get();
            if (keeping) {
                if (next.image) {
                    vacant->image.reset(SDL_CreateTextureFromSurface(renderer, next.image.get()));
                    if (vacant->image) SDL_SetTextureScaleMode(vacant->image.get(), SDL_SCALEMODE_LINEAR);
                }
                vacant->samples = std::move(next.samples);
            }
        } catch (const std::exception&) {
            // An unreadable preview must not interrupt navigation.
        }
        if (keeping) vacant->song = pending_;
        pending_ = nullptr;
    }
    if (task_.valid()) {
        if (!wanted(pending_) || (selected_ && selected_ != pending_ && !cached(selected_)))
            cancel_.store(true, std::memory_order_relaxed);
    } else {
        const auto next = std::ranges::find_if(songs, [&](const auto* song) { return song && !cached(song); });
        if (next != songs.end()) {
            const auto* song = *next;
            cancel_.store(false, std::memory_order_relaxed);
            try {
                task_ = std::async(std::launch::async, [this, song, volume] { return load(*song, volume > 0, cancel_); });
                pending_ = song;
            } catch (const std::system_error&) {
                // Preview is optional if the worker cannot be started.
                if (const auto vacant = std::ranges::find(cache_, nullptr, &Cached::song); vacant != cache_.end())
                    vacant->song = song;
            }
        }
    }
    const auto* entry = cached(selected_);
    if (audible && volume > 0 && !audioFailed_ && entry && !entry->samples.empty()) {
        try {
            play(entry->samples, volume);
        } catch (const std::exception&) {
            silence();
            audioFailed_ = true;
        }
    }
}

Video::Video(const std::filesystem::path& file, Microseconds start)
    : worker_([this, file, start]() {
        try {
            decode(file, start);
        } catch (const std::exception& failure) {
            std::lock_guard guard(mutex_);
            error_ = failure.what();
        }
    })
{
}

Video::~Video()
{
    {
        std::lock_guard guard(mutex_);
        stop_ = true;
    }
    changed_.notify_one();
    worker_.join();
}

bool Video::take(Microseconds at, VideoFrame& frame)
{
    std::lock_guard guard(mutex_);
    int available{};
    while (!queue_.empty() && queue_.front().at <= at) {
        frame = std::move(queue_.front());
        queue_.pop_front();
        ++available;
    }
    if (available > 0) {
        dropped_ += available - 1;
        changed_.notify_one();
    }
    return available > 0;
}

std::string Video::error()
{
    std::lock_guard guard(mutex_);
    return error_;
}

Video::Stats Video::stats() const
{
    std::lock_guard guard(mutex_);
    return {decoded_, dropped_, static_cast<int>(queue_.size())};
}

void Video::decode(const std::filesystem::path& file, Microseconds start)
{
    Decoder decoder(file, AVMEDIA_TYPE_VIDEO);
    const auto cutoff = std::max<Microseconds>(0, start - 200'000);
    decoder.seekNear(cutoff);
    std::unique_ptr<SwsContext, decltype(&sws_freeContext)> scaler{nullptr, sws_freeContext};
    const auto& stream = decoder.stream();
    const double fps = stream.avg_frame_rate.num > 0 ? av_q2d(stream.avg_frame_rate) : 30.0;
    auto origin = stream.start_time;
    Microseconds prior = -1;
    int index{};
    decoder.run([&](const AVFrame& frame) {
        {
            std::unique_lock lock(mutex_);
            changed_.wait(lock, [&] { return stop_ || queue_.size() < 8; });
            if (stop_) return false;
        }
        if (frame.width < 2 || frame.height < 2) throw std::runtime_error("Invalid video size");
        VideoFrame output;
        const auto pts = frame.best_effort_timestamp;
        if (origin == AV_NOPTS_VALUE && pts != AV_NOPTS_VALUE) origin = pts;
        output.at = pts != AV_NOPTS_VALUE && origin != AV_NOPTS_VALUE
            ? av_rescale_q(pts - origin, stream.time_base, AVRational{1, 1'000'000})
            : static_cast<Microseconds>(index * 1'000'000.0 / fps);
        output.at = std::max(prior + 1, output.at);
        prior = output.at;
        ++index;
        if (output.at < cutoff) return true;

        const auto factor = std::min({1.0, 960.0 / frame.width, 540.0 / frame.height});
        output.width = std::max(2, static_cast<int>(frame.width * factor) & ~1);
        output.height = std::max(2, static_cast<int>(frame.height * factor) & ~1);
        scaler.reset(sws_getCachedContext(scaler.release(), frame.width, frame.height,
            static_cast<AVPixelFormat>(frame.format), output.width, output.height,
            AV_PIX_FMT_YUV420P, SWS_BILINEAR, nullptr, nullptr, nullptr));
        if (!scaler) throw std::runtime_error("Cannot initialize video scaler");
        const auto ySize = output.width * output.height;
        output.pixels.resize(ySize + ySize / 2);
        uint8_t* planes[] = {output.pixels.data(), output.pixels.data() + ySize,
                            output.pixels.data() + ySize + ySize / 4, nullptr};
        const int pitch[] = {output.width, output.width / 2, output.width / 2, 0};
        check(sws_scale(scaler.get(), frame.data, frame.linesize, 0, frame.height, planes, pitch),
              "Convert video frame");
        std::lock_guard guard(mutex_);
        queue_.push_back(std::move(output));
        ++decoded_;
        return true;
    });
}

}  // namespace dancing_ninja
