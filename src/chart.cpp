#include "chart.hpp"
#include "path.hpp"
#include "utf8.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string_view>

#include <sqlite3.h>

namespace dancing_ninja {
namespace {

namespace fs = std::filesystem;
using Tags = std::map<std::string, std::string>;
using Changes = std::map<double, double>;
constexpr int cacheVersion = 9;

std::string trim(std::string_view value)
{
    constexpr std::string_view spaces = " \t\r\n";
    const auto begin = value.find_first_not_of(spaces);
    if (begin == value.npos) return {};
    return std::string(value.substr(begin, value.find_last_not_of(spaces) - begin + 1));
}

std::string lower(std::string value)
{
    for (char& ch : value) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return value;
}

std::vector<std::string> split(std::string_view text, char delimiter)
{
    std::vector<std::string> fields;
    while (true) {
        const auto end = text.find(delimiter);
        fields.push_back(trim(text.substr(0, end)));
        if (end == text.npos) return fields;
        text.remove_prefix(end + 1);
    }
}

const std::string& get(const Tags& tags, const std::string& name)
{
    static const std::string empty;
    const auto at = tags.find(name);
    return at != tags.end() ? at->second : empty;
}

std::string metadataText(std::string_view value, std::string_view transliteration)
{
    if (validUtf8(value)) return std::string(value);
    if (!transliteration.empty() && validUtf8(transliteration)) return std::string(transliteration);

    // Older charts in the library sometimes use Windows-1252 text.
    constexpr std::array<std::uint32_t, 32> extended{
        0x20ac, 0xfffd, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
        0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0xfffd, 0x017d, 0xfffd,
        0xfffd, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
        0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0xfffd, 0x017e, 0x0178};
    std::string result;
    result.reserve(value.size());
    for (unsigned char byte : value) {
        const std::uint32_t codepoint = byte >= 0x80 && byte < 0xa0 ? extended[byte - 0x80] : byte;
        if (codepoint < 0x80) result += static_cast<char>(codepoint);
        else if (codepoint < 0x800) {
            result += static_cast<char>(0xc0 | (codepoint >> 6));
            result += static_cast<char>(0x80 | (codepoint & 0x3f));
        } else {
            result += static_cast<char>(0xe0 | (codepoint >> 12));
            result += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f));
            result += static_cast<char>(0x80 | (codepoint & 0x3f));
        }
    }
    return result;
}

double number(const std::string& value)
{
    std::istringstream input(value);
    input.imbue(std::locale::classic());
    double parsed{};
    if (!(input >> parsed) || !(input >> std::ws).eof() || !std::isfinite(parsed))
        throw std::runtime_error("Invalid number: " + value);
    return parsed;
}

Changes changes(const std::string& value)
{
    Changes result;
    for (const auto& entry : split(value, ',')) {
        if (entry.empty()) continue;
        const auto fields = split(entry, '=');
        if (fields.size() < 2) throw std::runtime_error("Invalid timing entry: " + entry);
        result[number(fields[0])] = number(fields[1]);
    }
    return result;
}

Microseconds micros(double seconds)
{
    if (!std::isfinite(seconds) || std::abs(seconds) > 86400.0)
        throw std::runtime_error("Timing outside prototype range");
    return std::llround(seconds * 1'000'000.0);
}

class Timing {
public:
    explicit Timing(const Tags& tags, bool legacy)
        : bpms_(changes(get(tags, "bpms"))), stops_(changes(get(tags, "stops"))),
          delays_(changes(get(tags, "delays"))),
          offset_(get(tags, "offset").empty() ? 0 : number(get(tags, "offset")))
    {
        if (bpms_.empty()) throw std::runtime_error("Missing BPM map");
        if (legacy && (std::ranges::any_of(bpms_, [](const auto& bpm) { return bpm.second < 0; })
                       || std::ranges::any_of(stops_, [](const auto& stop) { return stop.second < 0; })))
            normalizeLegacyWarps();
        for (const auto& [beat, bpm] : bpms_)
            if (bpm <= 0) throw std::runtime_error("Non-positive BPM is unsupported");
        for (const Changes* map : {&stops_, &delays_}) {
            for (const auto& [beat, seconds] : *map) {
                if (beat < 0 || seconds < 0) throw std::runtime_error("Negative stop or delay is unsupported");
            }
        }
        for (const auto& [beat, length] : changes(get(tags, "warps"))) {
            if (beat < 0 || length < 0) throw std::runtime_error("Invalid warp");
            if (length > 0) warps_.emplace_back(beat, beat + length);
        }
        std::ranges::sort(warps_);
        std::vector<std::pair<double, double>> merged;
        for (const auto& warp : warps_) {
            if (!merged.empty() && warp.first <= merged.back().second)
                merged.back().second = std::max(merged.back().second, warp.second);
            else
                merged.push_back(warp);
        }
        warps_ = std::move(merged);
        for (const char* name : {"fakes", "speeds", "scrolls"}) {
            for (const auto& entry : split(get(tags, name), ',')) {
                if (entry.empty()) continue;
                const auto parts = split(entry, '=');
                if ((std::string_view(name) == "speeds" || std::string_view(name) == "scrolls")
                    && parts.size() >= 2 && number(parts[1]) == 1) continue;
                if (std::string_view(name) == "fakes" && parts.size() == 2 && number(parts[1]) == 0) continue;
                throw std::runtime_error("Unsupported timing tag: " + std::string(name));
            }
        }
    }

    bool judgable(double beat) const
    {
        const auto next = std::ranges::upper_bound(warps_, beat, {}, &std::pair<double, double>::first);
        if (next == warps_.begin() || beat >= std::prev(next)->second) return true;
        const auto pauseAt = [beat](const Changes& pauses) {
            const auto pause = pauses.find(beat);
            return pause != pauses.end() && pause->second > 0;
        };
        return pauseAt(stops_) || pauseAt(delays_);
    }

    Microseconds time(double beat) const
    {
        double seconds = unpaused(beat);
        if (beat < 0) return micros(seconds);
        for (auto it = stops_.begin(); it != stops_.lower_bound(beat); ++it) seconds += it->second;
        for (auto it = delays_.begin(); it != delays_.upper_bound(beat); ++it) seconds += it->second;
        return micros(seconds);
    }

    std::vector<TempoSegment> tempo() const
    {
        Changes boundaries = bpms_;
        for (const auto& [start, end] : warps_) boundaries.try_emplace(end, bpmAt(end));
        auto previous = boundaries.begin()->first;
        double seconds = unpaused(previous);
        std::vector<TempoSegment> result;
        for (const auto& [beat, bpm] : boundaries) {
            if (!result.empty() && !judgable(beat)) continue;
            seconds += integrate(previous, beat);
            result.push_back({micros(seconds), beat, bpm});
            previous = beat;
        }
        return result;
    }

    std::vector<TimingFreeze> freezes() const
    {
        auto lengths = stops_;
        for (const auto& [beat, length] : delays_) lengths[beat] += length;
        std::vector<TimingFreeze> result;
        for (const auto& [beat, length] : lengths) {
            if (length <= 0) continue;
            const double bpm = bpmAt(beat);
            const auto delay = delays_.find(beat);
            const auto at = time(beat) - (delay == delays_.end() ? 0 : micros(delay->second));
            const auto ends = at + micros(length);
            if (ends > at) {
                const bool followsWarp = std::ranges::any_of(warps_, [beat](const auto& warp) {
                    return beat >= warp.first && beat < warp.second;
                });
                result.push_back({at, ends, std::max<Microseconds>(1, micros(60 / bpm)),
                                  followsWarp ? std::optional{beat} : std::nullopt});
            }
        }
        return result;
    }

private:
    void normalizeLegacyWarps()
    {
        // Older SM charts encode a beat skip as negative elapsed time. Positive
        // beats and stops pay back that time before the audio clock moves again.
        Changes positiveBpms;
        Changes positiveStops;
        std::set<double> events{0};
        for (const auto& [beat, bpm] : bpms_) {
            if (bpm == 0) throw std::runtime_error("Zero BPM is unsupported");
            events.insert(beat);
            if (bpm > 0) positiveBpms.emplace(beat, bpm);
        }
        for (const auto& [beat, seconds] : stops_) {
            if (beat < 0) throw std::runtime_error("Stop before beat zero is unsupported");
            events.insert(beat);
        }
        if (positiveBpms.empty()) throw std::runtime_error("Missing positive BPM");

        auto previous = *events.begin();
        double bpm = bpmAt(previous);
        double debt{};
        double warpStart{};
        bool warping{};
        const auto endWarp = [&](double end) {
            if (end > warpStart) warps_.emplace_back(warpStart, end);
            warping = false;
            debt = 0;
        };
        for (const auto beat : events) {
            if (warping) {
                const double elapsed = (beat - previous) * 60 / bpm;
                if (bpm > 0 && elapsed >= debt) endWarp(previous + debt * bpm / 60);
                else debt -= elapsed;
            }
            bpm = bpmAt(beat);
            const auto stop = stops_.find(beat);
            if (stop != stops_.end()) {
                const auto seconds = stop->second;
                if (seconds < 0 || warping) {
                    if (!warping) warpStart = beat;
                    warping = true;
                    if (seconds > debt) {
                        positiveStops.emplace(beat, seconds - debt);
                        endWarp(beat);
                    } else {
                        debt -= seconds;
                    }
                } else if (seconds > 0) {
                    positiveStops.emplace(beat, seconds);
                }
            }
            if (bpm < 0 && !warping) {
                warpStart = beat;
                warping = true;
            }
            previous = beat;
        }
        if (warping) endWarp(bpm > 0 ? previous + debt * bpm / 60 : 100'000'000);
        bpms_ = std::move(positiveBpms);
        stops_ = std::move(positiveStops);
    }

    double bpmAt(double beat) const
    {
        const auto next = bpms_.upper_bound(beat);
        return next == bpms_.begin() ? next->second : std::prev(next)->second;
    }

    double unpaused(double beat) const
    {
        return -offset_ + (beat < 0 ? -integrate(beat, 0) : integrate(0, beat));
    }

    double integrate(double start, double end) const
    {
        double seconds{};
        for (const auto& [from, to] : warps_) {
            if (to <= start) continue;
            if (from >= end) break;
            if (start < from) seconds += integrateTempo(start, from);
            start = std::min(end, to);
        }
        return seconds + integrateTempo(start, end);
    }

    double integrateTempo(double start, double end) const
    {
        double seconds{};
        auto next = bpms_.upper_bound(start);
        double bpm = next == bpms_.begin() ? next->second : std::prev(next)->second;
        for (; next != bpms_.end() && next->first < end; ++next) {
            seconds += (next->first - start) * 60 / bpm;
            start = next->first;
            bpm = next->second;
        }
        return seconds + (end - start) * 60 / bpm;
    }

    Changes bpms_, stops_, delays_;
    std::vector<std::pair<double, double>> warps_;
    double offset_{};
};

std::vector<std::pair<std::string, std::string>> readTags(const fs::path& file)
{
    if (fs::file_size(file) > 16 * 1024 * 1024) throw std::runtime_error("Simfile exceeds 16 MiB");
    std::ifstream input(file, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read simfile");
    std::string text;
    for (std::string line; std::getline(input, line);) {
        const auto comment = line.find("//");
        if (comment != line.npos) line.erase(comment);
        text += line + '\n';
    }
    std::vector<std::pair<std::string, std::string>> tags;
    std::size_t start = 0;
    while ((start = text.find('#', start)) != text.npos) {
        const auto colon = text.find(':', start + 1);
        if (colon == text.npos) break;
        std::string value;
        auto end = colon + 1;
        for (; end < text.size() && text[end] != ';'; ++end) {
            // Tolerate a missing terminator when the next tag starts a new line.
            if (text[end] == '#' && text[end - 1] == '\n'
                && text.find(':', end + 1) < text.find('\n', end + 1)) break;
            if (text[end] == '\\' && end + 1 < text.size()
                && (text[end + 1] == ';' || text[end + 1] == '\\')) ++end;
            value += text[end];
        }
        if (end == text.size()) throw std::runtime_error("Unterminated simfile tag");
        tags.emplace_back(lower(trim(std::string_view(text).substr(start + 1, colon - start - 1))),
                          trim(value));
        start = text[end] == '#' ? end : end + 1;
    }
    return tags;
}

bool inside(const fs::path& file, const fs::path& folder)
{
    const auto relative = file.lexically_relative(folder);
    return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
}

fs::path asset(const fs::path& source, std::string name)
{
    if (name.empty()) return {};
    std::replace(name.begin(), name.end(), '\\', '/');
    const fs::path folder = fs::canonical(source.parent_path());
    const fs::path relative = fromUtf8(name);
    if (relative.is_absolute() || relative.has_root_name()) return {};
    auto result = folder / relative;
    if (!fs::is_regular_file(result) && !relative.has_parent_path()) {
        const auto expected = lower(name);
        for (const auto& entry : fs::directory_iterator(folder)) {
            if (!entry.is_regular_file() || lower(toUtf8(entry.path().filename())) != expected) continue;
            if (result != folder / relative) return {};  // Ambiguous case-insensitive match.
            result = entry.path();
        }
    }
    if (!fs::is_regular_file(result)) return {};
    result = fs::canonical(result);
    return inside(result, folder) ? result : fs::path{};
}

bool isVideo(const fs::path& path)
{
    const std::string ext = lower(path.extension().string());
    return ext == ".avi" || ext == ".mp4" || ext == ".mpg" || ext == ".mpeg" ||
           ext == ".mkv" || ext == ".mov" || ext == ".webm" || ext == ".m4v";
}

bool isArtwork(const fs::path& path)
{
    const auto ext = lower(toUtf8(path.extension()));
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".webp";
}

bool isAudio(const fs::path& path)
{
    const auto ext = lower(toUtf8(path.extension()));
    return ext == ".ogg" || ext == ".mp3" || ext == ".wav" || ext == ".flac"
        || ext == ".opus" || ext == ".m4a" || ext == ".aac";
}

std::vector<Note> parseNotes(const std::string& data, const Timing& timing, int lanes,
                             std::vector<Mine>& mines, int firstLane = 0)
{
    std::vector<Note> result;
    std::vector<int> open(lanes, -1);
    std::vector<double> heads(lanes);
    std::size_t holdTickCount{};
    const auto measures = split(data, ',');
    for (std::size_t measure = 0; measure < measures.size(); ++measure) {
        auto rows = split(measures[measure], '\n');
        std::erase(rows, std::string{});
        if (rows.empty() && measure + 1 != measures.size())
            throw std::runtime_error("Empty note measure");
        for (std::size_t row = 0; row < rows.size(); ++row) {
            const auto& notes = rows[row];
            if (notes.size() != static_cast<std::size_t>(lanes))
                throw std::runtime_error("Unexpected column count");
            const double beat = 4.0 * (measure + static_cast<double>(row) / rows.size());
            const auto at = timing.time(beat);
            const bool judgable = timing.judgable(beat);
            // Simfile rows divide a four-beat measure. Use the row ratio so a
            // BPM change or timing stop cannot change a note's rhythm color.
            const auto divides = [&](std::size_t subdivision) { return row * subdivision % rows.size() == 0; };
            const auto subdivision = divides(4) ? Subdivision::quarter
                : divides(8) ? Subdivision::eighth
                : divides(12) ? Subdivision::twelfth
                : divides(16) ? Subdivision::sixteenth
                : divides(24) ? Subdivision::twentyFourth
                : divides(32) ? Subdivision::thirtySecond
                : divides(48) ? Subdivision::fortyEighth
                : divides(64) ? Subdivision::sixtyFourth
                : Subdivision::other;
            for (int lane = 0; lane < lanes; ++lane) {
                switch (notes[lane]) {
                case '0': break;
                case 'M':
                    if (judgable) mines.push_back({at, firstLane + lane});
                    break;
                case '1':
                    if (!judgable) break;
                    if (open[lane] >= 0) throw std::runtime_error("Note inside hold");
                    result.push_back({at, at, firstLane + lane, subdivision});
                    break;
                case '2':
                case '4':
                    if (open[lane] != -1) throw std::runtime_error("Note inside hold");
                    open[lane] = judgable ? static_cast<int>(result.size()) : -2;
                    heads[lane] = beat;
                    if (judgable)
                        result.push_back({at, at, firstLane + lane, subdivision, {}, notes[lane] == '4'});
                    break;
                case '3': {
                    if (open[lane] == -1) throw std::runtime_error("Hold tail without a head");
                    if (open[lane] == -2) {
                        open[lane] = -1;
                        break;
                    }
                    auto& hold = result[open[lane]];
                    hold.ends = at;
                    for (double tick = beat - 1; tick > heads[lane] + 1e-9; --tick) {
                        if (++holdTickCount > 1'000'000) throw std::runtime_error("Too many hold beats");
                        if (timing.judgable(tick)) hold.holdTicks.push_back(timing.time(tick));
                    }
                    std::ranges::reverse(hold.holdTicks);
                    open[lane] = -1;
                    break;
                }
                default:
                    throw std::runtime_error("Unsupported note type: " + std::string(1, notes[lane]));
                }
            }
        }
    }
    if (std::ranges::any_of(open, [](int index) { return index != -1; }))
        throw std::runtime_error("Unterminated hold");
    // A hold collapsed to one instant by a warp is playable as its head alone.
    for (auto& note : result)
        if (note.at == note.ends) note.roll = false;
    return result;
}

Song parseSong(const fs::path& file)
{
    Song song;
    song.source = file;
    Tags global;
    std::vector<Tags> charts;
    const bool ssc = lower(file.extension().string()) == ".ssc";
    Tags* active = &global;
    for (const auto& [key, value] : readTags(file)) {
        if (ssc && key == "notedata") {
            active = &charts.emplace_back();
        } else if (!ssc && key == "notes") {
            const auto fields = split(value, ':');
            if (fields.size() != 6) {
                song.warnings.push_back("Malformed SM chart");
                continue;
            }
            charts.push_back({{"stepstype", fields[0]}, {"difficulty", fields[2]},
                              {"meter", fields[3]}, {"notes", fields[5]}});
        } else {
            (*active)[key] = value;
        }
    }
    song.title = metadataText(get(global, "title"), get(global, "titletranslit"));
    if (song.title.empty()) song.title = toUtf8(file.stem());
    song.artist = metadataText(get(global, "artist"), get(global, "artisttranslit"));
    song.music = fromUtf8(get(global, "music"));
    song.previewArtwork = {fromUtf8(get(global, "jacket")), fromUtf8(get(global, "banner")),
                          fromUtf8(get(global, "background"))};
    const auto sampleTime = [&](const char* key, Microseconds fallback, Microseconds minimum) {
        const auto& value = get(global, key);
        if (!value.empty()) {
            try {
                return std::max(minimum, micros(number(value)));
            } catch (const std::runtime_error&) {
                // Optional preview metadata must not prevent the chart from loading.
            }
        }
        return fallback;
    };
    song.sampleStart = sampleTime("samplestart", song.sampleStart, 0);
    const auto sampleLength = sampleTime("samplelength", song.sampleLength, 0);
    if (sampleLength > 0) song.sampleLength = sampleLength;
    for (const auto& entry : split(get(global, "bgchanges"), ',')) {
        const auto fields = split(entry, '=');
        if (fields.size() < 2 || !isVideo(fromUtf8(fields[1]))) continue;
        if (!song.video.empty()) {
            song.warnings.push_back("Only the first background video cue is supported");
            break;
        }
        try {
            song.videoStart = Timing(global, !ssc).time(number(fields[0]));
            song.videoRate = fields.size() > 2 && !fields[2].empty() ? number(fields[2]) : 1;
            if (song.videoRate <= 0 || song.videoRate > 8) throw std::runtime_error("Invalid video rate");
            song.video = fromUtf8(fields[1]);
        } catch (const std::exception& error) {
            song.warnings.push_back(std::string("Background cue skipped: ") + error.what());
        }
    }
    for (const auto& tags : charts) {
        const auto stepType = lower(get(tags, "stepstype"));
        ChartStyle style{};
        if (stepType == "dance-double") style = ChartStyle::doubles;
        else if (stepType == "dance-couple") style = ChartStyle::couples;
        else if (stepType != "dance-single") continue;
        const auto& difficulty = get(tags, "difficulty");
        try {
            const auto& music = get(tags, "music");
            if (!music.empty() && music != get(global, "music"))
                throw std::runtime_error("Chart-specific music is unsupported");
            Tags timing = global;
            for (const auto& [key, value] : tags) {
                if (!value.empty() || key == "stops" || key == "delays" || key == "warps"
                    || key == "fakes" || key == "speeds" || key == "scrolls") timing[key] = value;
            }
            const auto meter = get(tags, "meter").empty() ? 0 : number(get(tags, "meter"));
            if (meter < 0 || meter > 999) throw std::runtime_error("Invalid chart meter");
            const Timing timeline(timing, !ssc);
            const auto& data = get(tags, "notes");
            std::vector<Note> notes;
            std::vector<Mine> mines;
            if (style == ChartStyle::couples && data.find('&') != std::string::npos) {
                const auto parts = split(data, '&');
                if (parts.size() != 2) throw std::runtime_error("Expected two parts in Couples");
                notes = parseNotes(parts[0], timeline, 4, mines);
                auto right = parseNotes(parts[1], timeline, 4, mines, 4);
                notes.insert(notes.end(), std::make_move_iterator(right.begin()), std::make_move_iterator(right.end()));
                std::ranges::stable_sort(notes, {}, &Note::at);
                std::ranges::stable_sort(mines, {}, &Mine::at);
            } else {
                notes = parseNotes(data, timeline, lanesFor(style), mines);
            }
            if (notes.empty()) throw std::runtime_error("Empty chart");
            song.charts.push_back({difficulty, static_cast<int>(meter), std::move(notes), style,
                                   timeline.freezes(), timeline.tempo(), std::move(mines)});
        } catch (const std::exception& error) {
            song.warnings.push_back(difficulty + ": " + error.what());
        }
    }
    std::ranges::stable_sort(song.charts, {}, &Chart::meter);
    return song;
}

void writeChart(std::ostream& out, const Chart& chart)
{
    out << std::quoted(chart.difficulty) << ' ' << chart.meter << ' ' << static_cast<int>(chart.style)
        << ' ' << chart.notes.size() << ' ' << chart.freezes.size() << ' ' << chart.tempo.size()
        << ' ' << chart.mines.size() << '\n';
    for (const auto& note : chart.notes) {
        out << note.at << ' ' << note.ends << ' ' << note.lane << ' '
            << static_cast<int>(note.subdivision) << ' ' << note.roll << ' ' << note.holdTicks.size();
        for (const auto tick : note.holdTicks) out << ' ' << tick;
        out << '\n';
    }
    for (const auto& freeze : chart.freezes)
        out << freeze.at << ' ' << freeze.ends << ' ' << freeze.quarter << ' '
            << freeze.warpBeat.value_or(-1.0) << '\n';
    for (const auto& tempo : chart.tempo) out << tempo.scrollAt << ' ' << tempo.beat << ' ' << tempo.bpm << '\n';
    for (const auto& mine : chart.mines) out << mine.at << ' ' << mine.lane << '\n';
}

Chart readChart(std::istream& in, std::size_t size)
{
    Chart chart;
    std::size_t notes{}, freezes{}, tempos{}, mines{};
    int style{};
    if (!(in >> std::quoted(chart.difficulty) >> chart.meter >> style >> notes >> freezes >> tempos >> mines)
        || notes > size || freezes > size || tempos > size
        || mines > size || style < 0 || style > 2)
        throw std::runtime_error("Invalid cached chart");
    chart.style = static_cast<ChartStyle>(style);
    for (std::size_t j = 0; j < notes; ++j) {
        auto& note = chart.notes.emplace_back();
        int subdivision{};
        std::size_t ticks{};
        if (!(in >> note.at >> note.ends >> note.lane >> subdivision >> note.roll >> ticks) || ticks > size
            || note.lane < 0 || note.lane >= lanesFor(chart.style)
            || note.ends < note.at || (note.roll && note.at == note.ends)
            || subdivision < 0 || subdivision > static_cast<int>(Subdivision::other))
            throw std::runtime_error("Invalid cached note");
        note.subdivision = static_cast<Subdivision>(subdivision);
        auto previous = note.at;
        for (std::size_t k = 0; k < ticks; ++k) {
            auto& tick = note.holdTicks.emplace_back();
            if (!(in >> tick) || tick < previous || tick > note.ends)
                throw std::runtime_error("Invalid cached hold beat");
            previous = tick;
        }
    }
    for (std::size_t j = 0; j < freezes; ++j) {
        auto& item = chart.freezes.emplace_back();
        double warpBeat{};
        if (!(in >> item.at >> item.ends >> item.quarter >> warpBeat) || item.at >= item.ends
            || item.quarter <= 0 || !std::isfinite(warpBeat))
            throw std::runtime_error("Invalid cached timing freeze");
        if (warpBeat >= 0) item.warpBeat = warpBeat;
    }
    for (std::size_t j = 0; j < tempos; ++j) {
        auto& tempo = chart.tempo.emplace_back();
        if (!(in >> tempo.scrollAt >> tempo.beat >> tempo.bpm)
            || !std::isfinite(tempo.beat) || !std::isfinite(tempo.bpm) || tempo.bpm <= 0)
            throw std::runtime_error("Invalid cached tempo segment");
    }
    if (!std::ranges::is_sorted(chart.tempo, {}, &TempoSegment::scrollAt))
        throw std::runtime_error("Unordered cached tempo segments");
    for (std::size_t j = 0; j < mines; ++j) {
        auto& mine = chart.mines.emplace_back();
        if (!(in >> mine.at >> mine.lane) || mine.lane < 0 || mine.lane >= lanesFor(chart.style))
            throw std::runtime_error("Invalid cached mine");
    }
    if (!std::ranges::is_sorted(chart.mines, {}, &Mine::at))
        throw std::runtime_error("Unordered cached mines");
    return chart;
}

std::string serialize(const Song& song)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::quoted(song.title) << ' ' << std::quoted(song.artist) << ' '
        << std::quoted(toUtf8(song.music)) << ' ' << std::quoted(toUtf8(song.video))
        << ' ' << song.videoStart << ' ' << std::setprecision(17) << song.videoRate
        << ' ' << song.sampleStart << ' ' << song.sampleLength;
    for (const auto& artwork : song.previewArtwork) out << ' ' << std::quoted(toUtf8(artwork));
    out << '\n';
    out << song.warnings.size() << '\n';
    for (const auto& warning : song.warnings) out << std::quoted(warning) << '\n';
    out << song.charts.size() << '\n';
    for (const auto& chart : song.charts) writeChart(out, chart);
    return out.str();
}

Song deserialize(const fs::path& source, const std::string& value)
{
    Song song;
    song.source = source;
    std::istringstream in(value);
    in.imbue(std::locale::classic());
    std::string music, video;
    in >> std::quoted(song.title) >> std::quoted(song.artist) >> std::quoted(music)
       >> std::quoted(video) >> song.videoStart >> song.videoRate >> song.sampleStart >> song.sampleLength;
    for (auto& artwork : song.previewArtwork) {
        std::string name;
        in >> std::quoted(name);
        artwork = fromUtf8(name);
    }
    if (!in || song.sampleStart < 0 || song.sampleLength <= 0) throw std::runtime_error("Invalid cached preview");
    song.music = fromUtf8(music);
    song.video = fromUtf8(video);
    std::size_t count{};
    if (!(in >> count) || count > 10000) throw std::runtime_error("Invalid cache entry");
    for (std::size_t i = 0; i < count; ++i) in >> std::quoted(song.warnings.emplace_back());
    if (!(in >> count) || count > 10000) throw std::runtime_error("Invalid cache entry");
    for (std::size_t i = 0; i < count; ++i) song.charts.push_back(readChart(in, value.size()));
    return song;
}

class Cache {
public:
    explicit Cache(const fs::path& path)
    {
        if (!path.empty() && path.has_parent_path()) fs::create_directories(path.parent_path());
        sqlite3* raw{};
        const auto database = path.empty() ? ":memory:" : toUtf8(path);
        const int result = sqlite3_open(database.c_str(), &raw);
        db_.reset(raw);
        if (result != SQLITE_OK) throw std::runtime_error("Cannot open song cache");
        sqlite3_busy_timeout(db_.get(), 3000);
        exec("CREATE TABLE IF NOT EXISTS songs (path TEXT PRIMARY KEY, version INTEGER, "
             "size INTEGER, mtime INTEGER, parsed TEXT NOT NULL)");
        exec("CREATE TABLE IF NOT EXISTS audio_durations (path TEXT PRIMARY KEY, "
             "size INTEGER, mtime INTEGER, duration INTEGER NOT NULL)");
        exec("BEGIN IMMEDIATE");
    }

    Song load(const fs::path& file, Library& library)
    {
        const auto path = toUtf8(file);
        const auto size = static_cast<sqlite3_int64>(fs::file_size(file));
        const auto mtime = fs::last_write_time(file).time_since_epoch().count();
        {
            auto find = statement("SELECT parsed FROM songs WHERE path=?1 AND version=?2 AND size=?3 AND mtime=?4");
            bind(find.get(), path, size, mtime);
            if (sqlite3_step(find.get()) == SQLITE_ROW) {
                try {
                    const auto* value = sqlite3_column_text(find.get(), 0);
                    if (!value) throw std::runtime_error("Empty cache entry");
                    auto song = deserialize(file, reinterpret_cast<const char*>(value));
                    ++library.reused;
                    return song;
                } catch (const std::exception&) {
                    // A stale or damaged entry is replaced by a fresh import.
                }
            }
        }
        auto song = parseSong(file);
        auto save = statement("REPLACE INTO songs VALUES (?1,?2,?3,?4,?5)");
        bind(save.get(), path, size, mtime);
        const auto parsed = serialize(song);
        sqlite3_bind_text(save.get(), 5, parsed.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(save.get()) != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_.get()));
        ++library.parsed;
        return song;
    }

    Microseconds audioDuration(const fs::path& file, AudioDurationProbe probeDuration)
    {
        const auto path = toUtf8(file);
        const auto size = static_cast<sqlite3_int64>(fs::file_size(file));
        const auto mtime = fs::last_write_time(file).time_since_epoch().count();
        const auto bindFile = [&](sqlite3_stmt* stmt) {
            sqlite3_bind_text(stmt, 1, path.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(stmt, 2, size);
            sqlite3_bind_int64(stmt, 3, mtime);
        };
        {
            auto find = statement("SELECT duration FROM audio_durations WHERE path=?1 AND size=?2 AND mtime=?3");
            bindFile(find.get());
            if (sqlite3_step(find.get()) == SQLITE_ROW) return sqlite3_column_int64(find.get(), 0);
        }
        const auto duration = probeDuration(file);
        if (duration > 0) {
            auto save = statement("REPLACE INTO audio_durations VALUES (?1,?2,?3,?4)");
            bindFile(save.get());
            sqlite3_bind_int64(save.get(), 4, duration);
            sqlite3_step(save.get());
        }
        return duration;
    }

    void commit() { exec("COMMIT"); }

private:
    using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

    void exec(const char* sql)
    {
        if (sqlite3_exec(db_.get(), sql, nullptr, nullptr, nullptr) != SQLITE_OK)
            throw std::runtime_error(sqlite3_errmsg(db_.get()));
    }

    Statement statement(const char* sql)
    {
        sqlite3_stmt* raw{};
        if (sqlite3_prepare_v2(db_.get(), sql, -1, &raw, nullptr) != SQLITE_OK)
            throw std::runtime_error(sqlite3_errmsg(db_.get()));
        return Statement(raw, sqlite3_finalize);
    }

    static void bind(sqlite3_stmt* statement, const std::string& path,
                     sqlite3_int64 size, sqlite3_int64 mtime)
    {
        sqlite3_bind_text(statement, 1, path.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(statement, 2, cacheVersion);
        sqlite3_bind_int64(statement, 3, size);
        sqlite3_bind_int64(statement, 4, mtime);
    }

    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db_{nullptr, sqlite3_close};
};

bool isChart(const fs::path& path)
{
    const auto ext = lower(path.extension().string());
    return ext == ".sm" || ext == ".ssc";
}

void findArtworkByFilename(Song& song)
{
    const std::array stems{lower(toUtf8(song.source.stem())), lower(toUtf8(song.music.stem()))};
    constexpr std::array suffixes{"-jacket", "", "-bg"};
    const auto first = std::ranges::all_of(song.previewArtwork, &fs::path::empty) ? 0 : suffixes.size() - 1;
    for (const auto& entry : fs::directory_iterator(song.source.parent_path())) {
        if (!isArtwork(entry.path()) || entry.is_symlink() || !entry.is_regular_file()) continue;
        const auto name = lower(toUtf8(entry.path().stem()));
        for (std::size_t i = first; i < suffixes.size(); ++i) {
            if (std::ranges::none_of(stems, [&](const auto& stem) { return name == stem + suffixes[i]; })) continue;
            auto& artwork = song.previewArtwork[i];
            if (artwork.empty() || entry.path() < artwork) artwork = entry.path();
        }
    }
}

void loadPackPointers(const fs::path& root, const std::vector<fs::path>& manifests, Library& library)
{
    std::map<fs::path, Song*> byFolder;
    for (auto& song : library.songs)
        byFolder.emplace(song.source.parent_path().lexically_relative(root), &song);
    for (const auto& manifest : manifests) {
        std::ifstream input(manifest);
        const auto name = toUtf8(manifest.filename());
        std::string line;
        int lineNumber = 0;
        while (std::getline(input, line)) {
            ++lineNumber;
            const auto row = trim(line);
            if (row.empty() || row.front() == '#') continue;
            const auto fields = split(row, '\t');
            const auto warn = [&](const std::string& detail) {
                library.warnings.push_back(name + ":" + std::to_string(lineNumber) + " — " + detail);
            };
            if (fields.size() != 2 || fields[0].empty() || fields[1].empty() || fields[1].find('\\') != std::string::npos) {
                warn("Expected a pack name and a song folder separated by a tab");
                continue;
            }
            const auto folder = fromUtf8(fields[1]);
            if (folder.has_root_path() || std::ranges::any_of(folder, [](const auto& part) { return part == ".." || part == "."; })) {
                warn("Song folder must be inside the library");
                continue;
            }
            const auto source = byFolder.find(folder);
            if (source == byFolder.end()) {
                warn("Song folder has no imported chart: " + fields[1]);
                continue;
            }
            auto& song = *source->second;
            if (fields[0] != song.pack && std::ranges::find(song.otherPacks, fields[0]) == song.otherPacks.end())
                song.otherPacks.push_back(fields[0]);
        }
        if (!input.eof()) library.warnings.push_back(name + " — Could not read pack pointers");
    }
}

void resolveMedia(Song& song)
{
    const auto requested = song.music;
    song.music = asset(song.source, toUtf8(requested));
    if (song.music.empty() && !requested.has_parent_path()
        && !requested.has_root_path() && toUtf8(requested).find('\\') == std::string::npos) {
        // Some charts omit #MUSIC or use a spelling that differs from the file.
        // Prefer a unique spacing-insensitive match, then a sole local audio file.
        const auto spacedName = [](const fs::path& path) {
            auto text = lower(toUtf8(path.filename()));
            std::erase(text, ' ');
            return text;
        };
        const auto expected = spacedName(requested);
        std::vector<fs::path> candidates, matches;
        for (const auto& entry : fs::directory_iterator(song.source.parent_path())) {
            if (!entry.is_regular_file() || entry.is_symlink() || !isAudio(entry.path())) continue;
            candidates.push_back(entry.path().filename());
            if (spacedName(entry.path()) == expected) matches.push_back(candidates.back());
        }
        if (matches.size() == 1) song.music = asset(song.source, toUtf8(matches.front()));
        else if (candidates.size() == 1) song.music = asset(song.source, toUtf8(candidates.front()));
    }
    if (song.music.empty()) throw std::runtime_error("Missing or unsafe music path");
    for (auto& artwork : song.previewArtwork) {
        if (!isArtwork(artwork)) artwork.clear();
        else {
            try {
                artwork = asset(song.source, toUtf8(artwork));
            } catch (const fs::filesystem_error&) {
                artwork.clear();
            }
        }
    }
    if (song.previewArtwork.back().empty()) findArtworkByFilename(song);
    if (!song.video.empty()) {
        song.video = asset(song.source, toUtf8(song.video));
        if (song.video.empty()) song.warnings.push_back("Background video file unavailable");
        return;
    }
    fs::path onlyVideo;
    for (const auto& entry : fs::directory_iterator(song.source.parent_path())) {
        if (!entry.is_regular_file() || !isVideo(entry.path())) continue;
        if (!onlyVideo.empty()) return;
        onlyVideo = entry.path().filename();
    }
    if (!onlyVideo.empty()) song.video = asset(song.source, toUtf8(onlyVideo));
}

std::string songPack(const fs::path& root, const fs::path& folder)
{
    const auto relative = folder.lexically_relative(root);
    if (!relative.empty() && std::distance(relative.begin(), relative.end()) >= 2) {
        const auto top = toUtf8(*relative.begin());
        const auto end = top.find("] ");
        if (top.starts_with('[') && end > 1 && end != std::string::npos
            && top.find_first_not_of("0123456789", 1) == end) return top;
    }
    return toUtf8(folder.parent_path().filename());
}

Microseconds packSyncAdjustment(const fs::path& folder)
{
    const auto path = folder / "Pack.ini";
    if (!fs::is_regular_file(path) || fs::is_symlink(path) || fs::file_size(path) > 64 * 1024) return 0;
    std::ifstream input(path);
    bool group{};
    for (std::string line; std::getline(input, line);) {
        if (line.starts_with("\xef\xbb\xbf")) line.erase(0, 3);
        line = trim(std::string_view(line).substr(0, line.find_first_of(";#")));
        if (line.starts_with('[')) group = lower(line) == "[group]";
        if (!group) continue;
        const auto equals = line.find('=');
        if (equals == line.npos) continue;
        const auto key = lower(trim(std::string_view(line).substr(0, equals)));
        if (key == "syncoffset" || key == "syncbias")
            return trim(std::string_view(line).substr(equals + 1)) == "ITG" ? -9'000 : 0;
    }
    return 0;
}

void applyPackSync(Song& song, Microseconds adjustment)
{
    if (!adjustment) return;
    if (!song.video.empty()) song.videoStart += adjustment;
    for (auto& chart : song.charts) {
        for (auto& note : chart.notes) {
            note.at += adjustment;
            note.ends += adjustment;
            for (auto& tick : note.holdTicks) tick += adjustment;
        }
        for (auto& mine : chart.mines) mine.at += adjustment;
        for (auto& freeze : chart.freezes) {
            freeze.at += adjustment;
            freeze.ends += adjustment;
        }
        for (auto& tempo : chart.tempo) tempo.scrollAt += adjustment;
    }
}

auto tempoSegmentAt(std::span<const TempoSegment> tempos, Microseconds scrollTime)
{
    const auto next = std::ranges::upper_bound(tempos, scrollTime, {}, &TempoSegment::scrollAt);
    return next == tempos.begin() ? tempos.begin() : std::prev(next);
}

std::span<const TempoSegment> playableTempos(const Chart& chart, std::optional<int> pad = {})
{
    const std::span tempos(chart.tempo);
    if (tempos.empty()) return {};
    const auto first = pad && chart.style == ChartStyle::couples
        ? std::ranges::find_if(chart.notes, [&](const Note& note) { return note.lane / 4 == *pad; })
        : chart.notes.begin();
    if (first == chart.notes.end()) return {};

    // A change on the first playable beat establishes the starting BPM.
    // Allow for independently rounded note, tempo, and stop timestamps.
    const auto scrollTime = scrollingTime(chart.freezes, first->at) + 1;
    const auto initial = tempoSegmentAt(tempos, scrollTime);
    return tempos.subspan(initial - tempos.begin());
}

std::array<double, 2> songBpmRange(const Song& song)
{
    double lowest = 0, highest = 0;
    for (const auto& chart : song.charts) {
        const auto [low, high] = chartBpmRange(chart);
        if (low && (!lowest || low < lowest)) lowest = low;
        highest = std::max(highest, high);
    }
    return {lowest, highest};
}

}  // namespace

std::string serializeChart(const Chart& chart)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(17);
    writeChart(out, chart);
    return out.str();
}

Chart deserializeChart(const std::string& snapshot)
{
    std::istringstream in(snapshot);
    in.imbue(std::locale::classic());
    return readChart(in, snapshot.size());
}


const char* chartStyleName(ChartStyle style)
{
    switch (style) {
    case ChartStyle::single: return "Single";
    case ChartStyle::doubles: return "Double";
    case ChartStyle::couples: return "Couples";
    }
    return "";
}

DifficultyTier difficultyTier(int meter)
{
    if (meter < 1) return DifficultyTier::unrated;
    if (meter <= 2) return DifficultyTier::novice;
    if (meter <= 4) return DifficultyTier::beginner;
    if (meter <= 7) return DifficultyTier::medium;
    if (meter <= 12) return DifficultyTier::hard;
    return DifficultyTier::insane;
}

const char* difficultyTierName(DifficultyTier tier)
{
    constexpr std::array names{"unrated", "novice", "beginner", "medium", "hard", "insane"};
    return names[static_cast<int>(tier)];
}

Microseconds scrollingTime(const std::vector<TimingFreeze>& freezes, Microseconds at)
{
    auto time = at;
    for (const auto& freeze : freezes) {
        if (freeze.at >= at) break;
        time -= std::min(at, freeze.ends) - freeze.at;
    }
    return time;
}

double beatAtScrollTime(const Chart& chart, Microseconds scrollTime)
{
    if (chart.tempo.empty()) return scrollTime / 500'000.0;
    const auto& segment = *tempoSegmentAt(chart.tempo, scrollTime);
    return segment.beat + (scrollTime - segment.scrollAt) * (segment.bpm / 60'000'000.0);
}

double beatAtSongTime(const Chart& chart, Microseconds at)
{
    const auto freeze = std::ranges::upper_bound(chart.freezes, at, {}, &TimingFreeze::ends);
    if (freeze != chart.freezes.end() && freeze->at <= at && freeze->warpBeat) return *freeze->warpBeat;
    return beatAtScrollTime(chart, scrollingTime(chart.freezes, at));
}

bool noticeableTempoChange(double first, double second)
{
    return std::abs(second - first) >= first * .10;
}

std::array<double, 2> chartBpmRange(const Chart& chart)
{
    const auto playable = playableTempos(chart);
    if (playable.empty()) return {};
    const auto [min, max] = std::ranges::minmax_element(playable, {}, &TempoSegment::bpm);
    return {min->bpm, max->bpm};
}

std::vector<TempoSegment> displayTempos(const Chart& chart, std::optional<int> pad)
{
    const auto playable = playableTempos(chart, pad);
    if (playable.empty()) return {};
    const auto [min, max] = std::ranges::minmax_element(playable, {}, &TempoSegment::bpm);
    std::vector tempos{playable.front()};
    if (!noticeableTempoChange(min->bpm, max->bpm)) {
        tempos.front().bpm = max->bpm;
        return tempos;
    }

    double anchor = tempos.front().bpm;
    std::set<double> bands{anchor};
    for (const auto& raw : playable.subspan(1)) {
        if (!noticeableTempoChange(anchor, raw.bpm)) continue;
        anchor = raw.bpm;
        // Reuse a band's color when the song returns to nearly the same tempo.
        const auto above = bands.lower_bound(raw.bpm);
        const auto below = above != bands.begin() ? std::prev(above) : bands.end();
        const bool matchesAbove = above != bands.end() && !noticeableTempoChange(*above, raw.bpm);
        const bool matchesBelow = below != bands.end() && !noticeableTempoChange(*below, raw.bpm);
        auto display = raw;
        if (matchesBelow && (!matchesAbove || raw.bpm - *below <= *above - raw.bpm)) display.bpm = *below;
        else if (matchesAbove) display.bpm = *above;
        else bands.insert(raw.bpm);
        if (display.bpm != tempos.back().bpm) tempos.push_back(display);
    }
    return tempos;
}

namespace {

std::vector<TimelineSpan> timeline(std::span<const TempoSegment> tempos, std::span<const TimingFreeze> freezes,
                                   Microseconds from, Microseconds to)
{
    std::vector<TimelineSpan> spans;
    if (to <= from) return spans;
    auto start = from;
    auto append = [&](Microseconds end, double bpm) {
        end = std::min(end, to);
        if (end <= start) return;
        if (!spans.empty() && spans.back().bpm == bpm) spans.back().end = end;
        else spans.push_back({start, end, bpm});
        start = end;
    };

    // Turn the freeze-free BPM positions back into audio time. If a new
    // tempo and a stop share a beat, the new tempo takes effect on resume.
    double bpm = tempos.empty() ? 120 : tempos.front().bpm;
    Microseconds paused{};
    auto stop = freezes.begin();
    auto appendStop = [&] {
        append(stop->at, bpm);
        append(stop->ends, 0);
        paused += stop->ends - stop->at;
        ++stop;
    };
    for (std::size_t i = 1; i < tempos.size(); ++i) {
        const auto& tempo = tempos[i];
        auto at = tempo.scrollAt + paused;
        while (stop != freezes.end() && stop->at <= at + 1) {
            at = std::max(stop->ends, at + stop->ends - stop->at);
            appendStop();
        }
        append(at, bpm);
        bpm = tempo.bpm;
    }
    while (stop != freezes.end()) appendStop();
    append(to, bpm);
    return spans;
}

}  // namespace

std::vector<TimelineSpan> chartTimeline(const Chart& chart, Microseconds from, Microseconds to)
{
    return timeline(chart.tempo, chart.freezes, from, to);
}

std::vector<TimelineSpan> displayTimeline(const Chart& chart, Microseconds from, Microseconds to)
{
    const auto tempos = displayTempos(chart);
    auto spans = timeline(tempos, chart.freezes, from, to);
    for (std::size_t i = 1; i + 1 < spans.size(); ++i) {
        auto& span = spans[i];
        const auto previous = spans[i - 1].bpm, next = spans[i + 1].bpm;
        if (!previous || !span.bpm || !next || span.end - span.start > 1'250'000) continue;
        if ((previous > span.bpm && span.bpm > next) || (previous < span.bpm && span.bpm < next))
            span.rampTo = next;
    }
    return spans;
}

std::vector<TempoCue> tempoCues(const Chart& chart, std::span<const TimelineSpan> timeline)
{
    std::vector<TempoCue> cues;
    if (chart.tempo.empty()) return cues;
    double previous{};
    bool continuingRamp{};
    for (std::size_t i = 0; i < timeline.size(); ++i) {
        const auto& span = timeline[i];
        if (!span.bpm) {
            continuingRamp = false;
            continue;
        }
        if (previous && !continuingRamp && noticeableTempoChange(previous, span.bpm)) {
            auto landing = i;
            while (timeline[landing].rampTo && landing + 1 < timeline.size()) ++landing;
            const auto start = scrollingTime(chart.freezes, span.start);
            const auto end = scrollingTime(chart.freezes, timeline[landing].start);
            // Independently rounded stops can put a timeline boundary a microsecond off its tempo segment.
            constexpr Microseconds boundaryPad = 2;
            const auto before = tempoSegmentAt(chart.tempo, start - boundaryPad)->bpm;
            const auto after = tempoSegmentAt(chart.tempo, end + boundaryPad)->bpm;
            if (noticeableTempoChange(before, after))
                cues.push_back({span.start, 100 * (after / before - 1)});
        }
        previous = span.bpm;
        continuingRamp = span.rampTo.has_value();
    }
    return cues;
}

Microseconds stallBeatsRemaining(const TimingFreeze& stop, Microseconds at)
{
    const auto remaining = stop.ends - std::max(at, stop.at);
    if (remaining <= 0) return 0;
    const auto quarter = std::max<Microseconds>(1, stop.quarter);
    // Simfiles round BPM and stall duration separately. Ignore sub-millisecond overhang.
    const auto tolerance = std::min<Microseconds>(1'000, quarter / 100);
    return 1 + std::max<Microseconds>(0, remaining - tolerance - 1) / quarter;
}

std::optional<StallCountdown> stallCountdown(const Chart& chart, Microseconds at, Microseconds to)
{
    const auto stop = std::ranges::upper_bound(chart.freezes, at, {}, &TimingFreeze::ends);
    if (stop == chart.freezes.end() || stop->at >= to || at >= to) return {};
    if (at >= stop->at) return StallCountdown{true, stallBeatsRemaining(*stop, at)};
    const auto now = beatAtSongTime(chart, at);
    const auto then = beatAtSongTime(chart, stop->at);
    const auto rounded = std::ceil(then - now - 1e-6);
    if (rounded > 5) return {};
    return StallCountdown{false, std::max<Microseconds>(1, static_cast<Microseconds>(rounded))};
}

Chart couplePart(const Chart& chart, int player)
{
    Chart part{chart.difficulty, chart.meter, {}, ChartStyle::single, chart.freezes, chart.tempo};
    for (auto note : chart.notes) {
        if (note.lane / 4 == player) {
            note.lane %= 4;
            part.notes.push_back(note);
        }
    }
    for (auto mine : chart.mines) {
        if (mine.lane / 4 == player) {
            mine.lane %= 4;
            part.mines.push_back(mine);
        }
    }
    return part;
}

Library loadLibrary(const fs::path& input, const fs::path& cachePath, AudioDurationProbe probeDuration)
{
    const auto root = fs::canonical(input);
    std::map<fs::path, std::vector<fs::path>> files;
    std::vector<fs::path> manifests;
    if (fs::is_regular_file(root)) {
        if (!isChart(root)) throw std::runtime_error("Expected an SM or SSC file");
        files[root.parent_path()].push_back(root);
    } else if (fs::is_directory(root)) {
        for (const auto& entry : fs::directory_iterator(root)) {
            if (!entry.is_regular_file() || entry.is_symlink()) continue;
            const auto name = toUtf8(entry.path().filename());
            if (name.ends_with(".dancing-ninja-pointers.tsv") || name.ends_with(".ddring-pointers.tsv"))
                manifests.push_back(entry.path());
        }
        for (const auto& entry : fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied)) {
            if (entry.is_regular_file() && !entry.is_symlink() && isChart(entry.path()))
                files[entry.path().parent_path()].push_back(entry.path());
        }
    }
    Library library;
    Cache cache(cachePath);
    std::map<fs::path, Microseconds> syncAdjustments;
    for (auto& [folder, candidates] : files) {
        std::ranges::sort(candidates);
        std::ranges::stable_partition(candidates, [](const fs::path& path) {
            return lower(path.extension().string()) == ".ssc";
        });
        for (const auto& file : candidates) {
            try {
                auto song = cache.load(file, library);
                for (const auto& warning : song.warnings)
                    library.warnings.push_back(toUtf8(file.filename()) + " — " + warning);
                if (song.charts.empty()) continue;
                resolveMedia(song);
                const auto [sync, firstPackSong] = syncAdjustments.try_emplace(folder.parent_path());
                if (firstPackSong) sync->second = packSyncAdjustment(sync->first);
                applyPackSync(song, sync->second);
                if (probeDuration) {
                    try {
                        song.musicDuration = cache.audioDuration(song.music, probeDuration);
                    } catch (const std::exception&) {
                        // A missing duration must not stop a chart from loading.
                    }
                }
                song.pack = songPack(root, folder);
                song.bpmRange = songBpmRange(song);
                library.songs.push_back(std::move(song));
                break;
            } catch (const std::exception& error) {
                library.warnings.push_back(toUtf8(file.filename()) + " — " + error.what());
            }
        }
    }
    cache.commit();
    std::ranges::sort(library.songs, [](const Song& a, const Song& b) {
        return std::tie(a.pack, a.title, a.source) < std::tie(b.pack, b.title, b.source);
    });
    std::ranges::sort(manifests);
    loadPackPointers(root, manifests, library);
    return library;
}

}  // namespace dancing_ninja
