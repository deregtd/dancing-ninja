#pragma once

#include "chart.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <future>
#include <iosfwd>
#include <memory>
#include <mutex>
#include <thread>

namespace dancing_ninja {

SDL_Surface* decodeSpriteSheet(const std::filesystem::path& file, int atlasWidth = 0, int atlasHeight = 0);
SDL_Surface* decodeArtwork(const std::filesystem::path& file, int maxSize = 512);
Microseconds probeAudioDuration(const std::filesystem::path& file);
void printFFmpegLicenses(std::ostream& output);

enum class MenuCue { forward, back, move };

class MenuAudio {
public:
    void play(MenuCue cue, int volume);
    void reset();

private:
    std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)> stream_{nullptr, SDL_DestroyAudioStream};
    bool unavailable_{};
};

struct AudioCountIn {
    Microseconds beatPeriod{};
    Microseconds firstBeat{};  // First quarter-note pulse at or after recording time zero.
};

class Audio {
public:
    Audio(const std::filesystem::path& file, Microseconds firstNote, int rate = 100);
    Audio(const std::vector<float>& decoded, Microseconds from, Microseconds to, int rate, AudioCountIn countIn = {});
    Audio(Microseconds beatPeriod, int beats);
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    void start();
    void stop();
    void pause();
    void resume();
    bool paused() const { return paused_; }
    void setVolume(int percent);
    void update(Uint64 now);
    Microseconds position(Uint64 timestamp) const;
    int rate() const { return rate_; }
    Microseconds mediaDelta(Microseconds wallTime) const { return wallTime * rate_ / 100; }
    Microseconds duration() const { return duration_; }
    Microseconds bufferDelay() const { return deviceDelay_; }
    bool ended() const;
    static std::vector<float> decode(const std::filesystem::path& file);
    static std::vector<float> lessonBeat(Microseconds beatPeriod, int beats);

private:
    void queue(std::vector<float> samples, AudioCountIn countIn = {});
    SDL_AudioStream* stream_{};
    Microseconds lead_{}, origin_{}, duration_{}, deviceDelay_{};
    Microseconds anchor_{};
    Uint64 anchorTime_{};
    int totalBytes_{}, previousQueue_{};
    int rate_{100};
    bool paused_{};
};

class SongPreview {
public:
    ~SongPreview();
    void update(SDL_Renderer* renderer, const std::array<const Song*, 3>& songs, bool audible, int volume);
    void silence();
    SDL_Texture* artwork() const;

private:
    struct Assets {
        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> image{nullptr, SDL_DestroySurface};
        std::vector<float> samples;
    };
    struct Cached {
        const Song* song{};
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> image{nullptr, SDL_DestroyTexture};
        std::vector<float> samples;
    };

    static Assets load(const Song& song, bool withAudio, const std::atomic_bool& cancel);
    const Cached* cached(const Song* song) const;
    void play(const std::vector<float>& samples, int volume);

    const Song* selected_{};
    const Song* pending_{};
    bool audioFailed_{};
    std::size_t sampleCursor_{};
    std::array<Cached, 3> cache_;
    std::unique_ptr<SDL_AudioStream, decltype(&SDL_DestroyAudioStream)> stream_{nullptr, SDL_DestroyAudioStream};
    std::atomic_bool cancel_{};
    // The future joins before the cancellation flag is destroyed.
    std::future<Assets> task_;
};

struct VideoFrame {
    Microseconds at{};
    int width{}, height{};
    std::vector<std::uint8_t> pixels;
};

class Video {
public:
    struct Stats {
        int decoded{}, dropped{}, queued{};
    };

    explicit Video(const std::filesystem::path& file, Microseconds start = 0);
    ~Video();
    Video(const Video&) = delete;
    Video& operator=(const Video&) = delete;

    bool take(Microseconds at, VideoFrame& frame);
    std::string error();
    Stats stats() const;

private:
    void decode(const std::filesystem::path& file, Microseconds start);
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<VideoFrame> queue_;
    bool stop_{};
    std::string error_;
    int decoded_{}, dropped_{};
    std::thread worker_;
};

}  // namespace dancing_ninja
