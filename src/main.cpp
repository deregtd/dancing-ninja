#include "arrows.hpp"
#include "calibration.hpp"
#include "chart.hpp"
#include "frame_timing.hpp"
#include "grades.hpp"
#include "judge.hpp"
#include "media.hpp"
#include "menu_input.hpp"
#include "menu_motion.hpp"
#include "pads.hpp"
#include "path.hpp"
#include "replay.hpp"
#include "scroll_speed.hpp"
#include "session.hpp"
#include "settings.hpp"
#include "ui_font.hpp"

#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <functional>
#ifdef __APPLE__
#include <future>
#endif
#include <iomanip>
#include <iostream>
#include <iterator>
#include <memory>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace {

using namespace dancing_ninja;
namespace fs = std::filesystem;

constexpr char appName[] = "Dancing Ninja";
constexpr int width = 1280;
constexpr int height = 720;
constexpr float receptor = 138;
// StepMania uses 64-pixel arrows and columns with 64 pixels of travel per beat at 1× in its 480-line field.
constexpr float gameplayTileSize = height * 64.0f / 480.0f;
constexpr float gameplayArrowScale = gameplayTileSize / Arrows::baseSize;
constexpr Microseconds excerptLead = 4'000'000;
constexpr Microseconds excerptListen = 1'000'000;
constexpr Microseconds practiceDuration = 8'000'000;
constexpr SDL_FRect practiceTimeline{242, 341, 934, 137};
constexpr SDL_FRect padSwapButton{926, 520, 290, 56};
constexpr SDL_Color practiceOutside{65, 71, 79, 255};
constexpr int slowestTempo = 50, normalTempo = 100, tempoStep = 10;
constexpr int lessonRehearsalTempo = 70;
constexpr int tempoCount = (normalTempo - slowestTempo) / tempoStep + 1;
constexpr int tempoSlot(int tempo) { return (tempo - slowestTempo) / tempoStep; }
constexpr int stripVisible = 5;
constexpr Uint64 menuHoldTime = 420'000'000;
constexpr Uint64 menuTransitionTime = 350'000'000;
constexpr Uint64 songTransitionTime = 750'000'000;
constexpr Uint64 perfectComboTime = 1'050'000'000;
constexpr Uint64 songChordGrace = 60'000'000;
constexpr Uint64 scrollRepeatInterval = 95'000'000;
constexpr float padPanelWidth = 296;
constexpr float padPanelHeight = 24;
constexpr SDL_FRect gameplayTimeline{12, height - padPanelHeight - 28, width - 24, 18};
constexpr float timingLessonPanelTop = 523;
constexpr float chartStatsWidth = 412;
constexpr std::array<const char*, 4> directions{"LEFT", "DOWN", "UP", "RIGHT"};
constexpr std::array controlNames{"Left", "Down", "Up", "Right", "Start", "Select"};
constexpr float controlTop = 220, controlRowStep = 58, controlCellWidth = 222;
constexpr int controlDoneRow = padControlCount;
constexpr SDL_FRect controlDoneButton{1004, 622, 212, 50};

SDL_FRect controlCell(float row, float column)
{
    return {244 + column * 250, controlTop + row * controlRowStep + 4, controlCellWidth, 48};
}
constexpr SDL_Color ink{230, 245, 244, 255};
constexpr SDL_Color quiet{151, 175, 183, 255};
constexpr SDL_Color lime{197, 247, 129, 255};
constexpr SDL_Color readyGreen{104, 246, 139, 255};
constexpr SDL_Color aqua{108, 227, 229, 255};
constexpr SDL_Color coral{255, 145, 129, 255};
constexpr SDL_Color selection{255, 217, 111, 255};
constexpr SDL_Color favoriteRed{255, 82, 105, 255};
constexpr std::array learningPadColors{aqua, coral};
constexpr std::string_view perfectComboLabel = "PERFECT COMBO";
constexpr std::array<SDL_Color, 4> laneColors{aqua, lime, {242, 201, 115, 255}, coral};

enum class PlayMode { solo, versus, doubles, couples };
enum class MenuScreen { splash, home, settings, browse, learning };
enum HomeRow { arcadeRow, practiceRow, learningRow, settingsMenuRow, quitRow };
enum class SettingRow { clicks, songSync, offset, backgrounds, controls, padTest };
enum class ScrollArea { songs, practice, dancerName, songOffset };
enum class DancerPickerPurpose { join, change, learning };
enum class PauseChoice { resume, restart, end };
enum class ReviewAction { nextSong, practice, songOffset, favorite };
enum SongOffsetRow { offsetValueRow, offsetMedianRow, offsetResetRow, offsetSaveRow, offsetCancelRow };

constexpr SDL_FRect reviewButton(int index) { return {64 + index * 254.0f, 640, 242, 42}; }
constexpr SDL_FRect songOffsetRow(int row) { return {327, 270 + row * 54.0f, 626, 48}; }
constexpr SDL_FRect songOffsetStep(int direction) { return {direction < 0 ? 684.0f : 891.0f, 278, 42, 32}; }
constexpr int visibleLessonColumns = 3, visibleLessonRows = 5;
constexpr float lessonColumnPitch = 392, lessonRowPitch = 98;
constexpr float lessonCardWidth = 320, lessonCardHeight = 74;
constexpr SDL_FRect lessonColumnHeaders{60, 144, 1160, 40};
constexpr SDL_FRect lessonCards{60, 188, 1160, 382};
constexpr SDL_FRect lessonScrollButton(int direction) { return {direction < 0 ? 12.0f : 1228.0f, 346, 40, 60}; }
constexpr SDL_FRect lessonProfileCard(int pad) { return {705 + 263.0f * pad, 50, 251, 64}; }
constexpr SDL_FRect lessonResultButton(int index) { return {202 + index * 295.0f, 583, 280, 56}; }
constexpr SDL_FRect columnUnlockButton(int row) { return {356, 338 + row * 64.0f, 568, 52}; }

constexpr std::array<std::string_view, 3> pauseMenuLabels{"Resume", "Restart song", "End song"};
constexpr std::array<std::string_view, 2> lapMenuLabels{"Again", "Done"};
constexpr std::array<std::string_view, 3> lessonReviewLabels{"Try again", "Rehearse at 70%", "Back to lessons"};
constexpr std::array browseByLabels{"Song pack", "Artist A-Z", "Title A-Z", "Filters"};
constexpr int filtersOption = static_cast<int>(browseByLabels.size()) - 1;
constexpr std::array filterSpeeds{"Any", "Slow", "Medium", "Fast", "Insane"};
constexpr std::array speedRanges{"", "Below 110 BPM", "110 to <150 BPM", "150 to 200 BPM", "Above 200 BPM"};
constexpr std::array filterDifficulties{"Any", "1–3", "4–6", "7–9", "10+"};
constexpr std::array filterChartTypes{"Any", "Double", "Couples"};
constexpr std::array filterFavorites{"Any", "Favorites only"};
struct FilterRow {
    std::string_view label;
    std::span<const char* const> options;
};
constexpr std::array filterRows{FilterRow{"Song speed", filterSpeeds}, FilterRow{"Difficulty", filterDifficulties},
                                FilterRow{"Chart type", filterChartTypes}, FilterRow{"Favorites", filterFavorites}};
constexpr int applyFilterRow = static_cast<int>(filterRows.size());

struct Options {
    fs::path path, cache;
    std::string song, difficulty, difficulty2, profile;
    PlayMode mode{PlayMode::solo};
    FailMode failMode{FailMode::immediate};
    bool list{}, autoplay{}, quitAfter{}, fullscreen{}, padTest{}, calibrateAudio{};
    int offset{};
    bool offsetSet{};
    int volume{75};
};

void usage()
{
    std::cout << "Usage: dancing-ninja [song root | pack | .sm | .ssc] [options]\n"
        "  --song TITLE --difficulty NAME    Start a matching song\n"
        "  --mode solo|versus|doubles|couples --p2-difficulty NAME\n"
        "  --practice                       Play with timing guides and fail at the end\n"
        "  --audio-offset-ms MS               Additional output delay\n"
        "  --volume 0..100 --fullscreen --pad-test --list\n"
        "  --calibrate-audio                 Start the audio calibration screen\n"
        "  --ffmpeg-licenses                 Show licenses of the loaded FFmpeg libraries\n"
        "  --profile NAME                    Choose a saved dancer on pad 1\n"
        "  --autoplay --quit-after-song --cache PATH\n";
}

Options parseOptions(int argc, char* argv[])
{
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        const auto next = [&]() {
            if (++i == argc) throw std::runtime_error("Missing value for " + std::string(arg));
            return argv[i];
        };
        if (arg == "--song") options.song = next();
        else if (arg == "--difficulty") options.difficulty = next();
        else if (arg == "--p2-difficulty") options.difficulty2 = next();
        else if (arg == "--mode") {
            const std::string_view mode = next();
            if (mode == "solo") options.mode = PlayMode::solo;
            else if (mode == "versus") options.mode = PlayMode::versus;
            else if (mode == "doubles") options.mode = PlayMode::doubles;
            else if (mode == "couples") options.mode = PlayMode::couples;
            else throw std::runtime_error("Unknown play mode");
        }
        else if (arg == "--profile") options.profile = next();
        else if (arg == "--cache") options.cache = fromUtf8(next());
        else if (arg == "--audio-offset-ms") {
            options.offset = std::stoi(next());
            options.offsetSet = true;
            if (std::abs(static_cast<long long>(options.offset)) > 500)
                throw std::runtime_error("Audio offset must be between -500 and 500 ms");
        } else if (arg == "--volume") {
            options.volume = std::stoi(next());
            if (options.volume < 0 || options.volume > 100)
                throw std::runtime_error("Volume must be between 0 and 100");
        } else if (arg == "--list") options.list = true;
        else if (arg == "--autoplay") options.autoplay = true;
        else if (arg == "--practice") options.failMode = FailMode::atEnd;
        else if (arg == "--quit-after-song") options.quitAfter = true;
        else if (arg == "--fullscreen") options.fullscreen = true;
        else if (arg == "--pad-test") options.padTest = true;
        else if (arg == "--calibrate-audio") options.calibrateAudio = true;
        else if (arg.starts_with('-') || !options.path.empty())
            throw std::runtime_error("Unexpected argument: " + std::string(arg));
        else options.path = fromUtf8(arg);
    }
    return options;
}

void verify(bool success, const char* action)
{
    if (!success) throw std::runtime_error(std::string(action) + ": " + SDL_GetError());
}

fs::path settingsFolder()
{
    auto* overridePath = std::getenv("DANCING_NINJA_DATA_DIR");
    if (!overridePath || !*overridePath) overridePath = std::getenv("DDRING_DATA_DIR");
    if (overridePath && *overridePath) {
        const auto path = fromUtf8(overridePath);
        fs::create_directories(path);
        return path;
    }

    const std::unique_ptr<char, decltype(&SDL_free)> pref(SDL_GetPrefPath(appName, appName), SDL_free);
    verify(pref != nullptr, "Open application data folder");
    auto path = fromUtf8(pref.get());
    if (path.filename().empty()) path = path.parent_path();

    // Keep using the preview's data when it contains profiles, bindings or scores.
    const auto parent = path.parent_path();
    const auto legacy = parent.filename() == appName ? parent.parent_path() / "ddring" / "ddring"
                                                     : parent / "ddring";
    std::error_code error;
    if (fs::is_empty(path, error) && fs::is_directory(legacy, error)
        && !fs::is_empty(legacy, error) && !error)
        return legacy;
    return path;
}

#ifdef __APPLE__
fs::path macBundleParent()
{
    const auto* basePath = SDL_GetBasePath();
    if (!basePath) return {};
    auto resources = fromUtf8(basePath).lexically_normal();
    if (resources.filename().empty()) resources = resources.parent_path();
    const auto contents = resources.parent_path();
    const auto bundle = contents.parent_path();
    if (resources.filename() == "Resources" && contents.filename() == "Contents" && bundle.extension() == ".app")
        return bundle.parent_path();
    return {};
}

fs::path chooseMacSongFolder(const fs::path& location)
{
    std::promise<std::string> choice;
    auto result = choice.get_future();
    const auto properties = SDL_CreateProperties();
    verify(properties != 0, "Create folder picker");
    SDL_SetStringProperty(properties, SDL_PROP_FILE_DIALOG_TITLE_STRING, "Choose your Songs folder");
    SDL_SetStringProperty(properties, SDL_PROP_FILE_DIALOG_ACCEPT_STRING, "Choose Folder");
    SDL_SetStringProperty(properties, SDL_PROP_FILE_DIALOG_LOCATION_STRING, toUtf8(location).c_str());
    SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFOLDER, [](void* data, const char* const* paths, int) {
        auto& selected = *static_cast<std::promise<std::string>*>(data);
        if (paths) selected.set_value(*paths ? *paths : "");
        else selected.set_exception(std::make_exception_ptr(std::runtime_error(SDL_GetError())));
    }, &choice, properties);
    SDL_DestroyProperties(properties);
    while (result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        SDL_PumpEvents();
        SDL_Delay(10);
    }
    return fromUtf8(result.get());
}

std::optional<Library> loadMacSongLibrary(const fs::path& location, const fs::path& settings, const fs::path& cache)
{
    const auto setting = settings / "songs-folder";
    std::ifstream saved(setting);
    std::string remembered;
    saved >> std::quoted(remembered);
    auto folder = fromUtf8(remembered);
    std::error_code error;
    if (!fs::is_directory(folder, error)) folder.clear();
    bool chosen = false;
    while (true) {
        if (folder.empty()) {
            folder = chooseMacSongFolder(location);
            if (folder.empty()) return Library{};
            chosen = true;
        }
        auto library = loadLibrary(folder, cache, probeAudioDuration);
        if (!library.songs.empty()) {
            if (chosen) {
                std::ostringstream output;
                output << std::quoted(toUtf8(folder));
                if (!saveSetting(setting, output.str())) std::cerr << "Could not remember the Songs folder.\n";
            }
            return library;
        }
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, appName,
            "Choose a folder with SM or SSC charts, or cancel to open Learning with the built-in lessons.", nullptr);
        folder.clear();
    }
}
#endif

class PixelGrid {
public:
    explicit PixelGrid(SDL_Renderer* renderer)
    {
        SDL_FRect presentation{};
        SDL_GetRenderLogicalPresentationRect(renderer, &presentation);
        sx = std::max(1.0f, presentation.w) / width;
        sy = std::max(1.0f, presentation.h) / height;
    }

    int column(float x) const { return static_cast<int>(std::round(x * sx)); }
    int row(float y) const { return static_cast<int>(std::round(y * sy)); }

    SDL_Rect bounds(float x, float y, float w, float h) const
    {
        const int left = column(x), top = row(y);
        return {left, top, column(x + w) - left, row(y + h) - top};
    }

    SDL_FPoint point(int x, int y) const { return {logical(x, sx), logical(y, sy)}; }

    SDL_FRect rect(SDL_Rect pixels) const
    {
        const auto origin = point(pixels.x, pixels.y);
        return {origin.x, origin.y, logical(pixels.w, sx), logical(pixels.h, sy)};
    }

private:
    static float logical(int pixels, float scale)
    {
        // Keep SDL's software backend from truncating a value one ULP below an integer.
        // This bias stays below a pixel center on accelerated backends.
        constexpr float bias = .125f;
        return (pixels + (pixels < 0 ? -bias : bias)) / scale;
    }

    float sx{}, sy{};
};

void paintRects(SDL_Renderer* r, std::span<const SDL_FRect> rects, SDL_Color color)
{
    if (!color.a || rects.empty()) return;
    SDL_SetRenderDrawColor(r, color.r, color.g, color.b, color.a);
    SDL_RenderFillRects(r, rects.data(), static_cast<int>(rects.size()));
}

void fillPixels(SDL_Renderer* r, const PixelGrid& grid, SDL_Rect pixels, SDL_Color color)
{
    if (pixels.w <= 0 || pixels.h <= 0) return;
    const auto rect = grid.rect(pixels);
    paintRects(r, {&rect, 1}, color);
}

void fill(SDL_Renderer* r, float x, float y, float w, float h, SDL_Color color)
{
    const PixelGrid grid(r);
    fillPixels(r, grid, grid.bounds(x, y, w, h), color);
}

void horizontalRule(SDL_Renderer* r, float x, float y, float w, SDL_Color color, int pixels = 1)
{
    const PixelGrid grid(r);
    auto bounds = grid.bounds(x, y, w, 0);
    bounds.h = pixels;
    fillPixels(r, grid, bounds, color);
}

void verticalRule(SDL_Renderer* r, float x, float y, float h, SDL_Color color, int pixels = 1)
{
    const PixelGrid grid(r);
    auto bounds = grid.bounds(x, y, 0, h);
    bounds.x -= pixels / 2;
    bounds.w = pixels;
    fillPixels(r, grid, bounds, color);
}

void outline(SDL_Renderer* r, float x, float y, float w, float h, SDL_Color color, int pixels = 1)
{
    const PixelGrid grid(r);
    const auto box = grid.bounds(x, y, w, h);
    if (box.w <= 2 * pixels || box.h <= 2 * pixels) {
        fillPixels(r, grid, box, color);
        return;
    }
    const std::array edges{
        grid.rect({box.x, box.y, box.w, pixels}),
        grid.rect({box.x, box.y + box.h - pixels, box.w, pixels}),
        grid.rect({box.x, box.y + pixels, pixels, box.h - 2 * pixels}),
        grid.rect({box.x + box.w - pixels, box.y + pixels, pixels, box.h - 2 * pixels}),
    };
    paintRects(r, edges, color);
}

void text(SDL_Renderer* r, float x, float y, float size, SDL_Color color, std::string_view message,
          std::size_t limit = 100)
{
    if (const auto* font = UiFont::forRenderer(r)) font->draw(x, y, size, color, message, limit);
}

void centeredText(SDL_Renderer* r, float center, float y, float size, SDL_Color color,
                  std::string_view message, std::size_t limit = 100, float available = width, bool centerInk = false)
{
    if (const auto* font = UiFont::forRenderer(r)) {
        const float natural = font->measure(size, message, limit);
        if (natural > available) size *= available / natural;
        if (centerInk) y -= font->inkCenter(size, message, limit);
        font->draw(center - std::min(natural, available) / 2, y, size, color, message, limit);
    }
}

class ClipRect {
public:
    ClipRect(SDL_Renderer* renderer, SDL_FRect bounds) : renderer_(renderer), enabled_(SDL_RenderClipEnabled(renderer))
    {
        if (enabled_) SDL_GetRenderClipRect(renderer_, &previous_);
        const int left = static_cast<int>(std::floor(bounds.x)), top = static_cast<int>(std::floor(bounds.y));
        const SDL_Rect clip{left, top, static_cast<int>(std::ceil(bounds.x + bounds.w)) - left,
                           static_cast<int>(std::ceil(bounds.y + bounds.h)) - top};
        SDL_SetRenderClipRect(renderer_, &clip);
    }
    ~ClipRect() { SDL_SetRenderClipRect(renderer_, enabled_ ? &previous_ : nullptr); }
    ClipRect(const ClipRect&) = delete;
    ClipRect& operator=(const ClipRect&) = delete;

private:
    SDL_Renderer* renderer_{};
    bool enabled_{};
    SDL_Rect previous_{};
};

void oval(SDL_Renderer* renderer, float x, float y, float rx, float ry, SDL_Color tint)
{
    constexpr int segments = 16;
    constexpr float tau = 6.2831853f;
    const SDL_FColor color{tint.r / 255.0f, tint.g / 255.0f, tint.b / 255.0f, tint.a / 255.0f};
    std::array<SDL_Vertex, segments + 1> vertices{};
    std::array<int, segments * 3> indices{};
    vertices[0] = {{x, y}, color, {}};
    for (int index = 0; index < segments; ++index) {
        const float angle = index * (tau / segments);
        vertices[index + 1] = {{x + rx * std::cos(angle), y + ry * std::sin(angle)}, color, {}};
        indices[index * 3 + 1] = index + 1;
        indices[index * 3 + 2] = 1 + (index + 1) % segments;
    }
    SDL_RenderGeometry(renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()),
                       indices.data(), static_cast<int>(indices.size()));
}

void heartIcon(SDL_Renderer* renderer, float x, float y, float radius, SDL_Color tint, bool filled = true)
{
    constexpr std::array<SDL_FPoint, 12> shape{{
        {0, -.38f}, {-.38f, -.76f}, {-.73f, -.76f}, {-.98f, -.5f}, {-1, -.15f}, {-.81f, .18f},
        {0, .92f}, {.81f, .18f}, {1, -.15f}, {.98f, -.5f}, {.73f, -.76f}, {.38f, -.76f},
    }};
    std::array<SDL_FPoint, shape.size() + 1> points;
    for (std::size_t i = 0; i < shape.size(); ++i)
        points[i] = {x + shape[i].x * radius, y + shape[i].y * radius};
    if (!filled) {
        points.back() = points.front();
        SDL_SetRenderDrawColor(renderer, tint.r, tint.g, tint.b, tint.a);
        SDL_RenderLines(renderer, points.data(), static_cast<int>(points.size()));
        return;
    }
    const SDL_FColor color{tint.r / 255.0f, tint.g / 255.0f, tint.b / 255.0f, tint.a / 255.0f};
    std::array<SDL_Vertex, shape.size() + 1> vertices;
    std::array<int, shape.size() * 3> indices;
    vertices.back() = {{x, y}, color, {}};
    for (std::size_t i = 0; i < shape.size(); ++i) {
        vertices[i] = {points[i], color, {}};
        indices[i * 3] = static_cast<int>(shape.size());
        indices[i * 3 + 1] = static_cast<int>(i);
        indices[i * 3 + 2] = static_cast<int>((i + 1) % shape.size());
    }
    SDL_RenderGeometry(renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()),
                       indices.data(), static_cast<int>(indices.size()));
}

void footIcon(SDL_Renderer* renderer, float x, float y, SDL_Color tint, bool enabled,
              Foot foot = Foot::right, float scale = 1)
{
    const float mirror = foot == Foot::left ? -scale : scale;
    const auto mark = [&](float dx, float dy, float rx, float ry) {
        oval(renderer, x + dx * mirror, y + dy * scale, rx * scale, ry * scale, tint);
    };
    mark(0, 9, 5.5f, 8);
    mark(-2, 2, 5.5f, 8);
    mark(-2, -4, 8, 5.5f);
    mark(-5, -13, 3.6f, 4.6f);
    mark(1, -12, 2.6f, 3.4f);
    mark(6, -9, 2.3f, 2.9f);
    if (!enabled) {
        SDL_SetRenderDrawColor(renderer, 11, 23, 40, 255);
        for (int i = -1; i <= 1; ++i)
            SDL_RenderLine(renderer, x - 13 * scale, y + (12 + i) * scale,
                           x + 12 * scale, y + (-13 + i) * scale);
    }
}

bool profileCharacter(char ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')
        || (ch >= '0' && ch <= '9') || ch == ' ' || ch == '-' || ch == '_';
}

bool validProfile(const std::string& name)
{
    return name.size() <= 32 && name.find_first_not_of(' ') != name.npos
        && std::ranges::all_of(name, profileCharacter);
}

constexpr std::string_view profileHex = "0123456789abcdef";

constexpr std::string_view quickPlayName = "Quick Play";

bool namedDancer(std::string_view name)
{
    return !name.empty() && name != "Guest" && name != "Default" && name != quickPlayName;
}

std::string profileKey(std::string_view name)
{
    std::string encoded;
    for (unsigned char ch : name) {
        encoded += profileHex[ch >> 4];
        encoded += profileHex[ch & 15];
    }
    return encoded;
}

fs::path profileFile(const fs::path& settings, const std::string& name, const char* filename)
{
    return settings / "profiles" / profileKey(name) / filename;
}

std::string profileName(std::string_view directory)
{
    if (directory.size() % 2 || directory.size() > 64) return {};
    std::string name;
    for (std::size_t i = 0; i < directory.size(); i += 2) {
        const auto high = profileHex.find(directory[i]);
        const auto low = profileHex.find(directory[i + 1]);
        if (high == profileHex.npos || low == profileHex.npos) return {};
        name += static_cast<char>(high * 16 + low);
    }
    return validProfile(name) ? name : "";
}

constexpr std::array groupingKeys{"pack", "artist", "title"};

BrowseSelection loadBrowseSelection(const fs::path& settings)
{
    std::ifstream input(settings / "song-browser");
    std::string key;
    if (!(input >> key)) return {};
    const auto grouping = std::ranges::find(groupingKeys, key);
    if (grouping == groupingKeys.end()) return {};

    BrowseSelection selection;
    selection.grouping = static_cast<Grouping>(grouping - groupingKeys.begin());
    for (auto& group : selection.groups)
        if (!(input >> std::quoted(group))) return {};
    return selection;
}

void saveBrowseSelection(const fs::path& settings, const BrowseSelection& selection)
{
    std::ostringstream output;
    output << groupingKeys[static_cast<int>(selection.grouping)];
    for (const auto& group : selection.groups) output << '\n' << std::quoted(group);
    if (!saveSetting(settings / "song-browser", output.str()))
        std::cerr << "Could not save song browser selection." << std::endl;
}

std::string number(int value) { return std::to_string(value); }

SDL_Color difficultyColor(const Chart& chart)
{
    // Soundwaves Standard difficulty colors, from Beginner through Challenge.
    constexpr std::array<SDL_Color, 6> colors{{quiet, {0x0e, 0xa7, 0xff, 255}, {0x00, 0xf4, 0xbd, 255},
        {0xff, 0x81, 0x00, 255}, {0xf7, 0x08, 0x25, 255}, {0xa9, 0x07, 0xff, 255}}};
    return colors[static_cast<int>(difficultyTier(chart.meter))];
}

void drawDifficulty(SDL_Renderer* r, float x, float y, float size, const Chart& chart, float available)
{
    const auto* font = UiFont::forRenderer(r);
    if (!font) return;
    const auto meter = chart.meter ? number(chart.meter) : "-";
    text(r, x, y, size, difficultyColor(chart), meter);
    if (chart.difficulty.empty()) return;
    const float start = font->measure(size, meter, meter.size()) + size * 5;
    if (start >= available) return;
    const float small = size * .72f;
    const float nameWidth = font->measure(small, chart.difficulty, 20);
    const float fitted = nameWidth > available - start ? small * (available - start) / nameWidth : small;
    const float baseline = y + font->baselineOffset(size);
    text(r, x + start, baseline - font->baselineOffset(fitted), fitted, quiet, chart.difficulty, 20);
}

void drawPlayerDifficulty(SDL_Renderer* r, float x, float y, float size, SDL_Color tint,
                          std::string_view name, const Chart& chart)
{
    const auto* font = UiFont::forRenderer(r);
    if (!font) return;
    constexpr std::size_t nameLimit = 16;
    font->draw(x, y, size, tint, name, nameLimit);
    drawDifficulty(r, x + font->measure(size, name, nameLimit) + size * 7, y, size, chart, size * 98);
}

std::string signedMs(int value)
{
    auto text = number(value);
    if (value > 0) text.insert(text.begin(), '+');
    return text + " ms";
}

std::string timeLabel(Microseconds value, bool tenths = true)
{
    const auto magnitude = std::abs(value);
    const auto seconds = magnitude / 1'000'000;
    auto label = (value < 0 ? "-" : "") + std::to_string(seconds / 60) + ":" + (seconds % 60 < 10 ? "0" : "")
        + number(static_cast<int>(seconds % 60));
    if (tenths) label += "." + number(static_cast<int>(magnitude / 100'000 % 10));
    return label;
}

struct PlayerOptions {
    std::string name;
    Noteskin palette{Noteskin::rhythm};
    ArrowStyle style{};
    ScrollSpeed speed;
    bool learning{};
    bool hasNamedProfile() const { return !name.empty(); }
};

std::string speedPercent(int percent)
{
    return number(percent) + "%";
}

double stripCenter(double option, int count)
{
    constexpr double neighbors = (stripVisible - 1) / 2.0;
    return count <= stripVisible ? (count - 1) / 2.0 : std::clamp(option, neighbors, count - 1.0 - neighbors);
}

ChartStyle modeStyle(PlayMode mode)
{
    if (mode == PlayMode::doubles) return ChartStyle::doubles;
    if (mode == PlayMode::couples) return ChartStyle::couples;
    return ChartStyle::single;
}

std::string displayName(const PlayerOptions& player)
{
    return player.hasNamedProfile() ? player.name : std::string(quickPlayName);
}

std::string percentage(const Result& result)
{
    const int value = static_cast<int>(std::lround(result.percent() * 100));
    return number(value / 100) + "." + (value % 100 < 10 ? "0" : "") + number(value % 100) + "%";
}

struct AutoEdge {
    Microseconds at{};
    int player{}, lane{};
    bool down{};
};

struct TempoMarker {
    Microseconds at{};
    bool faster{};
    std::string detail;
};

struct PlayTrack {
    PlayTrack(Chart selected, PlayerOptions chosen, int pad, Microseconds from, Microseconds to, FailMode failMode,
              int scrollPercent)
        : chart(std::move(selected)), judge(chart, failMode), options(std::move(chosen)), pad(pad),
          scrollPercent(scrollPercent),
          initialFailMode(failMode),
          footwork(options.learning ? std::optional{planFootwork(chart)} : std::nullopt),
          feet(footwork ? footwork->feet : std::vector<Foot>{}),
          timeline(failMode == FailMode::atEnd ? displayTimeline(chart, from, to) : std::vector<TimelineSpan>{})
    {
        for (const auto& span : timeline) {
            if (span.bpm == 0) continue;
            slowestBpm = slowestBpm ? std::min(slowestBpm, span.bpm) : span.bpm;
            fastestBpm = std::max(fastestBpm, span.bpm);
        }
        for (const auto& cue : tempoCues(chart, timeline)) {
            const bool faster = cue.changePercent > 0;
            std::ostringstream detail;
            detail.imbue(std::locale::classic());
            detail << (faster ? "up " : "down ") << std::fixed << std::setprecision(0)
                   << std::abs(cue.changePercent) << '%';
            tempoMarkers.push_back({cue.at, faster, detail.str()});
        }
        for (const auto& note : chart.notes) {
            heads.push_back(beatAtSongTime(chart, note.at));
            tails.push_back(beatAtSongTime(chart, note.ends));
        }
    }

    float pixelsPerBeat() const { return gameplayTileSize * scrollPercent / 100.0f; }

    void advance(Microseconds at)
    {
        replayEvents.push_back({at, ReplayAction::advance});
        judge.advance(at);
    }

    Chart chart;
    Judge judge;
    PlayerOptions options;
    const int pad;
    const int scrollPercent;
    const FailMode initialFailMode;
    const Chart* sourceChart{};
    bool recordsGrade{};
    bool fullChart{true}, perfectCombo{};
    Microseconds joinedAt{};
    std::vector<ReplayEvent> replayEvents;
    std::optional<FootworkPlan> footwork;
    std::optional<StepAdvice> advice;
    std::vector<Foot> feet;
    std::array<bool, 8> held{};
    std::array<std::optional<Microseconds>, 8> pressedAt{};
    std::array<std::optional<JudgedTap>, 8> lastHit{};
    std::vector<double> heads, tails;
    std::vector<TimelineSpan> timeline;
    std::vector<TempoMarker> tempoMarkers;
    double slowestBpm{}, fastestBpm{};
    std::size_t firstNote{};
};

// Excerpts get the same listening time at full tempo and at slower playback rates.
constexpr Microseconds excerptLeadAtRate(int rate) { return excerptLead * rate / 100; }

struct PracticeRange {
    Microseconds target{}, end{};
    int rate{100};
    bool seek{};

    Microseconds start() const { return seek ? target : target - excerptLeadAtRate(rate); }
};

AudioCountIn countInAtRecordingStart(const Chart& chart, int songOffsetMs)
{
    if (chart.tempo.empty()) return {500'000, 0};
    const auto period = 60'000'000.0 / chart.tempo.front().bpm;
    if (period < 100'000 || period > 2'000'000) return {500'000, 0};
    const auto beat = beatAtSongTime(chart, -songOffsetMs * 1000LL);
    return {std::llround(period), std::llround((std::ceil(beat) - beat) * period)};
}

Microseconds practiceEnd(Microseconds start, Microseconds songEnd)
{
    return std::min(std::max<Microseconds>(start + practiceDuration, 1'000'000), songEnd);
}

Microseconds timelineTimeAt(const SDL_FRect& bar, float x, Microseconds from, Microseconds to)
{
    const double fraction = std::clamp((x - bar.x) / static_cast<double>(bar.w), 0.0, 1.0);
    return from + std::llround((to - from) * fraction);
}

constexpr SDL_Color stallBlue{120, 224, 255, 255};

SDL_Color timelineColor(double bpm, double low, double high)
{
    if (!bpm) return stallBlue;
    constexpr SDL_Color green{121, 222, 105, 255}, amber{251, 206, 96, 255}, red{246, 80, 86, 255};
    const double fraction = high > low ? std::clamp((bpm - low) / (high - low), 0.0, 1.0) : 0;
    const auto from = fraction < .5 ? green : amber;
    const auto to = fraction < .5 ? amber : red;
    const auto blend = [&](Uint8 a, Uint8 b) {
        return static_cast<Uint8>(std::lround(std::lerp(a, b, fraction < .5 ? 2 * fraction : 2 * fraction - 1)));
    };
    return {blend(from.r, to.r), blend(from.g, to.g), blend(from.b, to.b), 255};
}

struct TimingHistogramDisplay {
    float height{111};
    bool compact{};
    std::optional<Microseconds> latestHit;
};

template <int bins = 59>
void drawTimingHistogram(SDL_Renderer* r, const auto& errors, float x, float y, float span,
                         TimingHistogramDisplay display = {})
{
    constexpr auto limit = Judge::hitWindow;
    constexpr std::array boundaries{-limit, -tapWindows[2], -tapWindows[1], -tapWindows[0],
                                    tapWindows[0], tapWindows[1], tapWindows[2], limit};
    constexpr std::array bands{Judgment::good, Judgment::great, Judgment::perfect, Judgment::marvelous,
                               Judgment::perfect, Judgment::great, Judgment::good};
    constexpr std::array<SDL_Color, 4> colors{ink, lime, aqua, {242, 201, 115, 255}};
    const float tall = display.height;
    const auto offsetX = [&](double offset) -> float { return x + span * (offset + limit) / (2 * limit); };
    const auto binEdge = [&](int bin) { return x + span * bin / bins; };
    std::array<int, bins> hits{};
    double errorTotal{};
    int count = 0;
    for (const auto error : errors) {
        const int bin = static_cast<int>((error + limit) * bins / (2 * limit));
        ++hits[std::clamp(bin, 0, bins - 1)];
        errorTotal += error;
        ++count;
    }
    const int peak = std::max(1, *std::ranges::max_element(hits));
    fill(r, x, y, span, tall + 1, {9, 21, 31, 255});
    for (int bin = 0; bin < bins; ++bin) {
        if (!hits[bin]) continue;
        const auto offset = ((2 * bin + 1) * limit / bins) - limit;
        const auto grade = std::ranges::lower_bound(tapWindows, std::abs(offset)) - tapWindows.begin();
        const float left = binEdge(bin), right = binEdge(bin + 1);
        const float h = tall * hits[bin] / peak;
        fill(r, left, y + tall - h, right - left, h, colors[grade]);
    }
    outline(r, x, y, span, tall + 1, {76, 107, 126, 255});
    for (std::size_t i = 1; i + 1 < boundaries.size(); ++i) {
        const float at = offsetX(boundaries[i]);
        verticalRule(r, at, y, tall + 4, {6, 16, 27, 255}, 4);
        verticalRule(r, at, y, tall + 4, {185, 209, 221, 255}, 2);
    }
    const auto dottedGuide = [&](float at, float phase, SDL_Color color) {
        for (float dot = y + 2 + phase; dot + 3 < y + tall; dot += 8) {
            verticalRule(r, at, dot - .5f, 4, {6, 16, 27, 255}, 4);
            verticalRule(r, at, dot, 3, color, 2);
        }
    };
    dottedGuide(offsetX(0), 0, ink);
    constexpr float labelSize = 1.0f, labelInset = 8;
    const auto* font = UiFont::forRenderer(r);
    const float lateWidth = font ? font->measure(labelSize, "Late", 100) : 0;
    if (count && !display.compact) {
        constexpr SDL_Color meanBlue{94, 177, 255, 255};
        const float mean = offsetX(errorTotal / count);
        // Interleave the dots when the mean is close to the exact center.
        dottedGuide(mean, 4, meanBlue);
        const float halfTag = (font ? font->measure(labelSize, "You", 100) : 0) / 2 + 3;
        const float labelX = std::clamp(mean, x + halfTag + 1, x + span - halfTag - 1);
        const float earlyWidth = font ? font->measure(labelSize, "Early", 100) : 0;
        const bool overlapsCorner = labelX - halfTag < x + labelInset + earlyWidth
            || labelX + halfTag > x + span - labelInset - lateWidth;
        const float labelY = y + (overlapsCorner ? 18 : 2);
        fill(r, labelX - halfTag, labelY, 2 * halfTag, 17, {9, 21, 31, 235});
        centeredText(r, labelX, labelY + 1, labelSize, meanBlue, "You");
    }
    if (display.latestHit) {
        const float at = std::clamp(offsetX(*display.latestHit), x + 3, x + span - 3);
        verticalRule(r, at, y + 21, tall - 20, {6, 16, 27, 255}, 6);
        verticalRule(r, at, y + 21, tall - 20, selection, 3);
        fill(r, at - 3, y + tall, 6, 5, selection);
    }
    text(r, x + labelInset, y + 3, labelSize, quiet, "Early");
    text(r, x + span - labelInset - lateWidth, y + 3, labelSize, quiet, "Late");
    if (display.compact) return;
    for (std::size_t i = 0; i < bands.size(); ++i) {
        const float left = offsetX(boundaries[i]), right = offsetX(boundaries[i + 1]);
        const auto band = bands[i];
        // Perfect is the narrowest band. Use a little of the adjoining label space.
        const bool narrow = band == Judgment::perfect;
        const float shift = narrow ? (i < bands.size() / 2 ? -6.0f : 6.0f) : 0;
        const float available = right - left + (narrow ? 6.0f : -8.0f);
        centeredText(r, (left + right) / 2 + shift, y + tall + 9, 1, colors[static_cast<int>(band)],
                     judgmentName(band), 12, available);
    }
}

class Play {
public:
    Play(SDL_Renderer* render, const Song& selected, const Chart& steps, const Chart* other,
         std::array<PlayerOptions, 2> options, int activePad, bool autoplay, int volume, FailMode failMode,
         bool refining = false, int initialOffset = 0, int songOffsetMs = 0, int tempo = normalTempo)
        : song(selected), audio(song.music, firstStep(steps, other) + songOffsetMs * 1000LL, tempo),
          refinement(initialOffset), renderer(render),
          timelinePad_(other || steps.style == ChartStyle::couples ? 0 : activePad),
          failMode_(refining ? FailMode::atEnd : failMode), refining_(refining),
          autoplay_(autoplay), songOffsetMs_(songOffsetMs)
    {
        const auto trackFailMode = other && failMode_ == FailMode::immediate ? FailMode::immediateContinue : failMode_;
        const auto peakBpm = chartBpmRange(steps)[1];
        if (steps.style == ChartStyle::couples) {
            for (int player = 0; player < 2; ++player)
                tracks_.push_back(std::make_unique<PlayTrack>(
                    couplePart(steps, player), options[player], player, 0, length(), trackFailMode,
                    options[player].speed.resolve(peakBpm)));
        } else {
            tracks_.push_back(std::make_unique<PlayTrack>(steps, options[0], other ? 0 : activePad,
                                                         0, length(), trackFailMode, options[0].speed.resolve(peakBpm)));
            if (other)
                tracks_.push_back(std::make_unique<PlayTrack>(*other, options[1], 1, 0, length(), trackFailMode,
                                                              options[1].speed.resolve(chartBpmRange(*other)[1])));
        }
        for (int player = 0; player < count(); ++player) {
            tracks_[player]->sourceChart = player == 1 && other ? other : &steps;
            tracks_[player]->recordsGrade = !autoplay && !refining_;
        }
        if (!refining_) {
            stillBackground = loadBackgroundArtwork();
            if (!song.video.empty()) video = std::make_unique<Video>(song.video);
        }
        if (autoplay) {
            for (int player = 0; player < count(); ++player) {
                const auto& notes = track(player).chart.notes;
                std::array<std::optional<Microseconds>, 8> following{};
                for (auto it = notes.rbegin(); it != notes.rend(); ++it) {
                    auto up = it->ends > it->at ? it->ends : it->at + 1'000;
                    if (following[it->lane]) up = std::min(up, *following[it->lane]);
                    demo.push_back({it->at, player, it->lane, true});
                    if (it->roll) {
                        for (auto tap = it->at + Judge::rollWindow / 2; tap < up; tap += Judge::rollWindow / 2) {
                            demo.push_back({tap - 1'000, player, it->lane, false});
                            demo.push_back({tap, player, it->lane, true});
                        }
                    }
                    demo.push_back({up, player, it->lane, false});
                    following[it->lane] = it->at;
                }
            }
            std::ranges::stable_sort(demo, [](const AutoEdge& a, const AutoEdge& b) {
                return std::tie(a.at, a.down) < std::tie(b.at, b.down);
            });
        }
        audio.setVolume(volume);
        audio.start();
        std::cout << "play_started song=" << std::quoted(song.title)
                  << " chart=" << std::quoted(steps.difficulty) << " notes=" << steps.notes.size()
                  << " players=" << count() << " style=" << chartStyleName(steps.style)
                  << " mode=" << (refining_ ? "calibration" : allowsPractice() ? "practice" : "arcade")
                  << " audio_s=" << audio.duration() / 1e6
                  << " tempo_pct=" << audio.rate()
                  << " song_offset_ms=" << songOffsetMs_
                  << " device_buffer_ms=" << audio.bufferDelay() / 1000.0
                  << " video=" << std::quoted(toUtf8(song.video.filename()))
                  << " autoplay=" << autoplay << " refinement=" << refining_ << std::endl;
    }

    Play(SDL_Renderer* render, const Play& original, const std::vector<float>& pcm, PracticeRange range,
         int volume, int songOffsetMs)
        : song(original.song),
          audio(pcm, std::min<Microseconds>(range.start() + songOffsetMs * 1000LL,
                                           std::max<Microseconds>(0, original.length() - 1'000)),
                std::max<Microseconds>(1'000, range.end + songOffsetMs * 1000LL), range.rate,
                range.seek ? AudioCountIn{} : countInAtRecordingStart(original.track(0).chart, songOffsetMs)),
          renderer(render), timelinePad_(original.timelinePad_), stillBackground(original.stillBackground),
          autoplay_(range.seek && original.autoplay_),
          songOffsetMs_(songOffsetMs),
          fullSongLength_(original.length()), practice_(range)
    {
        if (!range.seek) excerptListenUntil_ = range.start() + audio.mediaDelta(excerptListen);
        for (const auto& originalTrack : original.tracks_) {
            const auto& source = originalTrack->chart;
            const auto first = std::ranges::lower_bound(source.notes, range.target, {}, &Note::at);
            const auto end = std::ranges::lower_bound(source.notes, range.end, {}, &Note::at);
            const auto firstMine = std::ranges::lower_bound(source.mines, range.target, {}, &Mine::at);
            const auto endMine = std::ranges::lower_bound(source.mines, range.end, {}, &Mine::at);
            Chart chart{source.difficulty, source.meter, {first, end}, source.style, source.freezes, source.tempo,
                        {firstMine, endMine}};
            for (auto& note : chart.notes) {
                note.ends = std::min(note.ends, range.end);
                std::erase_if(note.holdTicks, [&](auto at) { return at >= range.end; });
            }
            auto track = std::make_unique<PlayTrack>(std::move(chart), originalTrack->options, originalTrack->pad,
                                                     0, length(), failMode_, originalTrack->scrollPercent);
            track->sourceChart = originalTrack->sourceChart;
            track->slowestBpm = originalTrack->slowestBpm;
            track->fastestBpm = originalTrack->fastestBpm;
            track->timeline = originalTrack->timeline;
            track->tempoMarkers = originalTrack->tempoMarkers;
            tracks_.push_back(std::move(track));
        }
        if (range.seek && !song.video.empty()) {
            const auto start = static_cast<Microseconds>(
                std::max<Microseconds>(0, range.target + songOffsetMs_ * 1000LL - song.videoStart) * song.videoRate);
            video = std::make_unique<Video>(song.video, start);
        }
        if (range.seek) {
            const auto first = std::ranges::lower_bound(original.demo, range.target, {}, &AutoEdge::at);
            demo.assign(first, original.demo.end());
        }
        audio.setVolume(volume);
        audio.start();
        std::cout << (range.seek ? "seek_started" : "practice_started")
                  << " from_ms=" << range.target / 1000 << " to_ms=" << range.end / 1000
                  << " rate=" << range.rate << " song_offset_ms=" << songOffsetMs_ << std::endl;
    }

    Play(SDL_Renderer* render, const Song& selected, const Chart& chart, const std::vector<float>& pcm,
         Microseconds from, Microseconds to, int rate, int songOffsetMs, std::span<const Foot> feet,
         std::array<PlayerOptions, 2> options, int activePad, bool versus, int volume)
        : song(selected), audio(pcm, from + songOffsetMs * 1000LL, to + songOffsetMs * 1000LL, rate,
                                countInAtRecordingStart(chart, songOffsetMs)),
          renderer(render), timelinePad_(activePad), songOffsetMs_(songOffsetMs), lessonFrom_(from)
    {
        if (!song.music.empty()) excerptListenUntil_ = from + audio.mediaDelta(excerptListen);
        const auto peakBpm = chartBpmRange(chart)[1];
        for (int index = 0; index < (versus ? 2 : 1); ++index) {
            const int pad = versus ? index : activePad;
            options[pad].learning = true;
            const auto scrollPercent = options[pad].speed.resolve(peakBpm);
            auto track = std::make_unique<PlayTrack>(chart, std::move(options[pad]), pad, from, length(), failMode_,
                                                     scrollPercent);
            for (std::size_t note = 0; note < feet.size(); ++note)
                if (feet[note] != Foot::none) track->feet[note] = feet[note];
            tracks_.push_back(std::move(track));
        }
        audio.setVolume(volume);
        audio.start();
    }

    int count() const { return static_cast<int>(tracks_.size()); }
    const PlayTrack& track(int player) const { return *tracks_[player]; }
    int songOffsetMs() const { return songOffsetMs_; }

    void beginReplay(int offset, std::string_view lesson = {})
    {
        replayLesson_ = lesson;
        replayOffset_ = offset;
        replayClock_ = SDL_GetTicksNS();
        replayStart_ = chartTime(replayClock_, offset);
        replayStartedMs_ = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
    }

    void saveReplay(ReplayStore& store, ReplayEnd end)
    {
        if (replaySaved_) return;
        if (!replayEnd_) replayEnd_ = end == ReplayEnd::complete && arcadeFailed() ? ReplayEnd::failed : end;
        std::vector<ReplayTrack> entries;
        entries.reserve(tracks_.size());
        for (const auto& track : tracks_) {
            const auto style = track->sourceChart ? track->sourceChart->style : track->chart.style;
            entries.push_back({track->chart, track->judge, track->replayEvents, profileKey(track->options.name),
                               track->pad, style, track->sourceChart,
                               track->fullChart && !practice_ && !lessonFrom_ && !refining_, track->joinedAt,
                               track->initialFailMode, track->scrollPercent, track->options.learning});
        }
        const auto mode = refining_ ? ReplayMode::songSync : lessonFrom_ ? ReplayMode::lesson
            : testing() ? ReplayMode::test : practicing() ? ReplayMode::excerpt
            : allowsPractice() ? ReplayMode::practice : ReplayMode::arcade;
        store.save({song, entries, replayStartedMs_, mode, *replayEnd_, autoplay_, audio.rate(), replayOffset_,
                    songOffsetMs_, replayStart_, practice_ ? practice_->target : lessonFrom_.value_or(0),
                    hasTicked_ ? time : replayStart_, length(), replayLesson_});
        replaySaved_ = true;
    }
    float fieldCenter(int player) const
    {
        return count() == 2 ? width * (player ? 0.75f : 0.25f) : width / 2.0f;
    }
    bool hasPerfectCombo() const
    {
        return std::ranges::any_of(tracks_, [](const auto& track) { return track->perfectCombo; });
    }

    bool hasStepAdvice() const
    {
        return std::ranges::any_of(tracks_, [](const auto& track) { return track->advice.has_value(); });
    }

    std::unique_ptr<Play> restart(int volume) const
    {
        const auto& first = track(0);
        const Chart* second = nullptr;
        std::array<PlayerOptions, 2> options{first.options, {}};
        if (count() == 2) {
            options[1] = track(1).options;
            if (first.sourceChart->style == ChartStyle::single) second = track(1).sourceChart;
        }
        return std::make_unique<Play>(renderer, song, *first.sourceChart, second, std::move(options), first.pad,
                                      autoplay_, volume, failMode_, false, 0, songOffsetMs_, audio.rate());
    }

    const PlayerOptions* optionsOnPad(int pad) const
    {
        const auto player = std::ranges::find_if(tracks_, [pad](const auto& track) {
            return track->pad == pad || track->chart.style == ChartStyle::doubles;
        });
        return player != tracks_.end() ? &(*player)->options : nullptr;
    }

    bool canJoin(int pad) const
    {
        return count() == 1 && !optionsOnPad(pad) && !practice_ && !lessonFrom_ && !refining_ && demo.empty() && !audio.paused()
            && !arcadeFailed() && time <= track(0).chart.notes.back().at;
    }

    bool join(int pad, PlayerOptions options, int offset)
    {
        if (!canJoin(pad)) return false;
        const auto at = chartTime(SDL_GetTicksNS(), offset);
        const auto& source = track(0).chart;
        const auto first = std::ranges::lower_bound(source.notes, at, {}, &Note::at);
        if (first == source.notes.end()) return false;
        Chart chart{source.difficulty, source.meter, {first, source.notes.end()}, source.style, source.freezes, source.tempo};
        const auto rules = failMode_ == FailMode::immediate ? FailMode::immediateContinue : failMode_;
        const auto scrollPercent = options.speed.resolve(chartBpmRange(source)[1]);
        auto entrant = std::make_unique<PlayTrack>(std::move(chart), std::move(options), pad, 0, length(), rules,
                                                   scrollPercent);
        entrant->sourceChart = track(0).sourceChart;
        entrant->fullChart = first == source.notes.begin();
        entrant->joinedAt = std::max<Microseconds>(0, at);
        tracks_.push_back(std::move(entrant));
        tracks_[0]->replayEvents.push_back({at, ReplayAction::continueAfterFailure});
        tracks_[0]->judge.continueAfterFailure();
        if (pad == 0) std::swap(tracks_[0], tracks_[1]);
        return true;
    }

    void pause(int offset)
    {
        audio.pause();
        const auto now = SDL_GetTicksNS();
        time = chartTime(now, offset);
        hasTicked_ = true;
        for (auto& track : tracks_)
            track->replayEvents.push_back({.at = time, .action = ReplayAction::pause, .elapsed = replayElapsed(now)});
        reportFrames();
        frames.restartInterval();
    }

    void resume(Uint64 now)
    {
        audio.resume();
        for (auto& track : tracks_)
            track->replayEvents.push_back({.at = time, .action = ReplayAction::resume, .elapsed = replayElapsed(now)});
    }

    void edge(Uint64 stamp, int lane, bool down, int offset, int source, int player = 0,
              std::optional<bool> rawDown = {}, ReplaySource origin = ReplaySource::none)
    {
        if (origin == ReplaySource::none) origin = source < 0 ? ReplaySource::keyboard : ReplaySource::pad;
        ReplayEvent event{chartTime(stamp, offset), ReplayAction::input, lane, down,
                          rawDown.value_or(down), origin, replayElapsed(stamp)};
        if (refining_) {
            if (refinementSource && *refinementSource != source) {
                event.action = ReplayAction::ignoredInput;
                tracks_[player]->replayEvents.push_back(event);
                return;
            }
            if (down && !refinementSource) refinementSource = source;
        }
        const auto hit = step(player, event);
        if (refining_ && hit) refinement.tap(hit->at, hit->error, audio.position(stamp));
    }

    bool refining() const { return refining_; }
    bool practicing() const { return practice_.has_value(); }
    bool testing() const { return practice_ && practice_->seek; }
    bool allowsPractice() const { return failMode_ == FailMode::atEnd && !refining_ && !lessonFrom_; }
    bool arcadeFailed() const
    {
        return failMode_ == FailMode::immediate && std::ranges::all_of(tracks_, [](const auto& track) {
            return track->judge.result().failed;
        });
    }
    bool ended() const
    {
        return arcadeFailed() || (audio.ended() && time >= length()) || (refining_ && time >= SongCalibration::duration);
    }
    Microseconds length() const
    {
        if (practice_) return practice_->end;
        if (lessonFrom_) return audio.duration() - songOffsetMs_ * 1000LL;
        return refining_ ? std::min(audio.duration(), SongCalibration::duration) : audio.duration();
    }
    Microseconds resultDuration() const { return arcadeFailed() ? std::clamp(time, Microseconds{0}, length()) : length(); }

    std::optional<Microseconds> timelineHit(float x, float y) const
    {
        if (!allowsPractice()) return {};
        const SDL_FPoint point{x, y};
        const auto [left, top, span, thickness] = gameplayTimeline;
        const SDL_FRect hit{left, top - 5, span, thickness + 10};
        if (SDL_PointInRectFloat(&point, &hit))
            return timelineTimeAt(gameplayTimeline, x, 0, timelineEnd());
        return {};
    }

    void releasePlayback()
    {
        audio.stop();
        video.reset();
        videoTexture.reset();
    }

    void feedAutoplay(Uint64 stamp, int offset)
    {
        const auto now = chartTime(stamp, offset);
        while (nextDemo < demo.size() && demo[nextDemo].at <= now) {
            const auto& edge = demo[nextDemo++];
            step(edge.player, {edge.at, ReplayAction::input, edge.lane, edge.down, edge.down, ReplaySource::autoplay});
        }
    }

    Uint64 tick(Uint64 stamp, int offset, bool background)
    {
        time = chartTime(stamp, offset);
        hasTicked_ = true;
        if (arcadeFailed()) return 0;
        for (auto& player : tracks_) {
            player->advance(time);
            while (player->firstNote < player->chart.notes.size()
                   && player->chart.notes[player->firstNote].ends < time - 520'000)
                ++player->firstNote;
        }
        const auto videoClock = time + songOffsetMs_ * 1000LL;
        if (video && background && videoClock >= song.videoStart) {
            const auto videoStarted = SDL_GetTicksNS();
            const auto videoTime = static_cast<Microseconds>((videoClock - song.videoStart) * song.videoRate);
            if (video->take(videoTime, frame)) {
                if (!videoTexture || frame.width != videoTexture->w || frame.height != videoTexture->h) {
                    videoTexture.reset(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_IYUV, SDL_TEXTUREACCESS_STREAMING,
                                                         frame.width, frame.height));
                    verify(videoTexture != nullptr, "Create video texture");
                }
                const int size = frame.width * frame.height;
                verify(SDL_UpdateYUVTexture(videoTexture.get(), nullptr, frame.pixels.data(), frame.width,
                           frame.pixels.data() + size, frame.width / 2,
                           frame.pixels.data() + size + size / 4, frame.width / 2), "Upload video");
                ++videoFrames;
            }
            return SDL_GetTicksNS() - videoStarted;
        }
        return 0;
    }

    void framePresented(Uint64 stamp, const FrameWork& work)
    {
        frames.record(stamp, work, videoFrames, time >= 0 && time < length());
        if (frames.window.seconds() >= 5 || time >= length()) reportFrames();
    }

    void reportFrames()
    {
        const auto& window = frames.window;
        if (!window.count) return;
        const auto media = video ? video->stats() : Video::Stats{};
        const auto seconds = window.seconds();
        std::cout << "frame_window song=" << std::quoted(song.title)
                  << " at_s=" << std::min(time, length()) / 1e6 << " elapsed_s=" << seconds
                  << " fps=" << window.count / seconds << " max_ms=" << window.worstMs
                  << " over_33ms=" << window.slow << " present_errors=" << window.presentErrors
                  << " video_fps=" << window.uploads / seconds
                  << " decoded=" << media.decoded - loggedVideo.decoded
                  << " dropped=" << media.dropped - loggedVideo.dropped << " queue=" << media.queued
                  << " note_cursor=" << tracks_.front()->firstNote << " video_at_s=" << (videoFrames ? frame.at / 1e6 : -1.0);
        constexpr std::array labels{"audio", "input", "update", "video", "draw", "present"};
        for (std::size_t i = 0; i < labels.size(); ++i) {
            std::cout << ' ' << labels[i] << "_avg_ms=" << window.total[i] / (1e6 * window.count)
                      << ' ' << labels[i] << "_max_ms=" << window.peak[i] / 1e6;
        }
        std::cout << std::endl;
        loggedVideo = media;
        frames.window = {};
    }

    void complete()
    {
        reportFrames();
        if (!refining_ && !arcadeFailed()) {
            for (auto& player : tracks_) {
                player->advance(86'401'000'000LL);
                player->perfectCombo = player->fullChart && player->judge.perfectCombo();
            }
        }
        auto& intervals = frames.intervals;
        std::ranges::sort(intervals);
        const auto p99 = intervals.empty() ? 0 : intervals[(intervals.size() - 1) * 99 / 100];
        const auto worst = intervals.empty() ? 0 : intervals.back();
        const auto over33 = intervals.end() - std::ranges::upper_bound(intervals, 33.4);
        Result result;
        for (const auto& player : tracks_) {
            const auto& score = player->judge.result();
            result.hits += score.hits;
            result.misses += score.misses;
            result.holds += score.holds;
            result.dropped += score.dropped;
            if (!refining_ && !autoplay_ && !lessonFrom_ && score.hits && score.misses + score.dropped >= 2) {
                if (!player->footwork) player->footwork = planFootwork(player->chart);
                player->advice = repeatedStepMistake(*player->footwork, player->judge);
            }
            if (!refining_) {
                std::cout << "player_result name=" << std::quoted(displayName(player->options))
                          << " chart=" << std::quoted(player->chart.difficulty)
                          << " ex=" << score.points << " max_ex=" << score.possible
                          << " life_pct=" << 100.0 * score.life / Result::maxLife
                          << " score=" << score.arcadeScore << " grade=" << score.grade()
                          << " mines_hit=" << score.minesHit
                          << " perfect_combo=" << player->perfectCombo
                          << " timed_presses=" << player->judge.taps().size() << std::endl;
            }
        }
        const auto media = video ? video->stats() : Video::Stats{};
        std::cout << "play_complete hits=" << result.hits << " misses=" << result.misses
                  << " holds=" << result.holds << " dropped_holds=" << result.dropped
                  << " keyboard_or_pad_edges=" << edges << " video_uploaded=" << videoFrames
                  << " video_decoded=" << media.decoded
                  << " video_skipped=" << media.dropped
                  << " frame_samples=" << intervals.size() << " render_p99_ms=" << p99
                  << " render_max_ms=" << worst << " render_over_33ms=" << over33 << std::endl;
        if (video && !video->error().empty()) std::cerr << "Video: " << video->error() << '\n';
    }

    void draw(bool background, const Arrows& arrows, bool lapFinished = false, const Lesson* lesson = nullptr)
    {
        if (auto* artwork = background && videoTexture ? videoTexture.get() : stillBackground.get()) {
            const float scale = std::max(width / static_cast<float>(artwork->w),
                                         height / static_cast<float>(artwork->h));
            const float w = artwork->w * scale, h = artwork->h * scale;
            const SDL_FRect dst{(width - w) / 2, (height - h) / 2, w, h};
            SDL_RenderTexture(renderer, artwork, nullptr, &dst);
            fill(renderer, 0, 0, width, height, {5, 11, 23, 118});
        }
        fill(renderer, 0, 0, width, 54, {7, 17, 27, 242});
        horizontalRule(renderer, 0, 53, width, {49, 78, 86, 255});
        const bool liveTiming = lesson && lesson->showsLiveTiming();
        text(renderer, 35, 17, 2, ink, lesson ? lesson->title : std::string_view(song.title), 46);
        if (lessonFrom_) text(renderer, 1026, 21, 1, quiet, audio.rate() == normalTempo ? "LEARNING" : "REHEARSAL 70%");
        else if (practice_ || audio.rate() != normalTempo)
            text(renderer, 1026, 21, 1, quiet, (testing() ? "TEST PLAYBACK " : "PRACTICE ") + number(audio.rate()) + "%");
        for (int player = 0; player < count(); ++player) {
            drawTrack(player, arrows, liveTiming);
            if (liveTiming) drawLiveTiming(track(player), fieldCenter(player));
            if (lessonFrom_) drawLessonPlayer(track(player), fieldCenter(player));
            else if (!refining_) drawPlayerStatus(track(player));
        }
        if (refining_) {
            constexpr float x = 24, y = 114, w = 400, h = 205;
            const auto& recent = refinement.recentErrors();
            const auto current = static_cast<int>(std::lround(refinement.offsetAt(audio.position(SDL_GetTicksNS())) / 1000.0));
            fill(renderer, x, y, w, h, {13, 28, 46, 255});
            outline(renderer, x, y, w, h, {42, 72, 105, 255});
            text(renderer, x + 12, y + 11, 1.28f, aqua, "Song Sync");
            centeredText(renderer, x + w - 76, y + 11, 1.15f, ink, "Offset " + signedMs(current), 20, 140);
            text(renderer, x + 12, y + 38, 1, quiet, "Recent hits " + number(static_cast<int>(recent.size())) + "/"
                 + number(static_cast<int>(SongCalibration::historySize)));
            drawTimingHistogram<31>(renderer, recent, x + 12, y + 61, w - 24);
        }
        if (testing() && lapFinished) {
            fill(renderer, 500, 307, 280, 77, {9, 22, 33, 252});
            centeredText(renderer, 640, 334, 2, lime, "End of song");
        }
        if (failMode_ == FailMode::atEnd) drawTimeline();
    }

    const Song& song;
    Audio audio;
    SongCalibration refinement;

private:
    std::shared_ptr<SDL_Texture> loadBackgroundArtwork() const
    {
        const auto& path = song.previewArtwork.back();
        if (path.empty()) return {};
        try {
            const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> pixels(
                decodeArtwork(path, 960), SDL_DestroySurface);
            verify(pixels != nullptr, "Decode song background");
            auto* artwork = SDL_CreateTextureFromSurface(renderer, pixels.get());
            verify(artwork != nullptr, "Create song background texture");
            return {artwork, SDL_DestroyTexture};
        } catch (const std::exception& error) {
            std::cerr << "Song background: " << error.what() << '\n';
            return {};
        }
    }

    Microseconds replayElapsed(Uint64 stamp) const
    {
        return static_cast<Microseconds>(stamp / 1000) - static_cast<Microseconds>(replayClock_ / 1000);
    }

    Microseconds chartTime(Uint64 stamp, int offset) const
    {
        const auto position = audio.position(stamp);
        const auto applied = refining_ ? refinement.offsetAt(position) : offset * 1000LL;
        return position - audio.mediaDelta(applied) - songOffsetMs_ * 1000LL;
    }

    std::string excerptCue() const
    {
        if (!excerptListenUntil_) return {};
        const auto target = practice_ ? practice_->target : track(0).chart.notes.front().at;
        const auto remaining = target - time;
        if (remaining > audio.mediaDelta(excerptLead)) return "Find the beat";
        if (remaining <= 0) return remaining > -audio.mediaDelta(400'000) ? "Go!" : "";
        const auto second = audio.mediaDelta(1'000'000);
        return "Starts in " + number(static_cast<int>((remaining + second - 1) / second));
    }

    void drawLessonPlayer(const PlayTrack& field, float center) const
    {
        const auto& result = field.judge.result();
        const auto tint = learningPadColors[field.pad];
        centeredText(renderer, center, height - 16, 1.07f, tint,
                     field.options.name + "   ·   " + number(result.hits) + "/"
                         + number(static_cast<int>(field.chart.notes.size())) + " hits", 55, 370, true);
    }

    void drawLiveTiming(const PlayTrack& field, float center) const
    {
        constexpr float w = 480, h = 128, y = timingLessonPanelTop;
        const float x = center - w / 2;
        const auto& taps = field.judge.taps();
        const bool missed = field.judge.lastJudgmentWasMiss();
        const auto latest = taps.empty() || missed ? std::nullopt : std::optional{taps.back().error};
        std::string cue = missed ? "Missed · Match the next beat" : "Aim for the center";
        auto color = missed ? coral : quiet;
        if (latest) {
            if (std::abs(*latest) <= tapWindows[0]) {
                cue = "On time";
                color = readyGreen;
            } else {
                const auto ms = static_cast<int>(std::lround(std::abs(*latest) / 1000.0));
                cue = number(ms) + (*latest < 0 ? " ms early · Step later" : " ms late · Step earlier");
                color = selection;
            }
        }

        fill(renderer, x, y, w, h, {13, 28, 46, 255});
        outline(renderer, x, y, w, h, {76, 107, 126, 255});
        text(renderer, x + 14, y + 10, 1.45f, learningPadColors[field.pad], "Timing");
        centeredText(renderer, center + 35, y + 20, 1.44f, color, cue, 42, w - 156, true);
        drawTimingHistogram<39>(renderer, taps | std::views::transform(&JudgedTap::error), x + 14, y + 38, w - 28,
                                {.height = 64, .compact = true, .latestHit = latest});
        centeredText(renderer, center, y + 118, 1, quiet, "On beat", 10, w - 28, true);
    }

    static Microseconds firstStep(const Chart& first, const Chart* second)
    {
        return second ? std::min(first.notes.front().at, second->notes.front().at) : first.notes.front().at;
    }

    std::optional<JudgedTap> step(int player, ReplayEvent event)
    {
        auto& track = *tracks_[player];
        if (track.judge.eliminated() || arcadeFailed()) event.action = ReplayAction::ignoredInput;
        track.replayEvents.push_back(event);
        if (event.action == ReplayAction::ignoredInput) return {};
        const auto at = event.at;
        const auto lane = event.lane;
        const auto down = event.down;
        if (down && !track.held[lane]) track.pressedAt[lane] = at;
        track.held[lane] = down;
        const auto hit = track.judge.input(at, lane, down);
        if (hit) track.lastHit[lane] = hit;
        ++edges;
        return hit;
    }

    void drawPlayerStatus(const PlayTrack& track)
    {
        constexpr float scoreWidth = 96, scoreY = 155;
        constexpr float barWidth = 32, barTop = 177, barBottom = height - 88;
        const float center = track.pad == 0 ? 70 : width - 70;
        const auto& score = track.judge.result();
        const auto label = score.possible ? percentage(score) : "--.--%";
        centeredText(renderer, center + 1, scoreY + 2, 1.85f, {5, 14, 25, 255}, label, 8, scoreWidth, true);
        centeredText(renderer, center, scoreY, 1.85f, ink, label, 8, scoreWidth, true);

        const float barX = center - barWidth / 2;
        constexpr float barHeight = barBottom - barTop, padding = 3;
        constexpr float innerHeight = barHeight - 2 * padding, innerWidth = barWidth - 2 * padding;
        fill(renderer, barX, barTop, barWidth, barHeight, {9, 22, 36, 248});
        if (score.life == Result::maxLife) {
            drawFullLife(barX, barTop, barWidth, barHeight);
        } else {
            outline(renderer, barX, barTop, barWidth, barHeight, {49, 78, 97, 255});
            const auto gauge = score.life < Result::maxLife / 5 ? coral : lime;
            const float level = innerHeight * score.life / Result::maxLife;
            if (level > 0)
                fill(renderer, barX + padding, barBottom - padding - level, innerWidth, level, gauge);
            for (int division = 1; division < 4; ++division) {
                const float y = barBottom - padding - innerHeight * division / 4;
                horizontalRule(renderer, barX + padding, y, innerWidth, {58, 88, 110, 150});
            }
        }
        const bool locked = score.failed && failMode_ != FailMode::atEnd;
        centeredText(renderer, center, barBottom + 5, 0.9f, locked ? coral : quiet, locked ? "Failed" : "Life");
    }

    void drawFullLife(float x, float y, float w, float h)
    {
        constexpr Microseconds period = 1'650'000;
        const float phase = (time % period) / static_cast<float>(period);
        const float pulse = 0.5f + 0.5f * std::cos(2 * std::numbers::pi_v<float> * phase);
        outline(renderer, x - 4, y - 4, w + 8, h + 8, {130, 255, 188, static_cast<Uint8>(24 + 22 * pulse)}, 2);
        outline(renderer, x - 2, y - 2, w + 4, h + 4, {150, 255, 195, static_cast<Uint8>(65 + 35 * pulse)}, 2);
        outline(renderer, x, y, w, h, {194, 255, 212, 255});

        constexpr int strips = 28;
        static constexpr auto indices = [] {
            std::array<int, strips * 6> mesh{};
            for (int row = 0; row < strips; ++row) {
                const int left = row * 2, next = left + 2;
                const std::array quad{left, left + 1, next + 1, left, next + 1, next};
                std::ranges::copy(quad, mesh.begin() + row * 6);
            }
            return mesh;
        }();
        const PixelGrid grid(renderer);
        const auto box = grid.bounds(x + 2, y + 2, w - 4, h - 4);
        std::array<SDL_Vertex, (strips + 1) * 2> vertices{};
        for (int row = 0; row <= strips; ++row) {
            const float down = row / static_cast<float>(strips);
            for (int side = 0; side < 2; ++side) {
                // Wrap the sweep so the glint enters at the bottom as it leaves the top.
                const float wave = down + phase + (side - 0.5f) * 0.1f;
                const float shine = std::max(0.0f, 1 - std::abs(wave - std::round(wave)) / 0.17f);
                const float light = 0.12f * pulse + 0.88f * shine * shine;
                const SDL_FColor shade{std::lerp(0.10f, 1.0f, light), std::lerp(0.72f, 1.0f, light),
                                       std::lerp(0.40f, 0.82f, light), 1};
                vertices[row * 2 + side] = {grid.point(box.x + box.w * side, box.y + box.h * row / strips), shade, {}};
            }
        }
        SDL_RenderGeometry(renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()), indices.data(),
                           static_cast<int>(indices.size()));
    }

    void drawTimingMarkers(int player, float left, float fieldWidth, double beat, float pixelsPerBeat)
    {
        const auto& field = track(player);
        const auto& freezes = field.chart.freezes;
        const auto end = length();
        if (time >= end || (freezes.empty() && field.tempoMarkers.empty())) return;

        constexpr float tagSize = 2.1f, tagGap = 7, padding = 8, lineHeight = 28;
        constexpr float markerBottom = height - 68;
        constexpr Microseconds cueLinger = 180'000;
        constexpr SDL_Color backing{9, 25, 37, 255};
        struct Marker {
            float y;
            SDL_Color color;
            std::string first, second;
        };
        std::vector<Marker> visible;
        const auto yAt = [&](Microseconds at) -> float {
            return receptor + (beatAtSongTime(field.chart, at) - beat) * pixelsPerBeat;
        };
        const auto stall = [&](float y, Microseconds beats, bool active) {
            const auto duration = std::to_string(beats) + (beats == 1 ? " beat" : " beats");
            if (active) visible.push_back({y, stallBlue, duration, "left"});
            else visible.push_back({y, stallBlue, "Stall for", duration});
        };
        auto stop = std::ranges::upper_bound(freezes, time, {}, &TimingFreeze::ends);
        if (stop != freezes.begin() && (stop == freezes.end() || stop->at > time)
            && time - std::prev(stop)->ends < cueLinger) stall(receptor, 0, true);
        for (; stop != freezes.end() && stop->at < end; ++stop) {
            const bool active = stop->at <= time;
            const float y = active ? receptor : yAt(stop->at);
            if (y > markerBottom) break;
            stall(y, stallBeatsRemaining(*stop, time), active);
        }
        for (auto tempo = std::ranges::lower_bound(field.tempoMarkers, time - cueLinger, {}, &TempoMarker::at);
             tempo != field.tempoMarkers.end() && tempo->at < end; ++tempo) {
            const float y = std::max(receptor, yAt(tempo->at));
            if (y > markerBottom) break;
            visible.push_back({y, tempo->faster ? coral : lime, tempo->faster ? "Speeding" : "Slowing", tempo->detail});
        }
        std::ranges::stable_sort(visible, {}, &Marker::y);

        const auto* font = UiFont::forRenderer(renderer);
        const float right = left + fieldWidth;
        const bool tagOnLeft = count() == 2 && player == 1;
        const float gutter = count() == 2 ? (tagOnLeft ? left - width / 2 : width / 2 - right) : width - 126 - right;
        const float available = gutter - 2 * (tagGap + padding);
        float previousY = 0, labelBottom = 0;
        for (const auto& marker : visible) {
            // Stops and tempo changes can share a beat. Leave both strokes visible.
            const float y = std::max(marker.y, previousY + 7);
            if (y > markerBottom) break;
            fill(renderer, left, y - 5, fieldWidth, 10, backing);
            fill(renderer, left, y - 3, fieldWidth, 6, marker.color);
            previousY = y;
            if (!font) continue;

            const auto combined = marker.first + " " + marker.second;
            const float singleWidth = font->measure(tagSize, combined, 100);
            const bool wrap = singleWidth > available;
            const float natural = wrap ? std::max(font->measure(tagSize, marker.first, 100),
                                                  font->measure(tagSize, marker.second, 100)) : singleWidth;
            const float tagWidth = std::min(natural, available) + 2 * padding;
            const float tagHeight = (wrap ? 2 : 1) * lineHeight + 8;
            const float tagTop = std::max(std::min(y - tagHeight / 2, markerBottom - tagHeight), labelBottom + 3);
            if (tagTop + tagHeight > markerBottom) continue;
            const float x = tagOnLeft ? left - tagGap - tagWidth : right + tagGap;
            fill(renderer, x, tagTop, tagWidth, tagHeight, backing);
            centeredText(renderer, x + tagWidth / 2, tagTop + 4, tagSize, marker.color,
                         wrap ? marker.first : combined, 100, tagWidth - 2 * padding);
            if (wrap)
                centeredText(renderer, x + tagWidth / 2, tagTop + lineHeight + 4, tagSize, marker.color,
                             marker.second, 100, tagWidth - 2 * padding);
            labelBottom = tagTop + tagHeight;
        }
    }

    void drawFootCue(Foot foot, float arrowX, float arrowY) const
    {
        const bool left = foot == Foot::left;
        const float inside = left ? 1 : -1;
        const float x = arrowX - inside * (gameplayTileSize / 2 - 15);
        const float y = arrowY + 27;
        const auto color = left ? aqua : selection;
        fill(renderer, x - 14, y - 10, 28, 20, {7, 18, 30, 255});
        outline(renderer, x - 14, y - 10, 28, 20, color);

        footIcon(renderer, x - inside * 6, y, color, true, foot, .43f);
        centeredText(renderer, x + inside * 6, y, 1.42f, color, left ? "L" : "R", 1, 10, true);
    }

    void drawTrack(int player, const Arrows& arrows, bool liveTiming)
    {
        const auto& field = track(player);
        const int lanes = lanesFor(field.chart.style);
        const float fieldWidth = lanes * gameplayTileSize;
        const float middle = fieldCenter(player);
        const float left = middle - fieldWidth / 2;
        const auto center = [&](int lane) { return left + gameplayTileSize * (lane + 0.5f); };
        const auto beat = beatAtSongTime(field.chart, time);
        const float pixelsPerBeat = field.pixelsPerBeat();
        const auto yAt = [&](double noteBeat) -> float {
            return receptor + (noteBeat - beat) * pixelsPerBeat;
        };
        const auto& options = field.options;
        const auto& score = field.judge.result();
        const bool listening = excerptListenUntil_ && time < *excerptListenUntil_;
        const float bottom = liveTiming ? timingLessonPanelTop - 6
            : height - padPanelHeight - (failMode_ == FailMode::atEnd ? 32 : 0);
        const float comboY = std::lerp(receptor, bottom, .5f);
        const float judgmentY = comboY - 48;
        fill(renderer, left, 64, fieldWidth, height - 83, {5, 14, 25, 197});
        if (field.judge.eliminated()) {
            centeredText(renderer, middle, height / 2 - 15, 2, coral, "Failed");
            return;
        }
        fill(renderer, left, receptor - 29, fieldWidth, 58, {66, 110, 131, 78});
        if (lanes == 8) verticalRule(renderer, middle, 105, height - 125, quiet, 2);
        if (!refining_ && score.combo > 1 && !field.perfectCombo) {
            const auto label = number(score.combo) + " combo";
            centeredText(renderer, middle + 1, comboY + 2, 1.75f, {5, 14, 25, 255}, label, 18, fieldWidth, true);
            centeredText(renderer, middle, comboY, 1.75f, ink, label, 18, fieldWidth, true);
        }
        if (failMode_ == FailMode::atEnd && !listening) drawTimingMarkers(player, left, fieldWidth, beat, pixelsPerBeat);
        for (int lane = 0; lane < lanes; ++lane) {
            const auto accent = field.held[lane] ? laneColors[lane % 4] : SDL_Color{107, 140, 158, 255};
            const auto age = field.pressedAt[lane] ? time - *field.pressedAt[lane] : -1;
            arrows.receptor(options.style, center(lane), receptor, gameplayArrowScale, lane,
                            accent, field.held[lane], beat, age);
        }

        std::array<bool, 8> holding{};
        if (!listening) {
            const ClipRect clip(renderer, {0, 0, width, bottom});
            const auto first = std::ranges::lower_bound(field.chart.mines, time - Judge::mineWindow, {}, &Mine::at);
            for (auto mine = first; mine != field.chart.mines.end(); ++mine) {
                const float y = yAt(beatAtSongTime(field.chart, mine->at));
                if (y > bottom + gameplayTileSize / 2) break;
                if (field.judge.mineHit(mine - field.chart.mines.begin())) continue;
                const float x = center(mine->lane);
                constexpr float size = 40;
                fill(renderer, x - size / 2, y - size / 2, size, size, {55, 21, 31, 255});
                outline(renderer, x - size / 2, y - size / 2, size, size, coral, 2);
                centeredText(renderer, x, y, 2.3f, coral, "×", 1, size, true);
            }
            for (std::size_t i = field.firstNote; i < field.chart.notes.size(); ++i) {
                const auto& note = field.chart.notes[i];
                float y = yAt(field.heads[i]);
                if (y > bottom + gameplayTileSize / 2) break;
                const auto state = field.judge.state(i);
                if (state != NoteState::pending && state != NoteState::holding) continue;
                if (state == NoteState::holding) {
                    y = receptor;
                    holding[note.lane] = true;
                }
                if (note.ends > note.at) {
                    const auto tailY = yAt(field.tails[i]);
                    const auto x = center(note.lane);
                    arrows.hold(options.style, options.palette, note, x, y, tailY,
                                gameplayArrowScale, bottom, state == NoteState::holding, beat);
                    if (note.roll) {
                            for (float mark = y + 30; mark < std::min(tailY, bottom); mark += 18) {
                            fill(renderer, x - 10, mark, 20, 4, {8, 25, 36, 245});
                            fill(renderer, x - 8, mark + 1, 16, 2, aqua);
                        }
                    }
                } else {
                    arrows.tap(options.style, options.palette, note, center(note.lane), y, gameplayArrowScale, beat);
                }
                if (options.learning && field.feet[i] != Foot::none)
                    drawFootCue(field.feet[i], center(note.lane), y);
            }
        }
        for (int lane = 0; lane < lanes; ++lane) {
            if (const auto& hit = field.lastHit[lane])
                arrows.hitFlash(options.style, center(lane), receptor, gameplayArrowScale, lane,
                                hit->judgment, time - (hit->at + hit->error));
            if (holding[lane] && field.pressedAt[lane])
                arrows.holdFlash(options.style, center(lane), receptor, gameplayArrowScale, lane,
                                 time - *field.pressedAt[lane]);
            if (const auto end = field.judge.holdCompletedAt(lane))
                arrows.hitFlash(options.style, center(lane), receptor, gameplayArrowScale, lane, Judgment::ok, time - *end);
        }
        if (const auto cue = excerptCue(); !cue.empty()) {
            constexpr float w = 150, h = 32, y = 58;
            const auto color = cue == "Go!" ? lime : selection;
            fill(renderer, middle - w / 2, y, w, h, {13, 28, 46, 255});
            outline(renderer, middle - w / 2, y, w, h, color);
            centeredText(renderer, middle, y + h / 2, 1.85f, color, cue, 20, w - 16, true);
        }
        if (!excerptListenUntil_ && time < (practice_ ? practice_->target : lessonFrom_ ? field.chart.notes.front().at : 0))
            centeredText(renderer, middle, 267, 2, lime, "Get ready");
        else if (const auto* feedback = field.judge.feedback(); *feedback) {
            const auto age = time - field.judge.feedbackTime();
            const auto fadeStart = audio.mediaDelta(320'000);
            const auto fadeEnd = audio.mediaDelta(440'000);
            if (age < fadeEnd) {
                const auto elapsed = std::clamp(static_cast<float>(age) / audio.mediaDelta(50'000), 0.0f, 1.0f);
                const float size = std::lerp(2.3f, 2.0f, elapsed);
                const auto alpha = static_cast<Uint8>(255 * std::min(1.0f,
                    static_cast<float>(fadeEnd - age) / (fadeEnd - fadeStart)));
                auto tint = score.combo ? lime : coral;
                tint.a = alpha;
                centeredText(renderer, middle + 1, judgmentY + 2, size, {5, 14, 25, alpha}, feedback, 18, fieldWidth, true);
                centeredText(renderer, middle, judgmentY, size, tint, feedback, 18, fieldWidth, true);
            }
        }
    }

    Microseconds timelineEnd() const
    {
        return practice_ ? fullSongLength_ : length();
    }

    void drawTimeline()
    {
        const auto [left, top, span, thickness] = gameplayTimeline;
        const bool excerpt = practice_ && !practice_->seek;
        const auto end = std::max<Microseconds>(1, timelineEnd());
        const auto origin = lessonFrom_ ? std::max<Microseconds>(0, *lessonFrom_) : 0;
        const auto from = excerpt ? std::max<Microseconds>(0, practice_->target) : origin;
        const auto to = excerpt ? std::min(practice_->end, end) : end;
        const auto xAt = [&](Microseconds at) {
            return left + span * std::clamp((at - origin) / static_cast<float>(std::max<Microseconds>(1, end - origin)), 0.0f, 1.0f);
        };
        // Keep the original chart as the timeline source when the other pad joins mid-song.
        const auto& field = track(count() == 2 ? timelinePad_ : 0);
        const PixelGrid grid(renderer);
        if (excerpt) fill(renderer, left, top, span, thickness, practiceOutside);
        for (const auto& section : field.timeline) {
            const auto start = std::max(from, section.start), end = std::min(to, section.end);
            if (start >= end) continue;
            const auto x = xAt(start), nextX = xAt(end);
            const auto color = timelineColor(section.bpm, field.slowestBpm, field.fastestBpm);
            if (!section.rampTo) {
                fill(renderer, x, top, nextX - x, thickness, color);
                continue;
            }
            const auto target = timelineColor(*section.rampTo, field.slowestBpm, field.fastestBpm);
            const auto shade = [&](Microseconds at) -> SDL_FColor {
                const float fraction = (at - section.start) / static_cast<float>(section.end - section.start);
                const auto channel = [fraction](Uint8 first, Uint8 last) {
                    return std::lerp(first / 255.0f, last / 255.0f, fraction);
                };
                return {channel(color.r, target.r), channel(color.g, target.g), channel(color.b, target.b), 1};
            };
            const auto before = shade(start), after = shade(end);
            const auto box = grid.bounds(x, top, nextX - x, thickness);
            if (box.w <= 0 || box.h <= 0) continue;
            const std::array<SDL_Vertex, 4> vertices{{
                {grid.point(box.x, box.y), before, {}}, {grid.point(box.x + box.w, box.y), after, {}},
                {grid.point(box.x + box.w, box.y + box.h), after, {}},
                {grid.point(box.x, box.y + box.h), before, {}},
            }};
            constexpr std::array indices{0, 1, 2, 0, 2, 3};
            SDL_RenderGeometry(renderer, nullptr, vertices.data(), static_cast<int>(vertices.size()),
                               indices.data(), static_cast<int>(indices.size()));
        }
        const float cursor = xAt(std::min(time, to));
        const float excerptStart = xAt(from);
        if (cursor > excerptStart)
            fill(renderer, excerptStart, top, cursor - excerptStart, thickness, {6, 19, 29, 75});
        const auto colored = grid.bounds(excerptStart, top, xAt(to) - excerptStart, thickness);
        for (std::size_t i = 1; i < field.timeline.size(); ++i) {
            const auto& previous = field.timeline[i - 1];
            const auto& section = field.timeline[i];
            if (section.start <= from) continue;
            if (section.start >= to) break;
            // A gradual tempo change can span multiple sections. Outline its two ends.
            if (previous.rampTo && section.rampTo) continue;
            const SDL_Rect rule{grid.column(xAt(section.start)) - 1, colored.y, 2, colored.h};
            SDL_Rect visible{};
            if (SDL_GetRectIntersection(&rule, &colored, &visible))
                fillPixels(renderer, grid, visible, {0, 0, 0, 255});
        }
        outline(renderer, left, top, span, thickness, {162, 193, 210, 110});
        verticalRule(renderer, cursor, top - 4, thickness + 8, {7, 19, 29, 255}, 6);
        verticalRule(renderer, cursor, top - 4, thickness + 8, ink, 2);

        if (const auto cue = stallCountdown(field.chart, time, to)) {
            const auto label = std::string(cue->resuming ? "Resuming in " : "Stall in ") + std::to_string(cue->beats);
            constexpr float size = 1.55f, boxHeight = 28;
            const auto* font = UiFont::forRenderer(renderer);
            const float w = (font ? font->measure(size, label, 100) : 0) + 26;
            const float x = std::clamp(cursor - w / 2, left, left + span - w);
            const float y = top - boxHeight - 9;
            fill(renderer, x, y, w, boxHeight, {10, 25, 43, 245});
            outline(renderer, x, y, w, boxHeight, stallBlue);
            centeredText(renderer, x + w / 2, y + 4, size, stallBlue, label);
        }
    }

    SDL_Renderer* renderer;
    const int timelinePad_;
    std::vector<std::unique_ptr<PlayTrack>> tracks_;
    std::unique_ptr<Video> video;
    std::shared_ptr<SDL_Texture> stillBackground;
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> videoTexture{nullptr, SDL_DestroyTexture};
    VideoFrame frame;
    int videoFrames{}, edges{};
    std::size_t nextDemo{};
    std::vector<AutoEdge> demo;
    Microseconds time{};
    FrameTiming frames;
    Video::Stats loggedVideo;
    const FailMode failMode_{FailMode::atEnd};
    bool refining_{};
    const bool autoplay_{};
    const int songOffsetMs_{};
    const Microseconds fullSongLength_{};
    std::optional<PracticeRange> practice_;
    std::optional<int> refinementSource;
    std::optional<Microseconds> lessonFrom_;
    std::optional<Microseconds> excerptListenUntil_;
    std::string replayLesson_;
    std::optional<ReplayEnd> replayEnd_;
    std::int64_t replayStartedMs_{};
    Uint64 replayClock_{};
    Microseconds replayStart_{};
    int replayOffset_{};
    bool replaySaved_{}, hasTicked_{};
};

struct CalibrationRun {
    explicit CalibrationRun(int volume) : audio(TapCalibration::beatPeriod, TapCalibration::totalBeats)
    {
        audio.setVolume(volume);
        audio.start();
    }

    void tap(Uint64 stamp, int lane, int source)
    {
        if (active && (!inputSource || *inputSource == source) && taps.tap(audio.position(stamp), lane)) {
            inputSource = source;
            lastLane = lane;
            lastTap = audio.position(stamp);
        }
    }

    Audio audio;
    TapCalibration taps;
    std::optional<int> inputSource;
    std::optional<OffsetEstimate> estimate;
    Microseconds time{-1'500'000};
    Microseconds lastTap{};
    int lastLane{-1};
    bool active{true};
    std::string status;
};

class App {
    struct DancerNameEditor {
        std::string draft;
        int key{};
        bool gridActive{}, shift{};
    };
    struct DancerPicker {
        DancerPickerPurpose purpose{};
        std::vector<std::string> choices;
        std::optional<DancerNameEditor> editor;
        std::string notice;
        int selected{};
    };

public:
    App(Options options, const Library& library, const fs::path& settings)
        : opt(std::move(options)), library(library), settings(settings), pads(settings / "pads.txt"),
          keyboard(settings / "keyboard.txt"),
          browser(library, loadBrowseSelection(settings)),
          offset(opt.offset), padScreen(opt.padTest)
    {
        const auto windowMode = opt.fullscreen ? SDL_WINDOW_FULLSCREEN : SDL_WINDOW_RESIZABLE;
        window.reset(SDL_CreateWindow(appName, 1152, 648, windowMode | SDL_WINDOW_HIGH_PIXEL_DENSITY));
        verify(window != nullptr, "Create window");
        renderer.reset(SDL_CreateRenderer(window.get(), nullptr));
        verify(renderer != nullptr, "Create renderer");
        if (const auto* base = SDL_GetBasePath()) {
            const auto icon = fromUtf8(base) / "ui" / "dancing-ninja-icon.png";
            try {
                const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> pixels(
                    decodeSpriteSheet(icon), SDL_DestroySurface);
#ifndef __APPLE__
                SDL_SetWindowIcon(window.get(), pixels.get());
#endif
                logo.reset(SDL_CreateTextureFromSurface(renderer.get(), pixels.get()));
                verify(logo != nullptr, "Create mascot texture");
                SDL_SetTextureScaleMode(logo.get(), SDL_SCALEMODE_LINEAR);
            } catch (const std::exception& error) {
                std::cerr << "App logo: " << error.what() << '\n';
            }
            try {
                const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> pixels(
                    decodeArtwork(fromUtf8(base) / "ui" / "dancing-ninja-logo.png", 1024), SDL_DestroySurface);
                verify(pixels != nullptr, "Decode splash logo");
                splashLogo.reset(SDL_CreateTextureFromSurface(renderer.get(), pixels.get()));
                verify(splashLogo != nullptr, "Create splash logo texture");
                SDL_SetTextureScaleMode(splashLogo.get(), SDL_SCALEMODE_LINEAR);
            } catch (const std::exception& error) {
                std::cerr << "Splash logo: " << error.what() << '\n';
            }
        }
        font.emplace(renderer.get());
        arrows.emplace(renderer.get(), settings / "arrow-packs");
        players.fill(dancerOptions(""));
        verify(SDL_SetRenderLogicalPresentation(renderer.get(), width, height,
                                                SDL_LOGICAL_PRESENTATION_LETTERBOX), "Set logical size");
        SDL_SetRenderDrawBlendMode(renderer.get(), SDL_BLENDMODE_BLEND);
        try {
            records.emplace(settings / "best-grades.sqlite3");
        } catch (const std::exception& error) {
            std::cerr << "Song records: " << error.what() << '\n';
        }
        // SDL applies an explicit SDL_RENDER_VSYNC setting during creation.
        // When it is disabled, the run loop paces frames using the host clock.
        if (!SDL_GetHint(SDL_HINT_RENDER_VSYNC)) SDL_SetRenderVSync(renderer.get(), 1);
        int swapInterval{};
        vsync = SDL_GetRenderVSync(renderer.get(), &swapInterval) && swapInterval != 0;
        std::ifstream videoSetting(settings / "motion-backgrounds");
        bool savedBackground{};
        if (videoSetting >> savedBackground) background = savedBackground;
        mode = opt.mode;
        failMode = opt.failMode;
        primaryPad = pads.connected(1) && !pads.connected(0) ? 1 : 0;
        menuPad = primaryPad;
        if (!opt.offsetSet) {
            std::ifstream input(settings / "audio-offset-ms");
            int saved{};
            if (input >> saved && saved >= -500 && saved <= 500) offset = saved;
        }
        std::cout << "runtime video_driver=" << SDL_GetCurrentVideoDriver()
                  << " renderer=" << SDL_GetRendererName(renderer.get()) << " vsync=" << vsync
                  << " audio_driver=" << SDL_GetCurrentAudioDriver() << " audio_offset_ms=" << offset
                  << " pads=" << pads.devices() << std::endl;
        snapBrowserWheels();
        if (opt.calibrateAudio) {
            if (!beginCalibration(false)) throw std::runtime_error(message);
        } else if (!opt.song.empty()) {
            screen = MenuScreen::browse;
            joined = mode == PlayMode::versus || mode == PlayMode::couples;
            for (int pad = 0; pad < 2; ++pad) {
                std::ifstream assigned(settings / ("pad-" + number(pad + 1) + "-profile"));
                std::string name;
                std::getline(assigned, name);
                if (pad == 0 && !opt.profile.empty()) name = opt.profile;
                if (validProfile(name) && namedDancer(name)) players[pad] = dancerOptions(name);
            }
            refreshBrowseFavorites();
            const auto candidate = std::ranges::find(library.songs, opt.song, &Song::title);
            if (candidate == library.songs.end()) throw std::runtime_error("Song title not found: " + opt.song);
            songIndex = static_cast<std::size_t>(candidate - library.songs.begin());
            selectDifficulty(joined ? 0 : primaryPad, opt.difficulty);
            if (mode == PlayMode::versus) selectDifficulty(1, opt.difficulty2);
            if (!start()) throw std::runtime_error(message);
        } else {
            songIndex = browser.selectedSong();
            matchChartsToPreferences();
        }
    }

    ~App() { saveReplay(running ? ReplayEnd::interrupted : ReplayEnd::quit); }

    int run()
    {
        while (running) {
            FrameWork work;
            const auto started = SDL_GetTicksNS();
            if (play && !results && !practiceFinished && !pauseMenuOpen()) play->audio.update(started);
            if (calibration && calibration->active) calibration->audio.update(started);
            const auto polling = SDL_GetTicksNS();
            work.audio = polling - started;
            SDL_Event event;
            while (running && SDL_PollEvent(&event)) handle(event);
            if (!running) break;
            const auto now = SDL_GetTicksNS();
            work.input = now - polling;
            updateMenuHolds(now);
            updateScreenTransition(now);
            updatePreview();
            if (calibration && calibration->active) updateCalibration(now);
            if (play && !results && !practiceFinished && !pauseMenuOpen()) {
                const auto playingNow = SDL_GetTicksNS();
                play->feedAutoplay(playingNow, offset);
                work.video = play->tick(playingNow, offset, background);
                if (play->ended()) {
                    closeDancerPickers();
                    if (play->practicing()) finishLap();
                    else finishSong();
                }
            }
            const auto drawing = SDL_GetTicksNS();
            menuFrame = drawing;
            if (!pauseMenuOpen()) arrows->animationClock(drawing);
            work.update = drawing - now - work.video;
            auto* r = renderer.get();
            if (screenTransition) drawScreenTransition(r);
            else drawScene(r);
            const auto presenting = SDL_GetTicksNS();
            work.draw = presenting - drawing;
            work.presentFailed = !SDL_RenderPresent(r);
            const auto presented = SDL_GetTicksNS();
            work.present = presented - presenting;
            if (results && opt.quitAfter) break;
            if (play && !results && !practiceFinished && !pauseMenuOpen()) play->framePresented(presented, work);
            const auto elapsed = SDL_GetTicksNS() - started;
            if (!vsync && elapsed < 16'666'667) SDL_DelayPrecise(16'666'667 - elapsed);
        }
        if (play && !results) play->reportFrames();
        return opt.quitAfter && !results ? 2 : 0;
    }

private:
    void drawScene(SDL_Renderer* r)
    {
        SDL_SetRenderDrawColor(r, 8, 17, 28, 255);
        SDL_RenderClear(r);
        if (calibration) drawCalibration(r);
        else if (controlMenu) drawControls(r);
        else if (padScreen) drawPads(r);
        else if (practicePicker) drawPracticePicker(r);
        else if (results && screen == MenuScreen::learning) drawLessonResults(r);
        else if (results) drawResults(r);
        else if (play) {
            const bool learning = screen == MenuScreen::learning;
            play->draw(background, *arrows, practiceFinished, learning ? &lesson(learningFocus) : nullptr);
            if (!learning) drawJoinPanels(r, play.get());
        } else if (screen == MenuScreen::splash) drawSplash(r);
        else if (screen == MenuScreen::home || screen == MenuScreen::settings) drawHome(r);
        else if (screen == MenuScreen::learning) drawLearning(r);
        else drawLibrary(r);
        if (lapMenuOpen()) drawPlayMenu(r, "Section complete", lapMenuLabels);
        else if (pauseMenuOpen()) drawPlayMenu(r, "Paused", pauseMenuLabels);
        if (quick) drawQuick(r);
        if (launchOptions) drawLaunchOptions(r);
        if (filterEditor) drawFilterEditor(r);
        if (songOffsetEditor) drawSongOffsetEditor(r);
        for (int pad = 0; pad < 2; ++pad)
            if (dancerPickers[pad]) drawDancerPicker(r, pad);
        if (columnUnlockPrompt) drawColumnUnlockPrompt(r);
    }

    bool launchingPlayback() const
    {
        return screenTransition && screenTransition->launch;
    }

    // Capture the outgoing screen before changing state. Playback launches wait until it is covered.
    void beginScreenTransition(Uint64 duration = menuTransitionTime, bool celebrateCombo = false,
                               std::function<void()> launch = {})
    {
        if (screenTransition) return;
        directionHolds = {};
        startStarted = {};
        selectStarted = {};
        suppressHeldPadDirections();
        for (std::size_t key = 0; key < keys.size(); ++key)
            if (keys[key]) menuKeyPresses[key] = true;
        keys.fill(false);
        songPreview.silence();

        auto& transition = screenTransition.emplace();
        transition.duration = duration;
        transition.celebrateCombo = celebrateCombo;
        transition.launch = std::move(launch);
        if (pauseMenuOpen() || lapMenuOpen()) playMenuFocus.snap(playMenuChoice);
        auto* r = renderer.get();
        SDL_FRect presentation{};
        SDL_GetRenderLogicalPresentationRect(r, &presentation);
        const int frameWidth = static_cast<int>(presentation.w), frameHeight = static_cast<int>(presentation.h);
        if (frameWidth > 0 && frameHeight > 0)
            transition.frame.reset(SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET,
                                                     frameWidth, frameHeight));
        if (transition.frame && SDL_SetRenderTarget(r, transition.frame.get())) {
            SDL_SetTextureBlendMode(transition.frame.get(), SDL_BLENDMODE_NONE);
            SDL_SetRenderLogicalPresentation(r, width, height, SDL_LOGICAL_PRESENTATION_LETTERBOX);
            menuFrame = SDL_GetTicksNS();
            drawScene(r);
            verify(SDL_SetRenderTarget(r, nullptr), "Restore window after screen transition");
        } else {
            transition.frame.reset();
        }
    }

    void launchAfterZoom(std::function<void()> launch)
    {
        beginScreenTransition(songTransitionTime, false, std::move(launch));
    }

    void launchSong(bool refinement = false)
    {
        launchAfterZoom([this, refinement] {
            if (!start(refinement)) confirmed.fill(false);
        });
    }

    void drawPerfectCombo(SDL_Renderer* r, Uint64 elapsed)
    {
        const float arrival = std::min(1.0f, elapsed / 150'000'000.0f);
        const float ease = 1 - (1 - arrival) * (1 - arrival);
        const float opacity = std::min(1.0f, (perfectComboTime - elapsed) / 150'000'000.0f);
        const float span = std::lerp(0.84f, 1.0f, ease) * (play->count() == 1 ? 560.0f : 460.0f);
        const float size = std::lerp(4.1f, 4.8f, ease);
        constexpr float y = height / 2.0f, bandHeight = 96;
        auto gold = selection;
        gold.a = static_cast<Uint8>(255 * opacity);
        for (int player = 0; player < play->count(); ++player) {
            if (!play->track(player).perfectCombo) continue;
            const float center = play->fieldCenter(player);
            const float left = center - span / 2, top = y - bandHeight / 2;
            fill(r, left, top, span, bandHeight, {13, 24, 32, static_cast<Uint8>(239 * opacity)});
            horizontalRule(r, left, top, span, gold, 2);
            horizontalRule(r, left, top + bandHeight - 1, span, gold, 2);
            centeredText(r, center + 2, y + 4, size, {112, 60, 15, gold.a}, perfectComboLabel, 20, span - 28, true);
            centeredText(r, center, y, size, gold, perfectComboLabel, 20, span - 28, true);
        }
    }

    void drawScreenTransition(SDL_Renderer* r)
    {
        auto& transition = *screenTransition;
        if (!transition.began) transition.began = menuFrame;
        const auto elapsed = menuFrame - *transition.began;
        const auto celebration = transition.celebrationTime();
        if (elapsed < celebration) {
            if (transition.frame) SDL_RenderTexture(r, transition.frame.get(), nullptr, nullptr);
            else drawScene(r);
            drawPerfectCombo(r, elapsed);
            return;
        }
        const float progress = static_cast<float>(std::min(elapsed - celebration, transition.duration)) / transition.duration;
        const float cover = transition.launch ? 1.0f : transition.frame ? .72f : 0.0f;
        if (cover < 1.0f && progress >= cover) {
            drawScene(r);
            const float fade = (1.0f - progress) / (1.0f - cover);
            fill(r, 0, 0, width, height, {8, 17, 28, static_cast<Uint8>(255 * fade * fade)});
            return;
        }
        const float zoom = progress / cover;
        if (transition.frame) {
            SDL_SetRenderDrawColor(r, 8, 17, 28, 255);
            SDL_RenderClear(r);
            const float extra = 1.7f * zoom * zoom * zoom;
            const SDL_FRect zoomed{-width * extra / 2, -height * extra / 2, width * (1 + extra), height * (1 + extra)};
            SDL_RenderTexture(r, transition.frame.get(), nullptr, &zoomed);
        } else {
            drawScene(r);
        }
        const float fade = std::clamp((zoom - .42f) / .58f, 0.0f, 1.0f);
        fill(r, 0, 0, width, height, {8, 17, 28, static_cast<Uint8>(255 * fade * fade)});
    }

    void updateScreenTransition(Uint64 now)
    {
        if (!screenTransition || !screenTransition->began
            || now - *screenTransition->began < screenTransition->duration + screenTransition->celebrationTime()) return;
        auto launch = std::move(screenTransition->launch);
        screenTransition.reset();
        if (launch) launch();
    }

    void cue(MenuCue sound) { menuAudio.play(sound, opt.volume); }

    void moveSelection(MenuSpring& position, double target, Uint64 now = SDL_GetTicksNS())
    {
        if (position.target() == target) return;
        position.move(target, now);
        cue(MenuCue::move);
    }

    PlayerOptions& currentPlayer() { return players[menuPad]; }
    const Song& currentSong() const { return library.songs[songIndex]; }
    bool participating(int pad) const { return screen != MenuScreen::splash && (joined || pad == primaryPad); }
    int arrowSpeedRow(int pad) const { return joined ? pad : 0; }
    int songTempoRow() const { return joined ? 2 : 1; }

    std::optional<std::uint64_t> favoriteRecording(const Song& song)
    {
        auto [entry, inserted] = favoriteRecordings.try_emplace(&song);
        if (inserted) entry->second = recordingFingerprint(song.music);
        return entry->second;
    }

    const FavoriteRecordings& favoritesFor(const PlayerOptions& player)
    {
        static const FavoriteRecordings empty;
        if (!records || !player.hasNamedProfile()) return empty;
        auto [entry, inserted] = profileFavorites.try_emplace(profileKey(player.name));
        if (inserted) {
            try {
                entry->second = records->favorites(entry->first);
            } catch (const std::exception& error) {
                std::cerr << "Read favorites: " << error.what() << '\n';
            }
        }
        return entry->second;
    }

    bool isFavorite(const Song& song, const FavoriteRecordings& favorites)
    {
        if (favorites.empty()) return false;
        const auto recording = favoriteRecording(song);
        return recording && favorites.contains(*recording);
    }

    bool setBrowserFilters(SongFilters filters)
    {
        std::vector<bool> matches;
        if (filters.favoritesOnly && !browseFavorites.empty()) {
            matches.reserve(library.songs.size());
            for (const auto& song : library.songs) matches.push_back(isFavorite(song, browseFavorites));
        }
        return browser.setFilters(filters, std::move(matches));
    }

    void refreshBrowseFavorites()
    {
        FavoriteRecordings next;
        for (int pad = 0; pad < 2; ++pad) {
            if (!participating(pad)) continue;
            const auto& favorites = favoritesFor(players[pad]);
            next.insert(favorites.begin(), favorites.end());
        }
        if (browseFavorites == next) return;
        browseFavorites = std::move(next);
        if (browser.filters().favoritesOnly && setBrowserFilters(browser.filters())) {
            browserFocus.snap(browser.depth());
            snapBrowserWheels(1);
            syncBrowser();
        }
    }

    int loadSongOffset(const Song& song, int fallback = 0)
    {
        if (records) {
            try {
                if (const auto recording = recordingFingerprint(song.music)) return records->songOffset(*recording);
            } catch (const std::exception& error) {
                std::cerr << "Load song offset: " << error.what() << '\n';
            }
        }
        return fallback;
    }

    void saveReplay(ReplayEnd end) noexcept
    {
        if (!play) return;
        try {
            if (!replays) replays.emplace(settings / "replays.sqlite3");
            play->saveReplay(*replays, end);
        } catch (const std::exception& error) {
            std::cerr << "Save replay: " << error.what() << '\n';
        }
    }

    void savePlayGrades()
    {
        if (!records || play->audio.rate() != normalTempo) return;
        try {
            std::optional<std::uint64_t> recording;
            for (int player = 0; player < play->count(); ++player) {
                const auto& track = play->track(player);
                if (!track.recordsGrade || !track.options.hasNamedProfile()) continue;
                if (!recording) recording = recordingFingerprint(play->song.music);
                if (!recording) break;
                records->record(profileKey(track.options.name),
                                chartFingerprint(*recording, *track.sourceChart), track.judge.result());
            }
        } catch (const std::exception& error) {
            std::cerr << "Save best grades: " << error.what() << '\n';
        }
        gradeSong = nullptr;
    }

    void loadChartGrades()
    {
        const auto& song = currentSong();
        if (gradeSong == &song && gradeProfiles[0] == players[0].name && gradeProfiles[1] == players[1].name) return;
        gradeSong = &song;
        gradeProfiles = {players[0].name, players[1].name};
        chartGrades.assign(song.charts.size(), {});
        if (!records || (gradeProfiles[0].empty() && gradeProfiles[1].empty())) return;
        try {
            if (const auto recording = recordingFingerprint(song.music)) {
                const std::array keys{profileKey(gradeProfiles[0]), profileKey(gradeProfiles[1])};
                for (std::size_t i = 0; i < song.charts.size(); ++i) {
                    const auto chart = chartFingerprint(*recording, song.charts[i]);
                    for (int pad = 0; pad < 2; ++pad)
                        if (!gradeProfiles[pad].empty()) chartGrades[i][pad] = records->find(keys[pad], chart);
                }
            }
        } catch (const std::exception& error) {
            std::cerr << "Read best grades: " << error.what() << '\n';
        }
    }

    void updatePreview()
    {
        const bool browsing = screen == MenuScreen::browse && browser.depth() > 0 && !play && !calibration
            && !padScreen && !library.songs.empty();
        std::array<const Song*, 3> songs{};
        if (browsing) {
            const auto& group = browser.groups()[browser.groupIndex()].songs;
            const auto selected = static_cast<int>(browser.songPosition());
            const auto count = static_cast<int>(group.size());
            songs = {&currentSong(), &library.songs[group[wrappedOption(selected - 1, count)]],
                     &library.songs[group[wrappedOption(selected + 1, count)]]};
        }
        const bool audible = browsing && !quick && !launchOptions && !screenTransition && windowFocused && browser.depth() == 2;
        songPreview.update(renderer.get(), songs, audible, opt.volume);
    }

    std::array<PlayMode, 2> songStyles() const
    {
        return joined ? std::array{PlayMode::versus, PlayMode::couples}
                      : std::array{PlayMode::solo, PlayMode::doubles};
    }

    std::vector<const Chart*> chartsFor(const Song& song, ChartStyle style) const
    {
        std::vector<const Chart*> charts;
        for (const auto& chart : song.charts) {
            if (chart.style == style && browser.filters().matches(chart)) charts.push_back(&chart);
        }
        return charts;
    }

    bool hasStyle(PlayMode style) const
    {
        return !library.songs.empty() && std::ranges::any_of(currentSong().charts, [&](const Chart& chart) {
            return chart.style == modeStyle(style) && browser.filters().matches(chart);
        });
    }

    const char* unavailableChartMessage() const
    {
        const auto type = browser.filters().type;
        if (type == SongChartFilter::couples && !joined) return "Press Start on the other pad to play Couples.";
        if (type == SongChartFilter::doubles && joined) return "Switch to one player to play Double.";
        return "No chart for the active pads.";
    }

    void matchChartsToPreferences()
    {
        if (library.songs.empty()) return;
        const auto [singles, other] = songStyles();
        mode = singles;
        if (!beforeSongSync) {
            if (preferredStyle == modeStyle(other)) mode = other;
            const auto alternative = mode == singles ? other : singles;
            if (!hasStyle(mode) && hasStyle(alternative)) mode = alternative;
        }
        const auto& song = currentSong();
        const auto singlesCharts = chartsFor(song, ChartStyle::single);
        for (int pad = 0; pad < 2; ++pad)
            chartChoice(ChartStyle::single, pad) = nearestChartIndex(singlesCharts, preferredMeters[pad]);
        chartChoice(ChartStyle::doubles, primaryPad) =
            nearestChartIndex(chartsFor(song, ChartStyle::doubles), preferredMeters[primaryPad]);
        const auto shared = preferredCouplesMeter ? preferredCouplesMeter : preferredMeters[primaryPad];
        chartChoice(ChartStyle::couples, primaryPad) = nearestChartIndex(chartsFor(song, ChartStyle::couples), shared);
    }

    void changeStyle()
    {
        const auto [singles, other] = songStyles();
        const auto next = mode == singles ? other : singles;
        if (hasStyle(next)) {
            preferredStyle = modeStyle(next);
            matchChartsToPreferences();
        }
    }

    std::size_t& chartChoice(ChartStyle style, int pad)
    {
        return levels[static_cast<int>(style)][style == ChartStyle::single ? pad : 0];
    }

    std::size_t chartChoice(ChartStyle style, int pad) const
    {
        return levels[static_cast<int>(style)][style == ChartStyle::single ? pad : 0];
    }

    void selectDifficulty(int player, const std::string& name)
    {
        if (name.empty()) return;
        const auto charts = chartsFor(currentSong(), modeStyle(mode));
        const auto found = std::ranges::find_if(charts, [&](const Chart* chart) { return chart->difficulty == name; });
        if (found == charts.end()) throw std::runtime_error("Difficulty not found: " + name);
        chartChoice(modeStyle(mode), player) = static_cast<std::size_t>(found - charts.begin());
    }

    bool start(bool refinement = false)
    {
        if (library.songs.empty()) return false;
        try {
            const auto& song = currentSong();
            if (refinement && opt.volume == 0) throw std::runtime_error("Set a nonzero volume before calibrating.");
            const auto style = refinement ? ChartStyle::single : modeStyle(mode);
            const auto charts = chartsFor(song, style);
            if (charts.empty()) throw std::runtime_error(refinement ? "This song has no Single chart for calibration."
                                                                   : "No playable chart for the selected style.");
            playbackMode = refinement ? PlayMode::solo : mode;
            activePad = refinement ? menuPad : primaryPad;
            const int firstPad = playbackMode == PlayMode::versus ? 0 : activePad;
            const auto* first = charts[chartChoice(style, firstPad)];
            const auto* second = playbackMode == PlayMode::versus ? charts[chartChoice(style, 1)] : nullptr;
            auto appearance = players;
            if (!refinement)
                for (int pad = 0; pad < 2; ++pad)
                    appearance[pad].speed = songSpeed(pad);
            if (playbackMode == PlayMode::solo || playbackMode == PlayMode::doubles)
                appearance[0] = appearance[activePad];
            const int tempo = !refinement && failMode == FailMode::atEnd && launchOptions ? launchOptions->tempo : normalTempo;
            songPreview.silence();
            play = std::make_unique<Play>(renderer.get(), song, *first, second, std::move(appearance),
                                          activePad, opt.autoplay && !refinement, opt.volume, failMode, refinement, offset,
                                          loadSongOffset(song), tempo);
            for (int pad = 0; pad < 2; ++pad)
                if (dancerPickers[pad] && !play->canJoin(pad)) closeDancerPicker(pad);
            play->beginReplay(offset);
            refinementEstimate.reset();
            savedSongOffset.reset();
            results = false;
            confirmed.fill(false);
            launchOptions.reset();
            practicePicker = false;
            screen = MenuScreen::browse;
            message.clear();
            keys.fill(false);
            return true;
        } catch (const std::exception& failure) {
            message = failure.what();
            std::cerr << message << '\n';
            return false;
        }
    }

    void join(int pad)
    {
        joined = true;
        menuPad = pad;
        refreshBrowseFavorites();
        matchChartsToPreferences();
        confirmed.fill(false);
        songSpeedOverride[pad].reset();
        syncChartFocus(true);
        message.clear();
        std::cout << "player_joined pad=" << pad + 1 << std::endl;
    }

    bool joinDuringPlay(int pad, const PlayerOptions& dancer)
    {
        if (!play->join(pad, dancer, offset)) return false;
        joined = true;
        mode = playbackMode = PlayMode::versus;
        chartChoice(ChartStyle::single, pad) = chartChoice(ChartStyle::single, activePad);
        std::cout << "player_joined_during_play pad=" << pad + 1 << std::endl;
        return true;
    }

    bool leaveSecondPad(int pad)
    {
        if (!joined || pad == primaryPad) return false;
        closeDancerPicker(pad);
        players[pad] = dancerOptions("");
        joined = false;
        menuPad = primaryPad;
        refreshBrowseFavorites();
        matchChartsToPreferences();
        confirmed.fill(false);
        songSpeedOverride[pad].reset();
        syncChartFocus(true);
        message.clear();
        std::cout << "player_left pad=" << pad + 1 << std::endl;
        return true;
    }

    void stop(Uint64 duration = menuTransitionTime)
    {
        beginScreenTransition(duration);
        closeDancerPickers();
        if (play && !results) play->reportFrames();
        saveReplay(ReplayEnd::stopped);
        play.reset();
        review.reset();
        practicePcm.reset();
        practiceFinished = false;
        practicePicker = false;
        results = false;
        songOffsetEditor.reset();
        savedSongOffset.reset();
        confirmed.fill(false);
        keys.fill(false);
        refreshBrowseFavorites();
    }

    void finishSong()
    {
        if (play->refining()) finishRefinement();
        play->complete();
        const bool learning = screen == MenuScreen::learning;
        if (!opt.quitAfter) beginScreenTransition(songTransitionTime, !learning && play->hasPerfectCombo());
        play->releasePlayback();
        saveReplay(ReplayEnd::complete);
        if (learning) {
            finishLesson();
        } else {
            savePlayGrades();
            reviewAction = 0;
            reviewFocus.snap(0);
            results = true;
        }
    }

    struct ChartChoice {
        PlayMode mode{};
        std::size_t index{};
        const Chart* chart{};
    };

    std::vector<ChartChoice> chartChoices() const
    {
        std::vector<ChartChoice> choices;
        if (library.songs.empty()) return choices;
        for (const auto style : songStyles()) {
            if (beforeSongSync && style != PlayMode::solo) continue;
            const auto charts = chartsFor(currentSong(), modeStyle(style));
            for (std::size_t i = 0; i < charts.size(); ++i) choices.push_back({style, i, charts[i]});
        }
        return choices;
    }

    int selectedChart(const std::vector<ChartChoice>& choices, int pad) const
    {
        const auto choice = chartChoice(modeStyle(mode), pad);
        const auto at = std::ranges::find_if(choices, [&](const auto& value) {
            return value.mode == mode && value.index == choice;
        });
        return at == choices.end() ? 0 : static_cast<int>(at - choices.begin());
    }

    void syncChartFocus(bool snap)
    {
        const auto choices = chartChoices();
        const auto now = SDL_GetTicksNS();
        for (int pad = 0; pad < 2; ++pad) {
            const int index = selectedChart(choices, pad);
            if (snap) chartFocus[pad].snap(index);
            else chartFocus[pad].move(index, now);
        }
    }

    ScrollSpeed songSpeed(int pad) const
    {
        return launchOptions ? launchOptions->speed[pad] : songSpeedOverride[pad].value_or(players[pad].speed);
    }

    void adjustLaunchSpeed(int pad, int direction)
    {
        const auto speed = songSpeed(pad);
        const auto next = speed.stepped(direction);
        if (next == speed) return;
        if (launchOptions) {
            if (confirmed[pad]) return;
            launchOptions->speed[pad] = next;
            moveSelection(launchOptions->speedFocus[pad], next.slot());
        } else {
            songSpeedOverride[pad] = next;
            confirmed[pad] = false;
        }
    }

    void changeChart(int direction, int pad)
    {
        const auto choices = chartChoices();
        if (choices.empty()) return;
        const int next = selectedChart(choices, pad) + direction;
        if (next < 0 || next >= static_cast<int>(choices.size())) return;
        const auto& choice = choices[next];
        if (mode != choice.mode || choice.mode == PlayMode::couples) confirmed.fill(false);
        else confirmed[pad] = false;
        mode = choice.mode;
        const auto style = modeStyle(mode);
        if (!beforeSongSync) {
            preferredStyle = style;
            preferredMeters[pad] = choice.chart->meter;
            if (mode == PlayMode::couples) preferredCouplesMeter = choice.chart->meter;
        }
        chartChoice(style, pad) = choice.index;
        syncChartFocus(false);
        message.clear();
        cue(MenuCue::move);
    }

    std::span<const ReviewAction> reviewActions() const
    {
        static constexpr std::array arcade{ReviewAction::nextSong, ReviewAction::songOffset, ReviewAction::favorite};
        static constexpr std::array practice{ReviewAction::nextSong, ReviewAction::practice, ReviewAction::songOffset,
                                             ReviewAction::favorite};
        const std::span<const ReviewAction> actions = play->allowsPractice() || play->hasStepAdvice()
            ? std::span<const ReviewAction>(practice) : std::span<const ReviewAction>(arcade);
        for (int player = 0; player < play->count(); ++player)
            if (play->track(player).options.hasNamedProfile()) return actions;
        return actions.first(actions.size() - 1);
    }

    void toggleReviewFavorite(int pad)
    {
        const auto* player = play->optionsOnPad(pad);
        if (!player) return;
        if (!player->hasNamedProfile()) {
            message = "Choose a saved dancer to save favorites.";
            return;
        }
        try {
            if (!records) throw std::runtime_error("Song records database is unavailable.");
            const auto recording = favoriteRecording(play->song);
            if (!recording) throw std::runtime_error("Could not identify this song's recording.");
            const auto key = profileKey(player->name);
            records->toggleFavorite(key, *recording);
            profileFavorites.erase(key);
            message.clear();
            cue(MenuCue::forward);
        } catch (const std::exception& error) {
            message = "Could not save favorite. " + std::string(error.what());
        }
    }

    void openSongOffsetEditor()
    {
        try {
            if (!records) throw std::runtime_error("Song records database is unavailable.");
            const auto recording = recordingFingerprint(play->song.music);
            if (!recording) throw std::runtime_error("Could not identify this song's recording.");
            const int current = records->songOffset(*recording);
            auto& editor = songOffsetEditor.emplace();
            editor.recording = *recording;
            editor.saved = editor.draft = current;
            if (!opt.autoplay) {
                std::array<std::span<const JudgedTap>, 2> hits{};
                for (int player = 0; player < play->count(); ++player) hits[player] = play->track(player).judge.taps();
                if (const auto correction = songTimingCorrection(hits)) {
                    // Residuals are relative to the offset actually in use on this attempt.
                    editor.suggestion = std::clamp(play->songOffsetMs() + *correction, -songOffsetLimit, songOffsetLimit);
                    editor.row = offsetMedianRow;
                }
            }
            editor.focus.snap(editor.row);
            message.clear();
        } catch (const std::exception& error) {
            songOffsetEditor.reset();
            message = error.what();
        }
    }

    void changeSongOffset(int delta)
    {
        auto& editor = *songOffsetEditor;
        const int next = std::clamp(editor.draft + delta, -songOffsetLimit, songOffsetLimit);
        if (next != editor.draft) cue(MenuCue::move);
        editor.draft = next;
    }

    void activateSongOffsetRow()
    {
        auto& editor = *songOffsetEditor;
        switch (editor.row) {
        case offsetMedianRow:
            if (!editor.suggestion) return;
            editor.draft = *editor.suggestion;
            editor.row = offsetSaveRow;
            moveSelection(editor.focus, editor.row);
            break;
        case offsetResetRow:
            editor.draft = 0;
            editor.row = offsetSaveRow;
            moveSelection(editor.focus, editor.row);
            break;
        case offsetSaveRow:
            try {
                records->saveSongOffset(editor.recording, editor.draft);
                savedSongOffset = editor.draft;
                songOffsetEditor.reset();
                message.clear();
                cue(MenuCue::forward);
            } catch (const std::exception& error) {
                message = "Could not save song offset.";
                std::cerr << message << ' ' << error.what() << '\n';
            }
            break;
        case offsetCancelRow:
            songOffsetEditor.reset();
            message.clear();
            cue(MenuCue::back);
            break;
        }
    }

    void openPracticePicker(int pad)
    {
        beginScreenTransition();
        practiceMisses.clear();
        const StepAdvice* advice = nullptr;
        for (auto& misses : practiceMissesByPlayer) misses.clear();
        for (int player = 0; player < play->count(); ++player) {
            const auto& track = play->track(player);
            if (track.advice && (!advice || track.pad == pad)) advice = &*track.advice;
            for (std::size_t i = 0; i < track.chart.notes.size(); ++i) {
                const auto state = track.judge.state(i);
                if (state == NoteState::miss || state == NoteState::dropped) {
                    practiceMisses.push_back(track.chart.notes[i].at);
                    practiceMissesByPlayer[player].push_back(track.chart.notes[i].at);
                }
            }
            for (std::size_t i = 0; i < track.chart.mines.size(); ++i) {
                if (!track.judge.mineHit(i)) continue;
                practiceMisses.push_back(track.chart.mines[i].at);
                practiceMissesByPlayer[player].push_back(track.chart.mines[i].at);
            }
        }
        std::ranges::sort(practiceMisses);
        practiceMisses.erase(std::unique(practiceMisses.begin(), practiceMisses.end()), practiceMisses.end());
        practicePoint = practiceMisses.empty() ? 0 : practiceMisses.front();
        if (advice) updatePracticePoint(advice->setup);
        if (play->audio.rate() != normalTempo) practiceSpeed = play->audio.rate();
        practicePicker = true;
        message.clear();
    }

    Microseconds practiceStart() const
    {
        return practiceMisses.empty() ? 0 : std::min<Microseconds>(0, practiceMisses.front());
    }

    void updatePracticePoint(Microseconds at, bool seek = false)
    {
        const auto& source = review ? *review : *play;
        practicePoint = std::clamp(at, seek ? 0 : practiceStart(), std::max<Microseconds>(0, source.length() - 100'000));
    }

    void startPractice(bool seek = false, ReplayEnd previousEnd = ReplayEnd::seeked)
    {
        try {
            const auto& source = review ? *review : *play;
            if (!practicePcm) practicePcm = Audio::decode(source.song.music);
        } catch (const std::exception& failure) {
            message = failure.what();
            std::cerr << message << '\n';
            return;
        }
        updatePracticePoint(practicePoint, seek);
        if (play) play->reportFrames();
        saveReplay(previousEnd);
        if (review) play.reset();
        else {
            if (seek) play->releasePlayback();
            review = std::move(play);
        }
        try {
            const auto end = seek ? review->length() : practiceEnd(practicePoint, review->length());
            play = std::make_unique<Play>(renderer.get(), *review, *practicePcm,
                                          PracticeRange{practicePoint, end, seek ? review->audio.rate() : practiceSpeed, seek},
                                          opt.volume,
                                          loadSongOffset(review->song, review->songOffsetMs()));
            play->beginReplay(offset);
            practicePicker = practiceFinished = results = false;
            keys.fill(false);
            message.clear();
        } catch (const std::exception& failure) {
            if (seek) stop();
            else finishPractice(true);
            message = failure.what();
        }
    }

    void finishPractice(bool picker)
    {
        if (play && play->testing()) {
            stop(songTransitionTime);
            return;
        }
        if (play && !picker) beginScreenTransition(songTransitionTime);
        if (play) play->reportFrames();
        saveReplay(ReplayEnd::stopped);
        play = std::move(review);
        results = true;
        practicePicker = picker;
        practiceFinished = false;
        keys.fill(false);
    }

    void finishLap()
    {
        play->reportFrames();
        play->audio.stop();
        saveReplay(ReplayEnd::complete);
        practiceFinished = true;
        openPlayMenu();
        keys.fill(false);
    }

    void openPlayMenu()
    {
        playMenuChoice = 0;
        playMenuFocus.snap(0);
        suppressHeldPadDirections();
    }

    void suppressHeldPadDirections()
    {
        for (int pad = 0; pad < 2; ++pad)
            padChord[pad] = std::ranges::any_of(padDown[pad], [](bool down) { return down; });
    }

    bool lapMenuOpen() const { return play && practiceFinished && !play->testing(); }
    bool pauseMenuOpen() const { return play && play->audio.paused(); }

    void setPaused(bool paused)
    {
        try {
            if (paused) {
                play->pause(offset);
                openPlayMenu();
            } else {
                const auto now = SDL_GetTicksNS();
                for (int pad = 0; pad < 2; ++pad) {
                    if (!play->optionsOnPad(pad)) continue;
                    const auto& track = play->track(play->count() == 2 ? pad : 0);
                    for (int lane = 0; lane < 4; ++lane) {
                        const int panel = playbackMode == PlayMode::doubles ? lane + pad * 4 : lane;
                        if (track.held[panel] && !padDown[pad][lane] && !keyboardHeld(lane, pad))
                            sendStep(now, pad, lane, false, -1, {}, ReplaySource::system);
                    }
                }
                play->resume(now);
            }
            message.clear();
        } catch (const std::exception& error) {
            message = error.what();
            std::cerr << message << '\n';
        }
    }

    void restartPausedSong()
    {
        if (screen == MenuScreen::learning) {
            startLesson(play->audio.rate());
            return;
        }
        if (play->practicing()) {
            startPractice(play->testing(), ReplayEnd::restarted);
            if (message.empty()) cue(MenuCue::forward);
            return;
        }
        try {
            auto restarted = play->restart(opt.volume);
            restarted->beginReplay(offset);
            play->reportFrames();
            saveReplay(ReplayEnd::restarted);
            play = std::move(restarted);
            keys.fill(false);
            message.clear();
            cue(MenuCue::forward);
        } catch (const std::exception& error) {
            message = error.what();
            std::cerr << message << '\n';
        }
    }

    bool applyOffset(int value)
    {
        offset = std::clamp(value, -500, 500);
        const bool saved = saveSetting(settings / "audio-offset-ms", number(offset));
        if (!saved) std::cerr << "Could not save audio offset to " << toUtf8(settings) << '\n';
        std::cout << "audio_offset_ms=" << offset << " saved=" << saved << std::endl;
        return saved;
    }

    void finishRefinement()
    {
        refinementEstimate = play->refinement.estimate();
        if (!refinementEstimate) {
            message = play->refinement.count() < SongCalibration::minimumTaps
                ? "Too few timed steps. Try a more active chart."
                : "Steps were uneven. Try the excerpt again.";
            return;
        }
        const int previous = offset;
        const bool saved = applyOffset(refinementEstimate->milliseconds);
        message = "Adjusted " + signedMs(offset - previous) + (saved ? " and saved" : " for this session");
    }

    void cycleSkin()
    {
        auto& player = currentPlayer();
        auto& skin = player.palette;
        switch (skin) {
        case Noteskin::rhythm: skin = Noteskin::extended; break;
        case Noteskin::extended: skin = Noteskin::direction; break;
        case Noteskin::direction: skin = Noteskin::highContrast; break;
        case Noteskin::highContrast: skin = Noteskin::rhythm; break;
        }
        if (player.hasNamedProfile() && !saveSetting(profileFile(settings, player.name, "noteskin"), skinName(skin)))
            message = "Noteskin applied for this session. Could not save the setting.";
    }

    PlayerOptions dancerOptions(const std::string& name) const
    {
        PlayerOptions player;
        player.style = arrows->defaultStyle();
        if (name.empty()) return player;
        player.name = name;
        player.palette = loadNoteskin(profileFile(settings, name, "noteskin"));
        player.style = arrows->loadStyle(profileFile(settings, name, "arrow-style"));
        std::ifstream value(profileFile(settings, name, "speed"));
        std::string speed;
        if (value >> speed) player.speed = ScrollSpeed::fromSetting(speed);
        std::ifstream learning(profileFile(settings, name, "learning"));
        learning >> player.learning;
        return player;
    }

    void cycleArrowStyle(int direction = 1)
    {
        auto& player = currentPlayer();
        player.style = arrows->nextStyle(player.style, direction);
        if (player.hasNamedProfile() && !saveSetting(profileFile(settings, player.name, "arrow-style"), arrows->styleName(player.style)))
            message = "Arrow style applied for this session. Could not save the setting.";
    }

    void changeSpeed(int direction)
    {
        auto& player = currentPlayer();
        const auto next = player.speed.stepped(direction);
        if (next == player.speed) return;
        player.speed = next;
        confirmed[menuPad] = false;
        if (player.hasNamedProfile() && !saveSetting(profileFile(settings, player.name, "speed"), player.speed.setting()))
            message = "Could not save scroll speed.";
    }

    void toggleLearning()
    {
        auto& player = currentPlayer();
        player.learning = !player.learning;
        if (player.hasNamedProfile() && !saveSetting(profileFile(settings, player.name, "learning"), player.learning ? "1" : "0"))
            message = "Could not save the foot guide setting.";
    }

    void toggleBackground()
    {
        background = !background;
        if (!saveSetting(settings / "motion-backgrounds", background ? "1" : "0"))
            message = "Could not save the background setting.";
    }

    std::vector<std::string> savedDancers() const
    {
        std::vector<std::string> names;
        std::error_code error;
        for (fs::directory_iterator it(settings / "profiles", error), end; !error && it != end; it.increment(error)) {
            std::error_code entryError;
            if (!it->is_directory(entryError)) continue;
            auto name = profileName(toUtf8(it->path().filename()));
            if (namedDancer(name)) names.push_back(std::move(name));
        }
        std::ranges::sort(names);
        return names;
    }

    bool learningDancerAllowed(std::string_view name, int pad) const
    {
        return namedDancer(name) && (!participating(1 - pad) || name != players[1 - pad].name);
    }

    void updateDancerChoices(int pad, const std::vector<std::string>& saved, const std::string* preferred = nullptr)
    {
        auto& picker = *dancerPickers[pad];
        const bool creating = !preferred && picker.selected == static_cast<int>(picker.choices.size());
        const std::string selected = preferred ? *preferred : creating ? "" : picker.choices[picker.selected];
        picker.choices.clear();
        if (picker.purpose != DancerPickerPurpose::learning) picker.choices.emplace_back();
        for (const auto& name : saved)
            if (picker.purpose != DancerPickerPurpose::learning || learningDancerAllowed(name, pad))
                picker.choices.push_back(name);
        const auto found = std::ranges::find(picker.choices, selected);
        picker.selected = creating ? static_cast<int>(picker.choices.size())
            : found == picker.choices.end() ? 0 : static_cast<int>(found - picker.choices.begin());
    }

    void refreshDancerChoices()
    {
        const auto saved = savedDancers();
        for (int pad = 0; pad < 2; ++pad)
            if (dancerPickers[pad]) updateDancerChoices(pad, saved);
    }

    void openDancerPicker(int pad, DancerPickerPurpose purpose)
    {
        clearDirectionHold(pad);
        startStarted[pad].reset();
        selectStarted[pad].reset();
        if (purpose == DancerPickerPurpose::learning) confirmed.fill(false);
        auto& picker = dancerPickers[pad].emplace();
        picker.purpose = purpose;
        const std::string preferred = purpose == DancerPickerPurpose::join
            ? (screen == MenuScreen::splash && pad == 0 ? opt.profile : "") : players[pad].name;
        updateDancerChoices(pad, savedDancers(), &preferred);
        cue(MenuCue::forward);
    }

    bool canOpenJoinPicker(int pad) const
    {
        if (beforeSongSync || calibration || padScreen || controlMenu) return false;
        if (play) return !results && !practiceFinished && play->canJoin(pad);
        return !participating(pad) && (screen == MenuScreen::splash || screen == MenuScreen::home
                                      || screen == MenuScreen::browse);
    }

    bool acceptDancer(int pad, const std::string& name)
    {
        auto& picker = *dancerPickers[pad];
        const auto purpose = picker.purpose;
        if (purpose == DancerPickerPurpose::learning && !learningDancerAllowed(name, pad)) {
            picker.notice = "Choose a different saved dancer.";
            return false;
        }
        const bool joining = purpose == DancerPickerPurpose::join;
        auto dancer = !joining && players[pad].name == name ? players[pad] : dancerOptions(name);
        if (joining && play && !joinDuringPlay(pad, dancer)) {
            picker.notice = pauseMenuOpen() ? "Resume the song to join." : "Wait for the next song to join.";
            return false;
        }

        if (joining && screen == MenuScreen::splash) beginScreenTransition();
        players[pad] = std::move(dancer);
        songSpeedOverride[pad].reset();
        confirmed[pad] = false;
        const bool saved = name.empty() || saveSetting(settings / ("pad-" + number(pad + 1) + "-profile"), name);
        closeDancerPicker(pad);
        if (joining && screen == MenuScreen::splash) {
            primaryPad = menuPad = pad;
            screen = MenuScreen::home;
        } else if (joining && !play) {
            launchOptions.reset();
            join(pad);
        } else if (purpose == DancerPickerPurpose::learning) {
            if (pad != primaryPad) joined = true;
            loadLearningProgress(pad);
        }
        if (!play) refreshBrowseFavorites();
        if (!saved) message = "Dancer selected. Could not save the pad assignment.";
        refreshDancerChoices();
        cue(MenuCue::forward);
        return true;
    }

    int quickChoice(int row) const
    {
        const auto& player = players[menuPad];
        switch (row) {
        case 0: return 0;
        case 1: return static_cast<int>(player.style);
        case 2: return player.speed.slot();
        case 3: return player.learning ? 1 : 0;
        default: return 0;
        }
    }

    int quickChoiceCount(int row) const
    {
        switch (row) {
        case 0: return 1;
        case 1: return arrows->styleCount();
        case 2: return ScrollSpeed::choiceCount;
        case 3: return 2;
        default: return 1;
        }
    }

    void resetQuickChoices(int first)
    {
        for (int row = first; row < static_cast<int>(optionMotion.size()); ++row)
            optionMotion[row].snap(quickChoice(row));
    }

    void openQuick(int pad)
    {
        startStarted = {};
        menuPad = pad;
        quickRow = 0;
        quickFocus.snap(0);
        previewOpen.snap(0);
        resetQuickChoices(0);
        quick = true;
        message.clear();
        cue(MenuCue::forward);
    }

    void quickDirection(int lane)
    {
        const int lastRow = joined && menuPad != primaryPad ? 4 : 3;
        const auto now = SDL_GetTicksNS();
        if (lane == 1 || lane == 2) {
            quickRow = std::clamp(quickRow + (lane == 1 ? 1 : -1), 0, lastRow);
            moveSelection(quickFocus, quickRow, now);
            previewOpen.move(quickRow == 1 ? 1 : 0, now);
            return;
        }
        const int delta = lane == 3 ? 1 : -1;
        const int previous = quickChoice(quickRow);
        switch (quickRow) {
        case 0: break;
        case 1: cycleArrowStyle(delta); break;
        case 2: changeSpeed(delta); break;
        case 3:
            if (currentPlayer().learning != (delta > 0)) toggleLearning();
            break;
        }
        const int next = quickChoice(quickRow);
        if (previous != next) {
            auto& motion = optionMotion[quickRow];
            const bool loopingWheel = quickRow == 1 && quickChoiceCount(quickRow) > stripVisible;
            moveSelection(motion, loopingWheel ? motion.target() + delta : next, now);
        }
    }

    bool learningTreeOpen() const
    {
        return screen == MenuScreen::learning && !play && !padScreen && !calibration;
    }

    void loadLearningProgress(int pad)
    {
        lessonProgress[pad].clear();
        manualLearningUnlocks[pad].clear();
        if (!records) {
            message = "Learning progress storage is unavailable.";
            return;
        }
        try {
            const auto key = profileKey(players[pad].name);
            lessonProgress[pad] = records->learningProgress(key);
            manualLearningUnlocks[pad] = records->learningUnlocks(key);
        } catch (const std::exception& error) {
            message = "Could not load " + players[pad].name + "’s progress.";
            std::cerr << "Read lesson progress: " << error.what() << '\n';
        }
    }

    void beginLearning()
    {
        beginScreenTransition();
        screen = MenuScreen::learning;
        columnUnlockPrompt.reset();
        confirmed.fill(false);
        learningFocus = Skill::panels;
        learningColumnScroll.snap(0);
        for (auto& rowScroll : learningRowScroll) rowScroll.snap(0);
        learningWheelDistance = 0;
        if (const auto* base = SDL_GetBasePath())
            bundledLessonLibrary = loadLibrary(fromUtf8(base) / "lessons", {}, probeAudioDuration);
        for (const auto& entry : lessons())
            lessonRecordings[static_cast<int>(entry.skill)] = lessonRecording(entry, library, &bundledLessonLibrary);
        lessonProgress = {};
        manualLearningUnlocks = {};
        message.clear();
        for (const int pad : {primaryPad, 1 - primaryPad}) {
            if (participating(pad) && players[pad].hasNamedProfile()
                && (pad == primaryPad || players[pad].name != players[primaryPad].name))
                loadLearningProgress(pad);
            else if (dancerPickers[pad]) {
                dancerPickers[pad]->purpose = DancerPickerPurpose::learning;
                updateDancerChoices(pad, savedDancers());
            } else if (participating(pad)) {
                openDancerPicker(pad, DancerPickerPurpose::learning);
            }
        }
        cue(MenuCue::forward);
    }

    static void scrollToLesson(MenuSpring& scroll, int selected, int visible, int count, Uint64 now)
    {
        const int earliest = std::max(0, selected - visible + 1);
        const int latest = std::min(selected, std::max(0, count - visible));
        scroll.move(std::clamp(static_cast<int>(scroll.target()), earliest, latest), now);
    }

    void focusLearningLesson(Skill target)
    {
        if (target == learningFocus) return;
        const auto& entry = lesson(target);
        const auto now = SDL_GetTicksNS();
        scrollToLesson(learningColumnScroll, entry.column, visibleLessonColumns, static_cast<int>(learningColumns.size()), now);
        scrollToLesson(learningRowScroll[entry.column], entry.row, visibleLessonRows, lessonRowsInColumn(entry.column), now);
        confirmed.fill(false);
        startStarted = {};
        learningFocus = target;
        message.clear();
        cue(MenuCue::move);
    }

    bool lessonWindowCanMove(int direction) const
    {
        const auto start = static_cast<int>(learningColumnScroll.target());
        return direction < 0 ? start > 0 : start + visibleLessonColumns < static_cast<int>(learningColumns.size());
    }

    void focusLearningColumn(int column, int row)
    {
        const Lesson* closest = nullptr;
        for (const auto& entry : lessons()) {
            if (entry.column == column && (!closest || std::abs(entry.row - row) < std::abs(closest->row - row)))
                closest = &entry;
        }
        if (closest) focusLearningLesson(closest->skill);
    }

    void advanceLessonWindow(int direction)
    {
        if (!lessonWindowCanMove(direction)) return;
        const auto column = static_cast<int>(learningColumnScroll.target()) + (direction < 0 ? -1 : visibleLessonColumns);
        focusLearningColumn(column, lesson(learningFocus).row);
    }

    void learningStart(int pad)
    {
        if (!participating(pad) || !players[pad].hasNamedProfile()) {
            openDancerPicker(pad, DancerPickerPurpose::learning);
            return;
        }
        if (dancerPickers[primaryPad] || (joined && dancerPickers[1 - primaryPad])) return;
        if (!lessonReady(pad)) return;
        if (joined) {
            if (confirmed[pad]) return;
            confirmed[pad] = true;
            if (!confirmed[1 - pad]) {
                cue(MenuCue::forward);
                return;
            }
        }
        launchLesson(normalTempo);
    }

    bool learningColumnOpenFor(int column, int pad) const
    {
        return learningColumnUnlocked(column, lessonProgress[pad], manualLearningUnlocks[pad]);
    }

    bool learningColumnOpen(int column) const
    {
        return learningColumnOpenFor(column, primaryPad) && (!joined || learningColumnOpenFor(column, 1 - primaryPad));
    }

    ScrollSpeed lessonSpeed(int pad) const
    {
        const auto& dancer = players[pad];
        if (const auto saved = lessonSpeedOverrides.find(dancer.name); saved != lessonSpeedOverrides.end()) {
            if (const auto speed = saved->second[static_cast<int>(learningFocus)]) return *speed;
        }
        if (learningFocus == Skill::bursts && dancer.speed == ScrollSpeed{}) return ScrollSpeed::fromSetting("200");
        return dancer.speed;
    }

    void applyLessonOptions()
    {
        for (int pad = 0; pad < 2; ++pad) {
            if (!participating(pad)) continue;
            const auto speed = launchOptions->speed[pad];
            if (speed != lessonSpeed(pad))
                lessonSpeedOverrides[players[pad].name][static_cast<int>(learningFocus)] = speed;
        }
        launchOptions.reset();
        cue(MenuCue::forward);
    }

    bool lessonReady(int pad)
    {
        const auto& entry = lesson(learningFocus);
        if (!records) {
            message = "Learning progress storage is unavailable.";
        } else if (!learningColumnOpenFor(entry.column, pad)) {
            columnUnlockPrompt = ColumnUnlockPrompt{entry.column, pad};
            startStarted = {};
            selectStarted = {};
            directionHolds = {};
            suppressHeldPadDirections();
            message.clear();
            cue(MenuCue::forward);
        } else if (joined && !learningColumnOpenFor(entry.column, 1 - pad)) {
            message = players[1 - pad].name + " can press Start to open this column.";
        } else if (!lessonAvailable(entry)) {
            message = "Add the required song and Singles chart to your library.";
        } else {
            return true;
        }
        return false;
    }

    void closeColumnUnlockPrompt(MenuCue sound)
    {
        columnUnlockPrompt.reset();
        suppressHeldPadDirections();
        cue(sound);
    }

    void activateColumnUnlockPrompt(int pad)
    {
        auto& prompt = *columnUnlockPrompt;
        if (pad != prompt.pad) return;
        if (prompt.row == 0) {
            closeColumnUnlockPrompt(MenuCue::back);
            return;
        }
        if (!prompt.confirming) {
            prompt.confirming = true;
            prompt.row = 0;
            suppressHeldPadDirections();
            cue(MenuCue::forward);
            return;
        }
        const auto& column = learningColumns[prompt.column];
        const auto& name = players[pad].name;
        try {
            records->unlockLearningColumn(profileKey(name), prompt.column);
            manualLearningUnlocks[pad].emplace(column.id);
            message = std::string(column.title) + " opened for " + name + ".";
            closeColumnUnlockPrompt(MenuCue::forward);
        } catch (const std::exception& error) {
            message = "Could not save the column unlock. Try again.";
            std::cerr << "Save column unlock: " << error.what() << '\n';
            closeColumnUnlockPrompt(MenuCue::back);
        }
    }

    void launchLesson(int rate)
    {
        launchAfterZoom([this, rate] { startLesson(rate); });
    }

    void startLesson(int rate)
    {
        confirmed.fill(false);
        if (!joined) closeDancerPicker(1 - primaryPad);
        const auto& definition = lesson(learningFocus);
        auto launch = [&](const Song& song, const Chart& chart, const std::vector<float>& pcm,
                          Microseconds from, Microseconds end, int adjustment, std::span<const Foot> feet) {
            auto appearance = players;
            for (int pad = 0; pad < 2; ++pad) appearance[pad].speed = lessonSpeed(pad);
            auto next = std::make_unique<Play>(renderer.get(), song, chart, pcm, from, end, rate, adjustment,
                                               feet, std::move(appearance), primaryPad, joined, opt.volume);
            next->beginReplay(offset, definition.id);
            if (play && !results) play->reportFrames();
            saveReplay(ReplayEnd::restarted);
            play = std::move(next);
        };
        try {
            const auto& recording = lessonRecordings[static_cast<int>(learningFocus)];
            if (recording) {
                const auto& song = *recording->song;
                const auto from = recording->bundled && rate == normalTempo ? 0 : recording->first - excerptLeadAtRate(rate);
                launch(song, recording->chart, Audio::decode(song.music), from,
                       recording->end, loadSongOffset(song), {});
            } else {
                const auto drill = syntheticLesson(definition);
                launch(lessonBeatSong, drill.chart, Audio::lessonBeat(drill.beatPeriod, drill.beats),
                       0, drill.beats * drill.beatPeriod, 0, drill.feet);
            }
            activePad = primaryPad;
            playbackMode = joined ? PlayMode::versus : PlayMode::solo;
            results = false;
            keys.fill(false);
            message.clear();
            suppressHeldPadDirections();
            std::cout << "lesson_started id=" << definition.id << " players=" << play->count()
                      << " tempo_pct=" << rate << std::endl;
        } catch (const std::exception& error) {
            message = "Could not play lesson. " + std::string(error.what());
        }
    }

    void finishLesson()
    {
        const auto& definition = lesson(learningFocus);
        const bool graded = play->audio.rate() == normalTempo;
        bool passed = true;
        lessonBest.fill(false);
        for (int index = 0; index < play->count(); ++index) {
            const auto& track = play->track(index);
            const int pad = track.pad;
            const auto attempt = gradeLesson(definition, track.chart, track.judge);
            lessonAttempts[pad] = attempt;
            passed = passed && attempt.passed;
            if (!graded) continue;
            try {
                records->recordLesson(profileKey(track.options.name), definition.id, attempt);
                auto [best, first] = lessonProgress[pad].try_emplace(std::string(definition.id), attempt);
                lessonBest[pad] = (definition.goal == LessonGoal::grade && (first || attempt.score > best->second.score))
                    || (attempt.passed && (first || !best->second.passed));
                best->second.score = std::max(best->second.score, attempt.score);
                best->second.passed = best->second.passed || attempt.passed;
            } catch (const std::exception& error) {
                message = "Could not save lesson progress. Retry to save a new attempt.";
                std::cerr << "Save lesson progress for pad " << pad + 1 << ": " << error.what() << '\n';
                passed = false;
            }
        }
        results = true;
        reviewAction = graded && passed ? 2 : 0;
        reviewFocus.snap(reviewAction);
    }

    static constexpr std::string_view nameKeys = "abcdefghijklmnopqrstuvwxyz0123456789";
    static constexpr int nameColumns = 10;
    static constexpr int nameShift = static_cast<int>(nameKeys.size());
    static constexpr int nameSpace = nameShift + 1;
    static constexpr int nameDelete = nameShift + 2;
    static constexpr int nameDone = nameShift + 3;

    void focusDancerName(int pad)
    {
        nameKeyboardPad = pad;
        if (!SDL_TextInputActive(window.get())) SDL_StartTextInput(window.get());
    }

    void beginDancerName(int pad)
    {
        auto& picker = *dancerPickers[pad];
        picker.editor.emplace();
        picker.notice.clear();
        if (!nameKeyboardPad) focusDancerName(pad);
        cue(MenuCue::forward);
    }

    void closeDancerName(int pad)
    {
        clearDirectionHold(pad);
        dancerPickers[pad]->editor.reset();
        if (nameKeyboardPad != pad) return;
        ignoredNameTextKey = 0;
        if (dancerPickers[1 - pad] && dancerPickers[1 - pad]->editor) focusDancerName(1 - pad);
        else {
            SDL_StopTextInput(window.get());
            nameKeyboardPad.reset();
        }
    }

    void closeDancerPicker(int pad)
    {
        if (!dancerPickers[pad]) return;
        if (dancerPickers[pad]->editor) closeDancerName(pad);
        dancerPickers[pad].reset();
    }

    void closeDancerPickers()
    {
        for (int pad = 0; pad < 2; ++pad) closeDancerPicker(pad);
    }

    void commitDancerName(int pad)
    {
        auto& picker = *dancerPickers[pad];
        const auto& draft = picker.editor->draft;
        const auto first = draft.find_first_not_of(' ');
        if (first == std::string::npos) {
            picker.notice = "Enter a dancer name.";
            return;
        }
        const auto name = draft.substr(first, draft.find_last_not_of(' ') - first + 1);
        if (!namedDancer(name)) {
            picker.notice = "Choose another name.";
            return;
        }
        const auto saved = savedDancers();
        if (std::ranges::find(saved, name) != saved.end()) {
            picker.notice = "That dancer already exists.";
            return;
        }
        if (!saveSetting(profileFile(settings, name, "speed"), "100")) {
            picker.notice = "Could not save the dancer.";
            return;
        }
        if (!acceptDancer(pad, name)) {
            closeDancerName(pad);
            refreshDancerChoices();
            updateDancerChoices(pad, savedDancers(), &name);
        }
    }

    static bool upperCase(const DancerNameEditor& editor)
    {
        const bool wordStart = editor.draft.empty() || std::string_view(" -_").find(editor.draft.back()) != std::string_view::npos;
        return wordStart != editor.shift;
    }

    static char nameLetter(const DancerNameEditor& editor, char ch)
    {
        return ch >= 'a' && ch <= 'z' && upperCase(editor) ? static_cast<char>(ch - 'a' + 'A') : ch;
    }

    static void appendDancerName(DancerNameEditor& editor, char ch)
    {
        if (editor.draft.size() >= 32) return;
        if (editor.shift && ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        editor.draft += nameLetter(editor, ch);
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')) editor.shift = false;
    }

    void moveDancerName(int pad, int lane)
    {
        auto& editor = *dancerPickers[pad]->editor;
        const int previous = editor.key;
        editor.gridActive = true;
        const int row = editor.key / nameColumns;
        const int column = editor.key % nameColumns;
        if (lane == 0 || lane == 3)
            editor.key = row * nameColumns + wrappedOption(column + (lane == 0 ? -1 : 1), nameColumns);
        else editor.key = wrappedOption(row + (lane == 2 ? -1 : 1), (nameDone + 1) / nameColumns) * nameColumns + column;
        if (editor.key != previous) cue(MenuCue::move);
    }

    void dancerNameStart(int pad)
    {
        auto& picker = *dancerPickers[pad];
        auto& editor = *picker.editor;
        editor.gridActive = true;
        picker.notice.clear();
        if (editor.key == nameDone) commitDancerName(pad);
        else if (editor.key == nameShift) {
            editor.shift = !editor.shift;
            cue(MenuCue::move);
        } else if (editor.key == nameDelete) {
            if (!editor.draft.empty()) {
                editor.draft.pop_back();
                cue(MenuCue::back);
            }
        } else if (editor.draft.size() < 32) {
            appendDancerName(editor, editor.key == nameSpace ? ' ' : nameKeys[editor.key]);
            cue(MenuCue::forward);
        }
    }

    void chooseDancer(int pad)
    {
        auto& picker = *dancerPickers[pad];
        if (picker.editor) dancerNameStart(pad);
        else if (picker.selected == static_cast<int>(picker.choices.size())) beginDancerName(pad);
        else acceptDancer(pad, std::string(picker.choices[picker.selected]));
    }

    bool handleDancerKeyboard(const SDL_Event& event)
    {
        if (!nameKeyboardPad) return false;
        const int pad = *nameKeyboardPad;
        auto& picker = *dancerPickers[pad];
        auto& editor = *picker.editor;
        if (event.type == SDL_EVENT_TEXT_INPUT) {
            const std::string_view input(event.text.text);
            const auto ignored = std::exchange(ignoredNameTextKey, 0);
            if (input.size() == 1) {
                const unsigned char ch = input[0];
                const auto lower = static_cast<SDL_Keycode>(ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch);
                if (ch == ignored || lower == ignored) return true;
            }
            for (const auto ch : input) {
                if (!profileCharacter(ch)) continue;
                clearDirectionHold(pad);
                editor.gridActive = false;
                picker.notice.clear();
                appendDancerName(editor, ch);
            }
            return true;
        }
        if (event.type != SDL_EVENT_KEY_DOWN) return false;

        const auto& key = event.key;
        const auto slot = keyboard.action(key.scancode);
        ignoredNameTextKey = 0;
        if (slot && slot->pad != pad) {
            const int other = slot->pad;
            if (dancerPickers[other] || (play && !results && play->optionsOnPad(other))
                || (slot->lane == padStart && key.scancode != SDL_SCANCODE_SPACE && canOpenJoinPicker(other))) {
                ignoredNameTextKey = key.key;
                return false;
            }
        }
        constexpr std::array arrows{SDL_SCANCODE_LEFT, SDL_SCANCODE_DOWN, SDL_SCANCODE_UP, SDL_SCANCODE_RIGHT};
        const auto direction = std::ranges::find(arrows, key.scancode);
        if (direction != arrows.end() || (slot && slot->pad == pad && slot->lane < padStart && editor.gridActive)) {
            if (!key.repeat) {
                const int lane = direction == arrows.end() ? slot->lane : static_cast<int>(direction - arrows.begin());
                menuKeyPresses[key.scancode] = true;
                ignoredNameTextKey = key.key;
                beginDirectionHold(lane, pad, ScrollArea::dancerName, key.timestamp, key.scancode);
            }
            return true;
        }
        switch (key.scancode) {
        case SDL_SCANCODE_TAB:
            if (!key.repeat && dancerPickers[1 - pad] && dancerPickers[1 - pad]->editor)
                focusDancerName(1 - pad);
            break;
        case SDL_SCANCODE_BACKSPACE:
            if (slot && slot->pad == pad && slot->lane == padBack && editor.gridActive) return false;
            clearDirectionHold(pad);
            editor.gridActive = false;
            if (!editor.draft.empty()) editor.draft.pop_back();
            picker.notice.clear();
            break;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER:
            if (!key.repeat) {
                if (editor.gridActive) dancerNameStart(pad);
                else commitDancerName(pad);
            }
            break;
        case SDL_SCANCODE_ESCAPE:
            if (!key.repeat) backPressed(pad);
            break;
        default:
            if (slot && slot->pad == pad && editor.gridActive && slot->lane == padStart) {
                ignoredNameTextKey = key.key;
                return false;
            }
            return true;
        }
        menuKeyPresses[key.scancode] = true;
        return true;
    }

    bool beginCalibration(bool animate = true)
    {
        try {
            if (opt.volume == 0) throw std::runtime_error("Set a nonzero volume before calibrating.");
            songPreview.silence();
            auto run = std::make_unique<CalibrationRun>(opt.volume);
            if (animate) beginScreenTransition();
            closeDancerPickers();
            calibration = std::move(run);
            pads.cancel();
            startStarted = {};
            return true;
        } catch (const std::exception& failure) {
            message = failure.what();
            if (calibration) calibration->status = message;
            return false;
        }
    }

    void leaveCalibration()
    {
        if (opt.calibrateAudio && library.songs.empty()) running = false;
        else beginScreenTransition();
        calibration.reset();
    }

    void beginSongSync(int pad)
    {
        if (library.songs.empty() || opt.volume == 0) {
            message = library.songs.empty() ? "Add a song to use Song Sync." : "Set a nonzero volume before calibrating.";
            return;
        }
        beginScreenTransition();
        beforeSongSync = SongSyncBrowseState{browser.selection(), browser.filters(), primaryPad, joined};
        browser.setFilters({});
        browser.reset();
        joined = false;
        primaryPad = menuPad = pad;
        refreshBrowseFavorites();
        filtersHighlighted = false;
        screen = MenuScreen::browse;
        browserFocus.snap(0);
        snapBrowserWheels();
        syncBrowser(true);
        message.clear();
        cue(MenuCue::forward);
    }

    void leaveSongSync()
    {
        stop();
        setBrowserFilters(beforeSongSync->filters);
        browser.reset(std::move(beforeSongSync->selection));
        primaryPad = menuPad = beforeSongSync->primaryPad;
        joined = beforeSongSync->joined;
        beforeSongSync.reset();
        refreshBrowseFavorites();
        snapBrowserWheels();
        syncBrowser(true);
        screen = MenuScreen::settings;
    }

    void updateCalibration(Uint64 now)
    {
        auto& run = *calibration;
        run.time = run.audio.position(now);
        if (run.time < TapCalibration::finishAt) return;
        beginScreenTransition();
        run.active = false;
        run.audio.stop();
        run.estimate = run.taps.estimate();
        if (run.estimate) {
            run.status = applyOffset(run.estimate->milliseconds)
                ? "Saved for gameplay" : "Applied for this session. Could not save the setting.";
        } else if (run.taps.count() < TapCalibration::minimumTaps) {
            run.status = "Too few taps. Try again and tap once per click.";
        } else {
            run.status = "Tap timing was uneven. Try again and follow the clicks.";
        }
    }

    void syncBrowser(bool reset = false)
    {
        const auto selection = browser.selectedSong();
        if (reset || selection != songIndex) {
            songIndex = selection;
            songSpeedOverride = {};
            confirmed.fill(false);
            matchChartsToPreferences();
            syncChartFocus(true);
        }
        message.clear();
    }

    int browserChoice(int row) const
    {
        if (row == 2) return static_cast<int>(browser.songPosition());
        if (row == 1) return static_cast<int>(browser.groupIndex());
        return filtersHighlighted ? filtersOption : static_cast<int>(browser.grouping());
    }

    int browseByCount() const { return beforeSongSync ? filtersOption : static_cast<int>(browseByLabels.size()); }

    void snapBrowserWheels(int first = 0)
    {
        for (int row = first; row < 3; ++row) browserWheels[row].snap(browserChoice(row));
    }

    void moveBrowserRow(bool down, bool canExit)
    {
        startStarted = {};
        directionHolds = {};
        const auto now = SDL_GetTicksNS();
        if (down && filtersHighlighted) {
            openFilters();
            cue(MenuCue::forward);
            return;
        }
        if (down ? browser.down() : browser.up()) {
            confirmed.fill(false);
            browserFocus.move(browser.depth(), now);
            if (down && browser.depth() == 2 && !beforeSongSync) saveBrowseSelection(settings, browser.selection());
            cue(down ? MenuCue::forward : MenuCue::back);
        } else if (!down && canExit) {
            if (beforeSongSync) leaveSongSync();
            else {
                beginScreenTransition();
                screen = MenuScreen::home;
            }
            cue(MenuCue::back);
            return;
        }
        syncBrowser();
    }

    static std::array<int, filterRows.size()> filterChoices(const SongFilters& filters)
    {
        return {static_cast<int>(filters.speed), static_cast<int>(filters.difficulty), static_cast<int>(filters.type),
                filters.favoritesOnly};
    }

    void openFilters()
    {
        auto& editor = filterEditor.emplace();
        editor.choices = filterChoices(browser.filters());
        for (std::size_t row = 0; row < filterRows.size(); ++row) editor.options[row].snap(editor.choices[row]);
    }

    void moveFilterEditor(bool vertical, int direction)
    {
        auto& editor = *filterEditor;
        const auto now = SDL_GetTicksNS();
        if (vertical) {
            editor.row = std::clamp(editor.row + direction, 0, applyFilterRow);
            moveSelection(editor.focus, editor.row, now);
        } else if (editor.row < applyFilterRow) {
            auto& choice = editor.choices[editor.row];
            const int last = static_cast<int>(filterRows[editor.row].options.size()) - 1;
            choice = std::clamp(choice + direction, 0, last);
            moveSelection(editor.options[editor.row], choice, now);
        }
    }

    void applyFilters()
    {
        const auto& values = filterEditor->choices;
        setBrowserFilters({static_cast<SongSpeedFilter>(values[0]), static_cast<SongDifficultyFilter>(values[1]),
                           static_cast<SongChartFilter>(values[2]), values[3] != 0});
        filterEditor.reset();
        filtersHighlighted = false;
        auto& wheel = browserWheels[0];
        const auto distance = std::remainder(static_cast<double>(browserChoice(0) - filtersOption), browseByCount());
        wheel.move(wheel.target() + distance, SDL_GetTicksNS());
        snapBrowserWheels(1);
        syncBrowser(true);
        cue(MenuCue::forward);
    }

    void menuDirection(int lane, int pad)
    {
        if (columnUnlockPrompt) {
            if (pad == columnUnlockPrompt->pad && (lane == 1 || lane == 2)) {
                const int row = lane == 1 ? 1 : 0;
                if (std::exchange(columnUnlockPrompt->row, row) != row) cue(MenuCue::move);
            }
            return;
        }
        if (confirmed[pad]) return;
        const bool vertical = lane == 1 || lane == 2;
        const int direction = lane == 0 || lane == 2 ? -1 : 1;
        if (auto& picker = dancerPickers[pad]) {
            if (picker->editor) moveDancerName(pad, lane);
            else {
                picker->selected = wrappedOption(picker->selected + direction, static_cast<int>(picker->choices.size()) + 1);
                picker->notice.clear();
                cue(MenuCue::move);
            }
        } else if (screen == MenuScreen::splash) {
            return;
        } else if (quick) {
            if (pad == menuPad) quickDirection(lane);
        } else if (filterEditor) {
            if (participating(pad)) moveFilterEditor(vertical, direction);
        } else if (controlMenu) {
            auto& menu = *controlMenu;
            if (vertical) {
                menu.row = std::clamp(menu.row + direction, 0, controlDoneRow);
                moveSelection(menu.rowMotion, menu.row);
            } else if (menu.row != controlDoneRow) {
                menu.column = std::clamp(menu.column + direction, 0, 3);
                moveSelection(menu.columnMotion, menu.column);
            }
        } else if (launchOptions) {
            if (participating(pad) && !(screen == MenuScreen::learning && vertical)) {
                auto& options = *launchOptions;
                if (failMode == FailMode::atEnd && vertical) {
                    moveSelection(options.rowFocus[pad], direction > 0 ? songTempoRow() : arrowSpeedRow(pad));
                } else if (options.rowFocus[pad].target() == songTempoRow()) {
                    const int next = std::clamp(options.tempo + direction * tempoStep, slowestTempo, normalTempo);
                    if (next != options.tempo) {
                        options.tempo = next;
                        confirmed.fill(false);
                        moveSelection(options.tempoFocus, tempoSlot(next));
                    }
                } else adjustLaunchSpeed(pad, direction);
            }
        } else if (songOffsetEditor) {
            auto& editor = *songOffsetEditor;
            if (vertical) {
                editor.row = std::clamp(editor.row + direction, static_cast<int>(offsetValueRow),
                                        static_cast<int>(offsetCancelRow));
                if (editor.row == offsetMedianRow && !editor.suggestion) editor.row += direction;
                moveSelection(editor.focus, editor.row);
            } else if (editor.row == offsetValueRow) changeSongOffset(direction);
        } else if (practicePicker) {
            const auto previousPoint = practicePoint;
            const auto previousSpeed = practiceSpeed;
            if (vertical) practiceSpeed = std::clamp(practiceSpeed - direction * tempoStep, slowestTempo, normalTempo);
            else updatePracticePoint(practicePoint + direction * 1'000'000);
            if (practicePoint != previousPoint || practiceSpeed != previousSpeed) cue(MenuCue::move);
        } else if (lapMenuOpen() || pauseMenuOpen()) {
            const int rows = lapMenuOpen() ? lapMenuLabels.size() : pauseMenuLabels.size();
            playMenuChoice = std::clamp(playMenuChoice + direction, 0, rows - 1);
            moveSelection(playMenuFocus, playMenuChoice);
        } else if (results) {
            if (screen == MenuScreen::learning && !participating(pad)) return;
            if (!play->refining()) {
                const auto count = screen == MenuScreen::learning ? lessonReviewLabels.size() : reviewActions().size();
                reviewAction = std::clamp(reviewAction + direction, 0, static_cast<int>(count) - 1);
                moveSelection(reviewFocus, reviewAction);
            }
        } else if (learningTreeOpen()) {
            if (!participating(pad) || (vertical && !learningColumnOpen(lesson(learningFocus).column))) return;
            focusLearningLesson(moveLessonFocus(learningFocus, lane));
        } else if (screen == MenuScreen::home) {
            if (!participating(pad)) return;
            homeRow = std::clamp(homeRow + direction, static_cast<int>(arcadeRow), static_cast<int>(quitRow));
            moveSelection(homeFocus, homeRow);
        } else if (screen == MenuScreen::settings) {
            if (vertical) {
                const int row = std::clamp(static_cast<int>(settingsRow) + direction, 0, static_cast<int>(SettingRow::padTest));
                settingsRow = static_cast<SettingRow>(row);
                moveSelection(settingsFocus, row);
            } else if (settingsRow == SettingRow::offset) {
                const int previous = offset;
                applyOffset(offset + direction * 5);
                if (offset != previous) cue(MenuCue::move);
            } else if (settingsRow == SettingRow::backgrounds) {
                toggleBackground();
                cue(MenuCue::move);
            }
        } else if (participating(pad)) {
            menuPad = pad;
            if (vertical) {
                if (browser.depth() == 2) changeChart(direction, pad);
                else moveBrowserRow(direction > 0, false);
                return;
            }
            const int row = browser.depth();
            const int old = browserChoice(row);
            if (row == 0) {
                const int option = wrappedOption(old + direction, browseByCount());
                filtersHighlighted = option == filtersOption;
                if (!filtersHighlighted) browser.setGrouping(static_cast<Grouping>(option));
            } else {
                browser.horizontal(direction);
            }
            if (browserChoice(row) != old) {
                auto& wheel = browserWheels[row];
                moveSelection(wheel, wheel.target() + direction);
                snapBrowserWheels(row + 1);
                if (row < 2 && !beforeSongSync && !filtersHighlighted) saveBrowseSelection(settings, browser.selection());
            }
            syncBrowser();
        }
    }

    void startPressed(int pad)
    {
        if (screenTransition || (screen == MenuScreen::learning && play && !participating(pad))) return;
        if (columnUnlockPrompt) {
            activateColumnUnlockPrompt(pad);
            return;
        }
        if (calibration) {
            if (!calibration->active) backPressed(pad);
        } else if (padScreen) {
            lastPadStart[pad] = SDL_GetTicksNS();
            std::cout << "pad_menu pad=" << pad + 1 << " button=start" << std::endl;
        } else if (controlMenu) {
            if (controlMenu->row == controlDoneRow) backPressed(pad);
            else beginControlCapture();
        } else if (dancerPickers[pad]) {
            chooseDancer(pad);
        } else if (canOpenJoinPicker(pad)) {
            openDancerPicker(pad, DancerPickerPurpose::join);
        } else if (quick) {
            if (pad != menuPad) return;
            quick = false;
            if (quickRow == 0) openDancerPicker(pad, DancerPickerPurpose::change);
            else {
                if (quickRow == 4) leaveSecondPad(pad);
                cue(MenuCue::back);
            }
        } else if (filterEditor) {
            if (participating(pad) && filterEditor->row == applyFilterRow) applyFilters();
        } else if (launchOptions) {
            if (!participating(pad)) return;
            if (screen == MenuScreen::learning) applyLessonOptions();
            else confirmSong(pad);
        } else if (songOffsetEditor) {
            activateSongOffsetRow();
        } else if (practicePicker) {
            cue(MenuCue::forward);
            launchAfterZoom([this] { startPractice(); });
        } else if (results) {
            if (screen == MenuScreen::learning) {
                if (!participating(pad)) return;
                if (reviewAction == 2) {
                    stop();
                    cue(MenuCue::back);
                } else launchLesson(reviewAction == 0 ? normalTempo : lessonRehearsalTempo);
            } else if (beforeSongSync) backPressed(pad);
            else {
                switch (reviewActions()[reviewAction]) {
                case ReviewAction::nextSong: stop(); break;
                case ReviewAction::practice: openPracticePicker(pad); break;
                case ReviewAction::songOffset: openSongOffsetEditor(); break;
                case ReviewAction::favorite: toggleReviewFavorite(pad); return;
                }
                cue(MenuCue::forward);
            }
        } else if (lapMenuOpen()) {
            if (playMenuChoice == 0) launchAfterZoom([this] { startPractice(); });
            else finishPractice(false);
            cue(playMenuChoice == 0 ? MenuCue::forward : MenuCue::back);
        } else if (pauseMenuOpen()) {
            if (!play->optionsOnPad(pad)) return;
            switch (static_cast<PauseChoice>(playMenuChoice)) {
            case PauseChoice::resume:
                setPaused(false);
                cue(MenuCue::forward);
                break;
            case PauseChoice::restart:
                launchAfterZoom([this] { restartPausedSong(); });
                break;
            case PauseChoice::end:
                if (screen == MenuScreen::learning) stop();
                else if (play->practicing()) finishPractice(false);
                else stop(songTransitionTime);
                cue(MenuCue::back);
                break;
            }
        } else if (play) {
            if (practiceFinished && play->testing()) backPressed(pad);
            else if (!play->refining() && play->optionsOnPad(pad)) {
                setPaused(true);
                if (pauseMenuOpen()) cue(MenuCue::forward);
            }
        } else if (learningTreeOpen()) {
            learningStart(pad);
        } else if (screen == MenuScreen::home) {
            if (homeRow <= practiceRow) {
                if (library.songs.empty()) {
                    message = "Add songs to play Arcade or Practice. Learning has built-in drills.";
                    return;
                }
                beginScreenTransition();
                message.clear();
                failMode = homeRow == arcadeRow ? FailMode::immediate : FailMode::atEnd;
                mode = joined ? PlayMode::versus : PlayMode::solo;
                menuPad = pad;
                browser.reset();
                refreshBrowseFavorites();
                browserFocus.snap(0);
                filtersHighlighted = false;
                snapBrowserWheels();
                syncBrowser(true);
                screen = MenuScreen::browse;
                cue(MenuCue::forward);
            } else if (homeRow == learningRow) {
                beginLearning();
            } else if (homeRow == settingsMenuRow) {
                beginScreenTransition();
                closeDancerPickers();
                screen = MenuScreen::settings;
                message.clear();
                cue(MenuCue::forward);
            } else {
                running = false;
            }
        } else if (screen == MenuScreen::settings) {
            if (settingsRow == SettingRow::clicks) {
                if (beginCalibration()) cue(MenuCue::forward);
            }
            else if (settingsRow == SettingRow::songSync) beginSongSync(pad);
            else if (settingsRow == SettingRow::backgrounds) {
                toggleBackground();
                cue(MenuCue::move);
            }
            else if (settingsRow == SettingRow::controls) openControls();
            else if (settingsRow == SettingRow::padTest) {
                setPadTest(true);
                cue(MenuCue::forward);
            }
        } else if (screen == MenuScreen::splash || !participating(pad)) {
            return;
        } else if (browser.depth() < 2) {
            menuPad = pad;
            moveBrowserRow(true, false);
        } else if (beforeSongSync) {
            menuPad = pad;
            cue(MenuCue::forward);
            launchSong(true);
        } else {
            menuPad = pad;
            if (!hasStyle(mode)) {
                message = unavailableChartMessage();
                return;
            }
            confirmSong(pad);
        }
    }

    void confirmSong(int pad)
    {
        if (confirmed[pad]) return;
        cue(MenuCue::forward);
        directionHolds = {};
        startStarted[pad].reset();
        selectStarted[pad].reset();
        if (joined) {
            confirmed[pad] = true;
            if (!confirmed[0] || !confirmed[1]) return;
        }
        browserFocus.snap(browser.depth());
        syncChartFocus(true);
        launchSong();
    }

    bool undoReady(int pad)
    {
        if (!std::exchange(confirmed[pad], false)) return false;
        if (launchingPlayback()) screenTransition.reset();
        cue(MenuCue::back);
        return true;
    }

    void backPressed(int pad)
    {
        if (columnUnlockPrompt) {
            if (pad == columnUnlockPrompt->pad) closeColumnUnlockPrompt(MenuCue::back);
            return;
        }
        if (screen == MenuScreen::learning && play && !participating(pad)) return;
        if (undoReady(pad)) return;
        if (dancerPickers[pad]) {
            auto& picker = *dancerPickers[pad];
            picker.notice.clear();
            if (picker.editor) closeDancerName(pad);
            else {
                const bool learning = picker.purpose == DancerPickerPurpose::learning;
                const bool leaveLearning = learning && pad == primaryPad && !players[pad].hasNamedProfile();
                if (leaveLearning) beginScreenTransition();
                closeDancerPicker(pad);
                if (leaveLearning) {
                    closeDancerPickers();
                    screen = MenuScreen::home;
                } else if (learning && pad != primaryPad && !learningDancerAllowed(players[pad].name, pad) && joined) {
                    leaveSecondPad(pad);
                    lessonProgress[pad].clear();
                    manualLearningUnlocks[pad].clear();
                    refreshDancerChoices();
                }
            }
        } else if (quick) {
            if (pad != menuPad) return;
            quick = false;
        }
        else if (controlMenu) closeControls();
        else if (songOffsetEditor) {
            songOffsetEditor.reset();
            message.clear();
        } else if (filterEditor) {
            if (!participating(pad)) return;
            filterEditor.reset();
        } else if (launchOptions) {
            if (!participating(pad)) return;
            if (screen == MenuScreen::browse) {
                for (int player = 0; player < 2; ++player)
                    if (confirmed[player]) songSpeedOverride[player] = launchOptions->speed[player];
            }
            launchOptions.reset();
            message.clear();
        } else if (calibration) leaveCalibration();
        else if (pads.learningPad() >= 0) pads.cancel();
        else if (padScreen) setPadTest(false);
        else if (practicePicker) {
            beginScreenTransition();
            practicePicker = false;
        }
        else if (pauseMenuOpen() && play->optionsOnPad(pad)) setPaused(false);
        else if (play && beforeSongSync) leaveSongSync();
        else if (play && play->practicing()) finishPractice(false);
        else if (play) {
            if (!results) return;
            stop();
            if (screen == MenuScreen::learning) message.clear();
        }
        else if (learningTreeOpen()) {
            confirmed.fill(false);
            if (pad == primaryPad) {
                beginScreenTransition();
                closeDancerPickers();
                screen = MenuScreen::home;
            } else if (joined) {
                leaveSecondPad(pad);
                lessonProgress[pad].clear();
                manualLearningUnlocks[pad].clear();
                menuPad = primaryPad;
            } else return;
            message.clear();
        }
        else if (screen == MenuScreen::settings) {
            beginScreenTransition();
            screen = MenuScreen::home;
        }
        else if (screen == MenuScreen::home && pad == primaryPad) {
            beginScreenTransition();
            closeDancerPickers();
            players.fill(dancerOptions(""));
            joined = false;
            screen = MenuScreen::splash;
            refreshBrowseFavorites();
            message.clear();
        }
        else if (screen == MenuScreen::browse) {
            if (!leaveSecondPad(pad)) {
                moveBrowserRow(false, true);
                return;
            }
        } else return;
        cue(MenuCue::back);
    }

    void selectPressed(int pad)
    {
        if (undoReady(pad)) return;
        if (controlMenu) {
            backPressed(pad);
        } else if (dancerPickers[pad] || quick) {
            backPressed(pad);
        } else if (launchOptions || filterEditor) {
            backPressed(pad);
        } else if (pauseMenuOpen()) {
            backPressed(pad);
        } else if (practicePicker || lapMenuOpen()) {
            backPressed(pad);
        } else if (play && play->practicing()) {
            startPractice(play->testing());
            cue(MenuCue::back);
        } else if (play && !results && !play->refining() && play->optionsOnPad(pad)) {
            startPressed(pad);
        } else if (!play && !padScreen && !calibration && screen == MenuScreen::browse) {
            if (participating(pad)) {
                menuPad = pad;
                moveBrowserRow(false, pad == primaryPad);
            }
        } else {
            if (padScreen) std::cout << "pad_menu pad=" << pad + 1 << " button=select" << std::endl;
            backPressed(pad);
        }
    }

    bool inSongBrowser(int pad) const
    {
        return screen == MenuScreen::browse && !play && !quick && !filterEditor && !dancerPickers[pad] && !launchOptions
            && !calibration && !padScreen && participating(pad);
    }

    bool canHoldSelect(int pad) const
    {
        if (columnUnlockPrompt || launchOptions) return false;
        return (inSongBrowser(pad) && !beforeSongSync) || (learningTreeOpen() && participating(pad) && !dancerPickers[pad]);
    }

    bool openHeldOptions(int pad, Uint64 now)
    {
        auto& started = selectStarted[pad];
        if (!started || now < *started || now - *started < menuHoldTime || !canHoldSelect(pad)) return false;
        started.reset();
        if (learningTreeOpen()) openDancerPicker(pad, DancerPickerPurpose::learning);
        else openQuick(pad);
        return true;
    }

    bool canHoldStart(int pad) const
    {
        if (confirmed[pad] || screenTransition) return false;
        if (screen != MenuScreen::learning)
            return inSongBrowser(pad) && !beforeSongSync && browser.depth() == 2 && hasStyle(mode);
        if (launchOptions || columnUnlockPrompt || padScreen || calibration || dancerPickers[0] || dancerPickers[1]
            || !(learningTreeOpen() || results) || !participating(pad) || !players[pad].hasNamedProfile()) return false;
        const auto& entry = lesson(learningFocus);
        return records && learningColumnOpen(entry.column) && lessonAvailable(entry);
    }

    void setPadTest(bool visible)
    {
        beginScreenTransition();
        pads.cancel();
        startStarted = {};
        if (visible) closeDancerPickers();
        padScreen = visible;
    }

    void openControls()
    {
        beginScreenTransition();
        pads.cancel();
        startStarted = {};
        controlMenu.emplace();
        cue(MenuCue::forward);
    }

    bool capturingControl() const
    {
        return controlMenu && (controlMenu->keyboardCapture || pads.learningPad() >= 0);
    }

    void closeControls()
    {
        if (capturingControl()) {
            controlMenu->keyboardCapture = false;
            controlMenu->message.clear();
            pads.cancel();
        } else {
            beginScreenTransition();
            controlMenu.reset();
        }
        startStarted = {};
        selectStarted = {};
    }

    void beginControlCapture()
    {
        if (capturingControl() || controlMenu->row == controlDoneRow) return;
        auto& menu = *controlMenu;
        menu.message.clear();
        if (menu.column % 2) {
            padDown = {};
            padChord = {};
            menuPadPresses = {};
            pads.beginControl({menu.column / 2, menu.row});
        } else {
            menu.keyboardCapture = true;
        }
        cue(MenuCue::forward);
    }

    void controlsClick(float windowX, float windowY)
    {
        SDL_FPoint point{};
        if (!SDL_RenderCoordinatesFromWindow(renderer.get(), windowX, windowY, &point.x, &point.y)) return;
        if (SDL_PointInRectFloat(&point, &controlDoneButton)) {
            backPressed(menuPad);
        } else if (!capturingControl()) {
            for (int row = 0; row < padControlCount; ++row) {
                for (int column = 0; column < 4; ++column) {
                    const auto cell = controlCell(row, column);
                    if (!SDL_PointInRectFloat(&point, &cell)) continue;
                    auto& menu = *controlMenu;
                    menu.row = row;
                    menu.column = column;
                    menu.rowMotion.snap(row);
                    menu.columnMotion.snap(column);
                    beginControlCapture();
                    return;
                }
            }
        }
    }

    bool canSwapPads() const
    {
        return padScreen && !calibration && pads.learningPad() < 0;
    }

    void swapPads()
    {
        startStarted = {};
        if (!pads.swapAssignments()) return;
        std::swap(padDown[0], padDown[1]);
        std::swap(padChord[0], padChord[1]);
        std::swap(menuPadPresses[0], menuPadPresses[1]);
        std::swap(lastPadStart[0], lastPadStart[1]);
    }

    bool openHeldPadSwap(int pad, Uint64 now)
    {
        const auto started = startStarted[pad];
        if (!canSwapPads() || !started || now < *started || now - *started < menuHoldTime) return false;
        swapPads();
        return true;
    }

    bool openHeldLaunchOptions(int pad, Uint64 now)
    {
        const auto started = startStarted[pad];
        if (!started || now < *started || now - *started < menuHoldTime || !canHoldStart(pad)) return false;
        startStarted = {};
        selectStarted = {};
        menuPad = pad;
        message.clear();
        const bool learning = screen == MenuScreen::learning;
        const auto speeds = learning ? std::array{lessonSpeed(0), lessonSpeed(1)} : std::array{songSpeed(0), songSpeed(1)};
        if (learning) confirmed.fill(false);
        launchOptions.emplace();
        launchOptions->speed = speeds;
        launchOptions->tempoFocus.snap(tempoSlot(normalTempo));
        for (int player = 0; player < 2; ++player) {
            launchOptions->speedFocus[player].snap(speeds[player].slot());
            launchOptions->rowFocus[player].snap(arrowSpeedRow(player));
        }
        cue(MenuCue::forward);
        return true;
    }

    std::optional<ScrollArea> repeatArea(int pad) const
    {
        if (!windowFocused) return {};
        if (dancerPickers[pad]) {
            if (dancerPickers[pad]->editor) return ScrollArea::dancerName;
            return {};
        }
        if (quick || launchOptions || padScreen || calibration) return {};
        if (songOffsetEditor && songOffsetEditor->row == offsetValueRow) return ScrollArea::songOffset;
        if (practicePicker) return ScrollArea::practice;
        if (!confirmed[pad] && inSongBrowser(pad) && browser.depth() == 2) return ScrollArea::songs;
        return {};
    }

    void beginDirectionHold(int lane, int pad, ScrollArea area, Uint64 timestamp,
                            SDL_Scancode key = SDL_SCANCODE_UNKNOWN)
    {
        auto& directionHold = directionHolds[pad];
        if (directionHold) finishDirectionHold(pad);
        const bool pending = area == ScrollArea::songs;
        if (!pending) menuDirection(lane, pad);
        const auto repeatAt = timestamp + scrollRepeatDelay;
        directionHold = DirectionHold{area, lane, key, pending ? timestamp + songChordGrace : repeatAt,
                                      repeatAt, pending};
    }

    void clearDirectionHold(int pad) { directionHolds[pad].reset(); }

    void finishDirectionHold(int pad)
    {
        const auto held = std::exchange(directionHolds[pad], std::nullopt);
        if (held && held->pending && repeatArea(pad) == held->area)
            menuDirection(held->lane, pad);
    }

    bool oppositeSongKeyHeld(int lane, int pad) const
    {
        const auto& directionHold = directionHolds[pad];
        if (!directionHold || directionHold->area != ScrollArea::songs) return false;
        return directionHold->key == keyboard.key(pad, 3 - lane);
    }

    void releasePadDirectionHold(const PadEdge& edge, std::optional<ScrollArea> area)
    {
        auto& held = directionHolds[edge.pad];
        if (!held || held->key != SDL_SCANCODE_UNKNOWN || held->lane != edge.lane) return;
        if (area != held->area || !menuPadPresses[edge.pad][edge.lane].debouncing(edge.timestamp)) {
            finishDirectionHold(edge.pad);
        } else if (std::exchange(held->pending, false)) {
            // A tap commits immediately. A re-press can resume the original repeat deadline.
            held->moveAt = held->firstRepeatAt;
            menuDirection(edge.lane, edge.pad);
        }
    }

    void menuPadDirectionEdge(const PadEdge& edge, bool moveOnRelease, bool canNavigate)
    {
        auto& chord = padChord[edge.pad];
        const auto area = repeatArea(edge.pad);
        const bool horizontal = edge.lane == 0 || edge.lane == 3;
        if (!edge.down) {
            releasePadDirectionHold(edge, area);
            if (!chord && canNavigate && moveOnRelease && !(horizontal && area)) menuDirection(edge.lane, edge.pad);
            return;
        }
        auto& press = menuPadPresses[edge.pad][edge.lane];
        const bool firstPress = press.press(edge.timestamp);
        const auto& down = padDown[edge.pad];
        if (!chord && area && (horizontal || *area == ScrollArea::dancerName)) {
            press.consumeRelease();
            if (*area == ScrollArea::songs && down[0] && down[3]) {
                chord = true;
                selectPressed(edge.pad);
            } else if (firstPress) {
                beginDirectionHold(edge.lane, edge.pad, *area, edge.timestamp);
            }
        } else if (!chord && down[1] && down[2]
                   && (!quick || dancerPickers[edge.pad] || canOpenJoinPicker(edge.pad))) {
            chord = true;
            startPressed(edge.pad);
        }
    }

    void updateMenuHolds(Uint64 now)
    {
        for (int pad = 0; pad < 2; ++pad) {
            openHeldOptions(pad, now);
            if (!openHeldPadSwap(pad, now)) openHeldLaunchOptions(pad, now);
            auto& directionHold = directionHolds[pad];
            if (!directionHold) continue;
            auto& held = *directionHold;
            if (repeatArea(pad) != held.area) {
                directionHold.reset();
            } else if (held.key == SDL_SCANCODE_UNKNOWN && !padDown[pad][held.lane]) {
                if (!menuPadPresses[pad][held.lane].debouncing(now)) directionHold.reset();
            } else if (now >= held.moveAt) {
                if (std::exchange(held.pending, false)) {
                    held.moveAt = held.key == SDL_SCANCODE_UNKNOWN ? held.firstRepeatAt
                        : now + (scrollRepeatDelay - songChordGrace);
                } else held.moveAt = now + scrollRepeatInterval;
                menuDirection(held.lane, pad);
            }
        }
    }

    void startEdge(int pad, bool down, Uint64 timestamp)
    {
        if (controlMenu) {
            if (down) startStarted[pad] = timestamp;
            else if (std::exchange(startStarted[pad], std::nullopt)) startPressed(pad);
            return;
        }
        if (down) {
            clearDirectionHold(pad);
            if (canSwapPads()) {
                startPressed(pad);
                startStarted[pad] = timestamp;
            } else if (canHoldStart(pad)) startStarted[pad] = timestamp;
            else startPressed(pad);
        } else if (startStarted[pad]) {
            if (openHeldPadSwap(pad, timestamp) || openHeldLaunchOptions(pad, timestamp)) return;
            startStarted[pad].reset();
            if (canHoldStart(pad)) startPressed(pad);
        }
    }

    void selectEdge(int pad, bool down, Uint64 timestamp)
    {
        auto& started = selectStarted[pad];
        if (down) {
            clearDirectionHold(pad);
            if (canHoldSelect(pad)) started = timestamp;
            else selectPressed(pad);
        } else if (started) {
            if (openHeldOptions(pad, timestamp)) return;
            started.reset();
            if (canHoldSelect(pad)) selectPressed(pad);
        }
    }

    void padEdge(const PadEdge& edge)
    {
        if (capturingControl()) return;
        const bool moveOnRelease = edge.lane < padStart && !edge.down
            && menuPadPresses[edge.pad][edge.lane].release();
        auto& cancelled = unreadyPadPresses[edge.pad][edge.lane];
        if (!edge.down && std::exchange(cancelled, false)) return;
        if (edge.lane != padStart && confirmed[edge.pad]) {
            if (edge.down) cancelled = undoReady(edge.pad);
            else if (edge.lane < padStart) {
                auto& down = padDown[edge.pad];
                down[edge.lane] = false;
                if (std::ranges::none_of(down, [](bool state) { return state; })) padChord[edge.pad] = false;
            }
            return;
        }
        if (screenTransition) {
            if (edge.lane < padStart) {
                auto& down = padDown[edge.pad];
                down[edge.lane] = edge.down;
                padChord[edge.pad] = std::ranges::any_of(down, [](bool state) { return state; });
            }
            return;
        }
        if (edge.lane == padStart || edge.lane == padBack) {
            if (edge.lane == padBack) selectEdge(edge.pad, edge.down, edge.timestamp);
            else startEdge(edge.pad, edge.down, edge.timestamp);
            return;
        }
        auto& down = padDown[edge.pad];
        down[edge.lane] = edge.down;
        auto& chord = padChord[edge.pad];
        if (dancerPickers[edge.pad] || (play && canOpenJoinPicker(edge.pad))) {
            menuPadDirectionEdge(edge, moveOnRelease, dancerPickers[edge.pad].has_value());
        } else if (calibration) {
            chord = std::ranges::any_of(down, [](bool state) { return state; });
            if (edge.down && calibration->active) calibration->tap(edge.timestamp, edge.lane, edge.pad);
            else if (edge.down && down[1] && down[2]) leaveCalibration();
        } else if (padScreen) {
            std::cout << "pad_edge pad=" << edge.pad + 1 << " lane=" << directions[edge.lane]
                      << " down=" << edge.down << " ts_ns=" << edge.timestamp << std::endl;
        } else if (play && !results && !practiceFinished && !pauseMenuOpen()) {
            if (play->refining()) play->edge(edge.timestamp, edge.lane, edge.down, offset, edge.pad);
            else sendStep(edge.timestamp, edge.pad, edge.lane,
                          edge.down || keyboardHeld(edge.lane, edge.pad), edge.pad, edge.down);
        } else if (play && !results && !lapMenuOpen() && !pauseMenuOpen()) {
            chord = std::ranges::any_of(down, [](bool state) { return state; });
        } else menuPadDirectionEdge(edge, moveOnRelease, true);
        if (std::ranges::none_of(down, [](bool state) { return state; })) chord = false;
    }

    void sendStep(Uint64 stamp, int pad, int lane, bool down, int source,
                  std::optional<bool> rawDown = {}, ReplaySource origin = ReplaySource::none)
    {
        const auto panel = playbackMode == PlayMode::doubles ? lane + pad * 4 : lane;
        if (play->count() == 2) play->edge(stamp, panel, down, offset, source, pad, rawDown, origin);
        else if (playbackMode == PlayMode::doubles || play->refining() || pad == activePad)
            play->edge(stamp, panel, down, offset, source, 0, rawDown, origin);
    }

    bool keyboardHeld(int lane, int pad) const
    {
        return keys[keyboard.key(pad, lane)];
    }

    void mappedKey(PadControlSlot slot, const SDL_KeyboardEvent& key)
    {
        const auto [pad, lane] = slot;
        if (lane != padStart && confirmed[pad]) {
            if (key.down && !key.repeat && undoReady(pad)) menuKeyPresses[key.scancode] = true;
            return;
        }
        if (screenTransition) {
            if (key.down) menuKeyPresses[key.scancode] = true;
            return;
        }
        const int source = -1 - pad;
        if (calibration) {
            if (!key.down || key.repeat) return;
            if (lane == padBack || (lane == padStart && !calibration->active)) backPressed(pad);
            else if (lane < padStart) calibration->tap(key.timestamp, lane, source);
            return;
        }
        if (lane >= padStart) {
            if (!key.repeat) {
                if (lane == padStart) startEdge(pad, key.down, key.timestamp);
                else selectEdge(pad, key.down, key.timestamp);
            }
            return;
        }
        if (const auto& picker = dancerPickers[pad]) {
            if (key.down && !key.repeat) {
                menuKeyPresses[key.scancode] = true;
                if (picker->editor) beginDirectionHold(lane, pad, ScrollArea::dancerName, key.timestamp, key.scancode);
                else menuDirection(lane, pad);
            }
            return;
        }
        if (padScreen || pauseMenuOpen()) {
            keys[key.scancode] = key.down;
            if (!padScreen && key.down && !key.repeat) menuDirection(lane, pad);
            return;
        }
        if (play && !results && !practiceFinished) {
            if (key.repeat || keys[key.scancode] == key.down) return;
            keys[key.scancode] = key.down;
            sendStep(key.timestamp, pad, lane, key.down || (!play->refining() && padDown[pad][lane]), source, key.down);
            return;
        }
        if (lane == 0 || lane == 3) {
            if (const auto area = repeatArea(pad)) {
                if (key.down && !key.repeat) {
                    menuKeyPresses[key.scancode] = true;
                    if (oppositeSongKeyHeld(lane, pad)) selectPressed(pad);
                    else beginDirectionHold(lane, pad, *area, key.timestamp, key.scancode);
                }
                return;
            }
        } else if (inSongBrowser(pad) && browser.depth() < 2) {
            if (key.down && !key.repeat) {
                menuKeyPresses[key.scancode] = true;
                menuDirection(lane, pad);
            }
            return;
        }
        if (key.down && (!play || results || (lapMenuOpen() && !key.repeat))) menuDirection(lane, pad);
    }

    void reviewClick(float windowX, float windowY)
    {
        SDL_FPoint point{};
        if (!SDL_RenderCoordinatesFromWindow(renderer.get(), windowX, windowY, &point.x, &point.y)) return;
        if (songOffsetEditor) {
            auto& editor = *songOffsetEditor;
            for (int row = offsetValueRow; row <= offsetCancelRow; ++row) {
                const auto box = songOffsetRow(row);
                if (!SDL_PointInRectFloat(&point, &box)) continue;
                if (row == offsetMedianRow && !editor.suggestion) return;
                editor.row = row;
                editor.focus.snap(row);
                if (row == offsetValueRow) {
                    for (const int direction : {-1, 1}) {
                        const auto step = songOffsetStep(direction);
                        if (SDL_PointInRectFloat(&point, &step)) changeSongOffset(direction);
                    }
                } else activateSongOffsetRow();
                return;
            }
        } else if (!play->refining()) {
            const auto actions = reviewActions();
            const int count = static_cast<int>(actions.size());
            for (int item = 0; item < count; ++item) {
                const auto box = reviewButton(item);
                if (!SDL_PointInRectFloat(&point, &box)) continue;
                reviewAction = item;
                reviewFocus.snap(item);
                int pad = primaryPad;
                if (actions[item] == ReviewAction::favorite) {
                    const auto* player = play->optionsOnPad(pad);
                    if (!player || !player->hasNamedProfile()) pad = 1 - pad;
                }
                startPressed(pad);
                return;
            }
        }
    }

    void timelineClick(float windowX, float windowY)
    {
        if (!play || !play->allowsPractice() || pauseMenuOpen() || calibration || padScreen) return;
        SDL_FPoint point{};
        if (!SDL_RenderCoordinatesFromWindow(renderer.get(), windowX, windowY, &point.x, &point.y)) return;
        if (practicePicker) {
            if (SDL_PointInRectFloat(&point, &practiceTimeline))
                updatePracticePoint(timelineTimeAt(practiceTimeline, point.x, practiceStart(), play->length()));
        } else if (!results) {
            if (const auto position = play->timelineHit(point.x, point.y)) {
                const bool seek = !play->practicing() || play->testing();
                practicePoint = *position;
                startPractice(seek);
            }
        }
    }

    void handle(const SDL_Event& event)
    {
        if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
            running = false;
            return;
        }
        if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED) windowFocused = true;
        if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) windowFocused = false;
        if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST || event.type == SDL_EVENT_JOYSTICK_REMOVED) {
            selectStarted = {};
            startStarted = {};
            directionHolds = {};
            menuPadPresses = {};
            if (launchingPlayback()) {
                screenTransition.reset();
                confirmed.fill(false);
            }
            if (event.type == SDL_EVENT_JOYSTICK_REMOVED) unreadyPadPresses = {};
        }
        if ((event.type == SDL_EVENT_AUDIO_DEVICE_REMOVED || event.type == SDL_EVENT_AUDIO_DEVICE_FORMAT_CHANGED)
            && !event.adevice.recording) menuAudio.reset();
        if (event.type == SDL_EVENT_MOUSE_WHEEL && !screenTransition && learningTreeOpen() && !columnUnlockPrompt
            && !launchOptions && !dancerPickers[0] && !dancerPickers[1]) {
            const float delta = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.x : event.wheel.x;
            if (delta * learningWheelDistance < 0) learningWheelDistance = 0;
            learningWheelDistance += delta;
            if (std::abs(learningWheelDistance) >= 1) {
                advanceLessonWindow(learningWheelDistance < 0 ? -1 : 1);
                learningWheelDistance = 0;
            }
            return;
        }
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button == SDL_BUTTON_LEFT) {
            if (screenTransition) return;
            if (launchOptions && screen == MenuScreen::learning) return;
            if (columnUnlockPrompt) {
                if (event.button.clicks <= 1) learningClick(event.button.x, event.button.y);
            } else if (controlMenu) {
                controlsClick(event.button.x, event.button.y);
            } else if (dancerClick(event.button.x, event.button.y)) {
                return;
            } else if (screen == MenuScreen::learning && !padScreen && !calibration && (!play || results)) {
                learningClick(event.button.x, event.button.y);
            } else if (canSwapPads()) {
                SDL_FPoint point{};
                if (SDL_RenderCoordinatesFromWindow(renderer.get(), event.button.x, event.button.y, &point.x, &point.y)
                    && SDL_PointInRectFloat(&point, &padSwapButton)) swapPads();
            } else if (results && !practicePicker) {
                reviewClick(event.button.x, event.button.y);
            } else {
                timelineClick(event.button.x, event.button.y);
            }
            return;
        }
        if (calibration && calibration->active
            && ((event.type == SDL_EVENT_AUDIO_DEVICE_REMOVED
                 || event.type == SDL_EVENT_AUDIO_DEVICE_FORMAT_CHANGED) && !event.adevice.recording)) {
            beginScreenTransition();
            calibration->audio.stop();
            calibration->active = false;
            calibration->status = "Audio device changed. Try again.";
        }
        if (play && !results && play->refining()
            && ((event.type == SDL_EVENT_AUDIO_DEVICE_REMOVED
                 || event.type == SDL_EVENT_AUDIO_DEVICE_FORMAT_CHANGED) && !event.adevice.recording)) {
            stop();
            message = "Audio device changed. Try again.";
        }
        if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
            if (play && !results && !practiceFinished && !pauseMenuOpen()) {
                for (int pad = 0; pad < 2; ++pad) {
                    for (int lane = 0; lane < 4; ++lane) {
                        if (keyboardHeld(lane, pad) && (play->refining() || !padDown[pad][lane]))
                            sendStep(event.common.timestamp, pad, lane, false, -1 - pad, {}, ReplaySource::system);
                    }
                }
            }
            keys.fill(false);
        }
        for (const auto& edge : pads.event(event)) padEdge(edge);
        if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) {
            const auto& key = event.key;
            if (key.scancode < SDL_SCANCODE_UNKNOWN || key.scancode >= SDL_SCANCODE_COUNT) return;
            auto& handled = menuKeyPresses[key.scancode];
            if (handled && (!key.down || key.repeat)) {
                if (!key.down) {
                    handled = false;
                    for (int pad = 0; pad < 2; ++pad)
                        if (directionHolds[pad] && directionHolds[pad]->key == key.scancode) finishDirectionHold(pad);
                } else if (nameKeyboardPad) ignoredNameTextKey = key.key;
                return;
            }
            if (key.down && !key.repeat) handled = false;
        }
        if (screenTransition) {
            if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) {
                if (const auto slot = keyboard.action(event.key.scancode)) mappedKey(*slot, event.key);
                else if (event.key.down) menuKeyPresses[event.key.scancode] = true;
            }
            return;
        }
        if (columnUnlockPrompt) {
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
                const int pad = columnUnlockPrompt->pad;
                if (event.key.scancode == SDL_SCANCODE_ESCAPE) backPressed(pad);
                else if (const auto slot = keyboard.action(event.key.scancode); slot && slot->pad == pad)
                    mappedKey(*slot, event.key);
            }
            return;
        }
        if (handleDancerKeyboard(event)) return;
        if (event.type != SDL_EVENT_KEY_DOWN && event.type != SDL_EVENT_KEY_UP) return;
        const auto& key = event.key;
        if (capturingControl()) {
            if (!key.down || key.repeat) return;
            auto& menu = *controlMenu;
            if (key.scancode == SDL_SCANCODE_F12 || (!menu.keyboardCapture && key.scancode == SDL_SCANCODE_ESCAPE)) {
                backPressed(menuPad);
            } else if (menu.keyboardCapture && key.scancode != SDL_SCANCODE_UNKNOWN) {
                const bool saved = keyboard.bind({menu.column / 2, menu.row}, key.scancode);
                menu.keyboardCapture = false;
                menu.message = saved ? "Mapping saved" : "Mapping active. Could not write settings.";
                keys.fill(false);
                cue(MenuCue::forward);
            }
            menuKeyPresses[key.scancode] = true;
            return;
        }
        if (const auto slot = keyboard.action(key.scancode)) {
            mappedKey(*slot, key);
            return;
        }
        if (!key.down) return;
        if (calibration) {
            if (key.scancode == SDL_SCANCODE_F6 && !key.repeat && !calibration->active && beginCalibration())
                cue(MenuCue::forward);
            return;
        }
        if (controlMenu || launchOptions || filterEditor || quick) {
            if (launchOptions && key.scancode == SDL_SCANCODE_TAB && joined && !key.repeat) menuPad = 1 - menuPad;
            return;
        }
        if (key.scancode == SDL_SCANCODE_F1 && (!play || results || !play->refining())) applyOffset(offset - 5);
        else if (key.scancode == SDL_SCANCODE_F2 && (!play || results || !play->refining())) applyOffset(offset + 5);
        else if (key.scancode == SDL_SCANCODE_F3 && !key.repeat) toggleBackground();
        else if (key.scancode == SDL_SCANCODE_F4 && (!play || results) && !key.repeat) {
            setPadTest(!padScreen);
            cue(padScreen ? MenuCue::forward : MenuCue::back);
        } else if (key.scancode == SDL_SCANCODE_F6 && (!play || results) && !beforeSongSync && !key.repeat) {
            if (beginCalibration()) cue(MenuCue::forward);
        } else if (key.scancode == SDL_SCANCODE_F5 && (!play || results) && !key.repeat) {
            cycleSkin();
        } else if (key.scancode == SDL_SCANCODE_F8 && (!play || results) && !key.repeat) {
            cycleArrowStyle();
        } else if (key.scancode == SDL_SCANCODE_TAB && !key.repeat) {
            menuPad = 1 - menuPad;
        } else if ((key.scancode == SDL_SCANCODE_MINUS || key.scancode == SDL_SCANCODE_EQUALS)
                   && (!play || results) && !beforeSongSync) {
            const int direction = key.scancode == SDL_SCANCODE_MINUS ? -1 : 1;
            if (!play && screen == MenuScreen::browse && browser.depth() == 2 && participating(menuPad))
                adjustLaunchSpeed(menuPad, direction);
            else changeSpeed(direction);
        } else if (key.scancode == SDL_SCANCODE_F10 && !play && !padScreen && screen == MenuScreen::browse
                   && browser.depth() == 2 && !beforeSongSync && !key.repeat) {
            changeStyle();
            confirmed.fill(false);
            syncChartFocus(false);
        } else if (key.scancode == SDL_SCANCODE_F7 && !play && !beforeSongSync && !padScreen && !key.repeat
                   && (screen == MenuScreen::browse || screen == MenuScreen::home || screen == MenuScreen::learning)
                   && participating(menuPad) && !dancerPickers[menuPad]) {
            openDancerPicker(menuPad, screen == MenuScreen::learning ? DancerPickerPurpose::learning : DancerPickerPurpose::change);
            dancerPickers[menuPad]->selected = static_cast<int>(dancerPickers[menuPad]->choices.size());
            beginDancerName(menuPad);
        } else if (padScreen && !key.repeat && (key.scancode == SDL_SCANCODE_1 || key.scancode == SDL_SCANCODE_2)) {
            startStarted = {};
            padDown = {};
            padChord = {};
            menuPadPresses = {};
            pads.begin(key.scancode == SDL_SCANCODE_1 ? 0 : 1);
        } else if (results && screen != MenuScreen::learning && !practicePicker && !beforeSongSync
                   && key.scancode == SDL_SCANCODE_R && !key.repeat) {
            cue(MenuCue::forward);
            launchSong();
        }
    }

    static constexpr SDL_FRect splashStart{width / 2.0f - 220, 523, 440, 92};

    static constexpr SDL_FRect padStatusBox(int pad)
    {
        return {pad == 0 ? 0 : width - padPanelWidth, height - padPanelHeight, padPanelWidth, padPanelHeight};
    }

    void drawSplash(SDL_Renderer* r)
    {
        if (auto* mascot = splashLogo ? splashLogo.get() : logo.get()) {
            constexpr float size = 406;
            const SDL_FRect image{(width - size) / 2, 88, size, size};
            SDL_RenderTexture(r, mascot, nullptr, &image);
        }
        if (!dancerPickers[0] && !dancerPickers[1])
            centeredText(r, width / 2.0f, splashStart.y + splashStart.h / 2, 5, selection, "Hit Start", 12, splashStart.w, true);
        drawJoinPanels(r);
    }

    struct DancerPickerLayout {
        SDL_FRect panel, quick, create;
        int firstSaved{}, visible{}, firstVisible{};
        float savedTop{};

        SDL_FRect savedRow(int row) const { return {panel.x + 24, savedTop + 43 * row, panel.w - 48, 38}; }
    };

    DancerPickerLayout dancerPickerLayout(int pad, const DancerPicker& picker) const
    {
        DancerPickerLayout layout;
        layout.firstSaved = picker.purpose == DancerPickerPurpose::learning ? 0 : 1;
        const int saved = static_cast<int>(picker.choices.size()) - layout.firstSaved;
        layout.visible = std::min(saved, 5);
        layout.firstVisible = std::clamp(picker.selected - layout.firstSaved - layout.visible + 1, 0, saved - layout.visible);
        const float panelHeight = picker.editor ? 410.0f : 164.0f + 72 * layout.firstSaved + 43 * layout.visible;
        // A solo chart uses the center of the screen. Leave all four lanes visible while the idle pad picks.
        const float inset = play ? 16 : 28;
        const float panelWidth = play ? 414 : width / 2.0f - 2 * inset;
        const float x = pad == 0 ? inset : width - inset - panelWidth;
        layout.panel = {x, (height - panelHeight) / 2, panelWidth, panelHeight};
        const auto box = layout.panel;
        layout.quick = {box.x + 24, box.y + 82, box.w - 48, 54};
        layout.savedTop = box.y + 82 + 72 * layout.firstSaved;
        layout.create = {box.x + 24, layout.savedTop + 43 * layout.visible, box.w - 48, 42};
        return layout;
    }

    static SDL_FRect dancerNameInput(SDL_FRect panel)
    {
        return {panel.x + 24, panel.y + 85, panel.w - 48, 52};
    }

    static SDL_FRect dancerNameCell(SDL_FRect panel, int key)
    {
        const float step = (panel.w - 48) / nameColumns;
        return {panel.x + 24 + (key % nameColumns) * step, panel.y + 157 + (key / nameColumns) * 49,
                step - 4, 44};
    }

    static void dancerRow(SDL_Renderer* r, SDL_FRect row, bool selected, std::string_view label,
                          std::string_view subtitle = {})
    {
        fill(r, row.x, row.y, row.w, row.h, selected ? SDL_Color{36, 67, 76, 255} : SDL_Color{17, 37, 55, 255});
        if (selected) outline(r, row.x, row.y, row.w, row.h, selection, 2);
        const float textY = row.y + (subtitle.empty() ? (row.h - 19) / 2 : 7);
        const auto* font = UiFont::forRenderer(r);
        const float size = std::min(1.5f, (row.w - 32) / font->measure(1, label, 33));
        text(r, row.x + 16, textY, size, selected ? selection : ink, label, 33);
        if (!subtitle.empty()) text(r, row.x + 16, row.y + 31, 1.05f, quiet, subtitle);
    }

    void drawDancerName(SDL_Renderer* r, int pad, const DancerNameEditor& editor, SDL_FRect panel) const
    {
        const auto field = dancerNameInput(panel);
        fill(r, field.x, field.y, field.w, field.h, {10, 23, 37, 255});
        outline(r, field.x, field.y, field.w, field.h, nameKeyboardPad == pad ? learningPadColors[pad] : quiet);
        const auto draft = editor.draft.empty() ? std::string("Type a name or use the grid") : editor.draft + "_";
        const float size = std::min(1.8f, (field.w - 26) / font->measure(1, draft, 33));
        text(r, field.x + 13, field.y + (field.h - 13 * size) / 2, size, editor.draft.empty() ? quiet : ink, draft, 33);
        for (int key = 0; key <= nameDone; ++key) {
            const auto box = dancerNameCell(panel, key);
            const bool selected = editor.gridActive && editor.key == key;
            const bool shifted = key == nameShift && editor.shift;
            const auto label = key == nameDone ? "Done" : key == nameDelete ? "Delete" : key == nameSpace ? "Space"
                : key == nameShift ? "Shift" : std::string(1, nameLetter(editor, nameKeys[key]));
            fill(r, box.x, box.y, box.w, box.h, selected || shifted ? SDL_Color{36, 67, 76, 255} : SDL_Color{17, 37, 55, 255});
            if (selected || shifted || editor.key == key)
                outline(r, box.x, box.y, box.w, box.h, selected ? selection : shifted ? aqua : quiet, selected ? 2 : 1);
            centeredText(r, box.x + box.w / 2, box.y + box.h / 2, key >= nameShift ? .93f : 1.5f,
                         selected ? selection : shifted ? aqua : ink, label, 8, box.w - 5, true);
        }
    }

    void drawDancerPicker(SDL_Renderer* r, int pad) const
    {
        const auto& picker = *dancerPickers[pad];
        const auto layout = dancerPickerLayout(pad, picker);
        const auto box = layout.panel;
        const auto tint = learningPadColors[pad];
        if (!play) fill(r, pad * (width / 2.0f), 0, width / 2.0f, height - padPanelHeight, {5, 12, 21, 140});
        fill(r, box.x, box.y, box.w, box.h, {13, 29, 47, 255});
        outline(r, box.x, box.y, box.w, box.h, {65, 105, 132, 255});
        horizontalRule(r, box.x, box.y, box.w, tint, 3);
        text(r, box.x + 24, box.y + 13, 1, tint, pad == 0 ? "LEFT PAD" : "RIGHT PAD");
        text(r, box.x + 24, box.y + 34, 2.6f, ink, picker.editor ? "New Dancer" : "Choose a dancer");
        if (picker.editor) drawDancerName(r, pad, *picker.editor, box);
        else {
            if (layout.firstSaved) {
                dancerRow(r, layout.quick, picker.selected == 0, quickPlayName, "Play without saving scores or settings");
                horizontalRule(r, box.x + 24, layout.quick.y + layout.quick.h + 8, box.w - 48, {52, 80, 100, 255});
            }
            for (int row = 0; row < layout.visible; ++row) {
                const int choice = layout.firstSaved + layout.firstVisible + row;
                dancerRow(r, layout.savedRow(row), picker.selected == choice, picker.choices[choice]);
            }
            const int saved = static_cast<int>(picker.choices.size()) - layout.firstSaved;
            if (saved > layout.visible) {
                const float track = layout.visible * 43.0f - 5;
                const float thumb = track * layout.visible / saved;
                const float y = layout.savedTop + (track - thumb) * layout.firstVisible / (saved - layout.visible);
                fill(r, box.x + box.w - 15, layout.savedTop, 3, track, {30, 54, 75, 255});
                fill(r, box.x + box.w - 15, y, 3, thumb, quiet);
            }
            dancerRow(r, layout.create, picker.selected == static_cast<int>(picker.choices.size()), "+ New Dancer");
        }
        const auto footer = picker.editor ? "Shift changes the next letter’s case · Select Back"
            : picker.purpose == DancerPickerPurpose::learning ? "Choose a saved dancer for Learning · Select Back"
            : "Arrows Move · Start Choose · Select Back";
        const std::string_view guidance = picker.notice.empty() ? footer : std::string_view(picker.notice);
        const float footerSize = std::min(1.12f, (box.w - 48) / font->measure(1, guidance, 70));
        text(r, box.x + 24, box.y + box.h - 27, footerSize, picker.notice.empty() ? quiet : coral, guidance, 70);
    }

    bool dancerClick(float windowX, float windowY)
    {
        SDL_FPoint point{};
        if (!SDL_RenderCoordinatesFromWindow(renderer.get(), windowX, windowY, &point.x, &point.y)) return false;
        if (screen == MenuScreen::splash && !dancerPickers[0] && !dancerPickers[1]
            && SDL_PointInRectFloat(&point, &splashStart)) {
            openDancerPicker(primaryPad, DancerPickerPurpose::join);
            return true;
        }
        const int pad = point.x >= width / 2.0f ? 1 : 0;
        if (auto& picker = dancerPickers[pad]) {
            const auto layout = dancerPickerLayout(pad, *picker);
            if (picker->editor) {
                const auto input = dancerNameInput(layout.panel);
                if (SDL_PointInRectFloat(&point, &input)) focusDancerName(pad);
                for (int key = 0; key <= nameDone; ++key) {
                    const auto box = dancerNameCell(layout.panel, key);
                    if (!SDL_PointInRectFloat(&point, &box)) continue;
                    focusDancerName(pad);
                    picker->editor->key = key;
                    dancerNameStart(pad);
                    break;
                }
            } else {
                int choice = -1;
                if (layout.firstSaved && SDL_PointInRectFloat(&point, &layout.quick)) choice = 0;
                for (int row = 0; row < layout.visible; ++row) {
                    const auto box = layout.savedRow(row);
                    if (SDL_PointInRectFloat(&point, &box)) choice = layout.firstSaved + layout.firstVisible + row;
                }
                if (SDL_PointInRectFloat(&point, &layout.create)) choice = static_cast<int>(picker->choices.size());
                if (choice >= 0) {
                    picker->selected = choice;
                    chooseDancer(pad);
                }
            }
            return true;
        }
        if (!canOpenJoinPicker(pad)) return false;
        const auto status = padStatusBox(pad);
        if (SDL_PointInRectFloat(&point, &status)) {
            openDancerPicker(pad, DancerPickerPurpose::join);
            return true;
        }
        return false;
    }

    static void header(SDL_Renderer* r, const char* title, float titleX = 64, float titleY = 45)
    {
        text(r, titleX, titleY, 5, ink, title);
        horizontalRule(r, 64, 109, 1152, {45, 76, 86, 255});
    }

    void drawCalibration(SDL_Renderer* r)
    {
        header(r, "Audio sync");
        const auto& run = *calibration;
        if (!run.active) {
            fill(r, 64, 230, 1152, 284, {16, 34, 47, 255});
            text(r, 94, 269, 2, quiet, "AUDIO OFFSET");
            text(r, 92, 305, 7, run.estimate ? lime : ink, signedMs(offset));
            text(r, 94, 386, 2, run.estimate ? ink : coral, run.status);
            if (run.estimate) {
                text(r, 94, 437, 1, quiet, number(run.estimate->taps) + " consistent taps / "
                    + number(run.estimate->deviationMs) + " ms typical deviation");
            }
            return;
        }

        constexpr auto period = TapCalibration::beatPeriod;
        constexpr auto measuredStart = TapCalibration::countInBeats * period;
        text(r, 64, 141, 2, ink, "Step LEFT, RIGHT, LEFT, RIGHT on the clicks.");
        text(r, 64, 171, 1, quiet, "Follow the sound. Stay on the same pad or keyboard throughout.");

        const auto preview = run.time - offset * 1000LL;
        const int next = static_cast<int>(std::clamp<Microseconds>(preview / period, 0, TapCalibration::totalBeats));
        constexpr float target = 298;
        const auto laneCenter = [](int lane) { return lane == 0 ? 575.0f : 705.0f; };
        fill(r, 496, 251, 288, 359, {16, 34, 47, 255});
        horizontalRule(r, 496, target, 288, {54, 81, 93, 255});
        for (int lane : {0, 3}) {
            const bool recent = run.lastLane == lane && run.time - run.lastTap < 145'000;
            arrows->receptor(currentPlayer().style, laneCenter(lane), target, 1.02f, lane,
                             recent ? lime : quiet, recent, preview / static_cast<double>(period),
                             recent ? run.time - run.lastTap : -1);
        }
        for (int beat = next; beat < std::min(next + 4, TapCalibration::totalBeats); ++beat) {
            const auto lane = TapCalibration::laneForBeat(beat);
            const float y = target + 198 * (beat * period - preview) / 1'000'000.0f;
            if (y <= target || y > 577) continue;
            const Note note{0, 0, lane, beat % 2 ? Subdivision::eighth : Subdivision::quarter};
            arrows->draw(currentPlayer().style, laneCenter(lane), y, 0.94f, lane,
                         beat < TapCalibration::countInBeats ? quiet : noteColor(currentPlayer().palette, note));
        }
        const int taps = run.taps.count();
        text(r, 64, 333, 2, run.time < measuredStart ? quiet : lime,
             run.time < measuredStart ? "Listen to the count-in" :
             number(taps) + " / " + number(TapCalibration::measuredBeats) + " taps");
        fill(r, 64, 371, 320, 6, {45, 76, 86, 255});
        if (taps) fill(r, 64, 371, 320.0f * taps / TapCalibration::measuredBeats, 6, lime);
        text(r, 64, 396, 1, quiet, "PASS 1 / 120 BPM");
    }

    static void panel(SDL_Renderer* r, float x, float y, float w, float h, bool selected)
    {
        fill(r, x, y, w, h, selected ? SDL_Color{28, 61, 69, 255} : SDL_Color{16, 34, 47, 255});
        if (selected) fill(r, x, y, 4, h, lime);
    }

    void drawHome(SDL_Renderer* r)
    {
        const bool home = screen == MenuScreen::home;
        if (home) {
            constexpr float titleY = 36;
            header(r, appName, 136, titleY);
            const float centerY = titleY + font->inkCenter(5, appName, 100);
            if (logo) {
                const SDL_FRect badge{54, centerY - 37, 74, 74};
                SDL_RenderTexture(r, logo.get(), nullptr, &badge);
            } else {
                arrows->tap(arrows->defaultStyle(), Noteskin::rhythm, Note{0, 0, 2, Subdivision::quarter},
                            89, centerY, .76f, arrows->previewBeat());
            }
        } else {
            header(r, "Settings");
        }
        constexpr std::array homeLabels{"Arcade", "Practice", "Learning", "Settings", "Quit"};
        const std::array<std::string, 6> settingsLabels{"Audio calibration", "Song Sync", "Audio offset   " + signedMs(offset),
            background ? "Motion backgrounds   On" : "Motion backgrounds   Off", "Controls", "Pad test"};
        const int rowCount = home ? homeLabels.size() : settingsLabels.size();
        const int selectedRow = home ? homeRow : static_cast<int>(settingsRow);
        constexpr float firstRow = 167;
        const float step = home ? 91 : 72;
        const float rowHeight = home ? 75 : 64;
        for (int i = 0; i < rowCount; ++i)
            panel(r, 64, firstRow + i * step, 620, rowHeight, false);
        const double active = (home ? homeFocus : settingsFocus).position(menuFrame);
        movingHighlight(r, 64, firstRow + step * static_cast<float>(active), 620, rowHeight);
        for (int i = 0; i < rowCount; ++i) {
            const float y = firstRow + i * step;
            const std::string_view label = home ? std::string_view{homeLabels[i]} : settingsLabels[i];
            text(r, 87, y + (rowHeight - 43) / 2 + 1, 3, i == selectedRow ? selection : ink, label, 25);
        }
        if (home && homeRow <= learningRow) {
            constexpr float x = 714;
            const float y = firstRow + step * static_cast<float>(active);
            if (homeRow == arcadeRow) {
                text(r, x, y + 7, 1.35f, ink, "Immediate fail at zero life");
                text(r, x, y + 29, 1.16f, quiet, "In Versus, play on until both gauges are empty.");
                text(r, x, y + 49, 1.16f, quiet, "Timing guides off.");
            } else if (homeRow == practiceRow) {
                text(r, x, y + 7, 1.35f, ink, "Fail at the end");
                text(r, x, y + 29, 1.16f, quiet, "Life can recover after zero. The result is F.");
                text(r, x, y + 49, 1.16f, quiet, "Timeline, stall countdowns, and BPM cues.");
            } else {
                text(r, x, y + 7, 1.35f, ink, "Play focused lessons and unlock new skills");
                text(r, x, y + 32, 1.16f, quiet, "One or two saved dancers.");
            }
        } else if (!home && settingsRow == SettingRow::songSync) {
            const float y = firstRow + step * static_cast<float>(active);
            text(r, 714, y + 15, 1.35f, ink, "Play a song to calibrate audio");
            text(r, 714, y + 40, 1.16f, quiet, "Uses the first 30 seconds of the chart.");
        }
        if (!message.empty()) text(r, 64, 604, 1, coral, message);
        if (home) drawJoinPanels(r);
    }

    static std::string_view lessonMark(const Lesson& entry, LessonResult result)
    {
        if (entry.goal != LessonGoal::grade) return "TRY";
        Result score;
        score.arcadeScore = result.score;
        return score.grade();
    }

    bool lessonAvailable(const Lesson& entry) const
    {
        return entry.bpm > 0 || lessonRecordings[static_cast<int>(entry.skill)].has_value();
    }

    float lessonColumnX(int column) const
    {
        const auto maximum = std::max(0, static_cast<int>(learningColumns.size()) - visibleLessonColumns);
        const auto first = std::clamp(learningColumnScroll.position(menuFrame), 0.0, static_cast<double>(maximum));
        return lessonCards.x + static_cast<float>(column - first) * lessonColumnPitch;
    }

    SDL_FRect lessonColumnGate(int column) const
    {
        return {lessonColumnX(column), lessonCards.y + 3, lessonCardWidth, lessonCards.h - 13};
    }

    SDL_FRect lessonCell(const Lesson& entry) const
    {
        const int rows = lessonRowsInColumn(entry.column);
        const auto maximum = std::max(0, rows - visibleLessonRows);
        const auto first = std::clamp(learningRowScroll[entry.column].position(menuFrame), 0.0,
                                      static_cast<double>(maximum));
        const float pitch = std::min(lessonRowPitch, lessonCards.h / std::min(rows, visibleLessonRows));
        return {lessonColumnX(entry.column), lessonCards.y + 3 + static_cast<float>(entry.row - first) * pitch,
                lessonCardWidth, std::min(lessonCardHeight, pitch - 10)};
    }

    static void drawLessonLock(SDL_Renderer* r, float x, float y)
    {
        constexpr int segments = 12;
        constexpr SDL_FColor color{selection.r / 255.0f, selection.g / 255.0f, selection.b / 255.0f, 1};
        std::array<SDL_Vertex, (segments + 1) * 2> shackle{};
        std::array<int, segments * 6> indices{};
        for (int i = 0; i <= segments; ++i) {
            const float angle = -std::numbers::pi_v<float> * i / segments;
            const float dx = std::cos(angle), dy = std::sin(angle);
            shackle[i * 2] = {{x + 6.5f * dx, y - 5 + 6.5f * dy}, color, {}};
            shackle[i * 2 + 1] = {{x + 4.2f * dx, y - 5 + 4.2f * dy}, color, {}};
            if (i == segments) break;
            const int v = i * 2;
            const std::array face{v, v + 1, v + 2, v + 2, v + 1, v + 3};
            std::ranges::copy(face, indices.begin() + i * 6);
        }
        SDL_RenderGeometry(r, nullptr, shackle.data(), static_cast<int>(shackle.size()), indices.data(),
                           static_cast<int>(indices.size()));
        fill(r, x - 6.5f, y - 5, 2.3f, 4, selection);
        fill(r, x + 4.2f, y - 5, 2.3f, 4, selection);
        outline(r, x - 9, y - 2, 18, 13, selection, 2);
        fill(r, x - 1, y + 3, 2, 4, selection);
    }

    static void drawLessonCheck(SDL_Renderer* r, float x, float y, float size)
    {
        constexpr std::array<SDL_FPoint, 6> points{{
            {-.52f, .02f}, {-.34f, -.16f}, {-.14f, .04f}, {.38f, -.49f}, {.56f, -.31f}, {-.14f, .41f},
        }};
        constexpr std::array indices{0, 1, 2, 0, 2, 5, 2, 3, 4, 2, 4, 5};
        constexpr SDL_FColor color{readyGreen.r / 255.0f, readyGreen.g / 255.0f, readyGreen.b / 255.0f, 1};
        std::array<SDL_Vertex, points.size()> vertices{};
        for (std::size_t i = 0; i < points.size(); ++i)
            vertices[i] = {{x + points[i].x * size, y + points[i].y * size}, color, {}};
        SDL_RenderGeometry(r, nullptr, vertices.data(), static_cast<int>(vertices.size()), indices.data(),
                           static_cast<int>(indices.size()));
    }

    void drawLessonScrollButton(SDL_Renderer* r, int direction) const
    {
        if (!lessonWindowCanMove(direction)) return;
        const auto box = lessonScrollButton(direction);
        fill(r, box.x, box.y, box.w, box.h, {16, 34, 49, 255});
        outline(r, box.x, box.y, box.w, box.h, {65, 96, 110, 255});
        const float x = box.x + box.w / 2, y = box.y + box.h / 2;
        SDL_SetRenderDrawColor(r, ink.r, ink.g, ink.b, ink.a);
        for (int offset = -1; offset <= 1; ++offset) {
            const std::array<SDL_FPoint, 3> points{{
                {x - direction * 4 + offset, y - 9}, {x + direction * 5 + offset, y},
                {x - direction * 4 + offset, y + 9},
            }};
            SDL_RenderLines(r, points.data(), static_cast<int>(points.size()));
        }
    }

    void drawLessonColumnGate(SDL_Renderer* r, int column, bool focused) const
    {
        const auto box = lessonColumnGate(column);
        if (!SDL_HasRectIntersectionFloat(&box, &lessonCards)) return;
        const auto border = focused ? selection : SDL_Color{53, 83, 99, 255};
        const float center = box.x + box.w / 2;
        fill(r, box.x, box.y, box.w, box.h, focused ? SDL_Color{29, 55, 65, 255} : SDL_Color{15, 31, 46, 255});
        outline(r, box.x, box.y, box.w, box.h, border, focused ? 2 : 1);
        drawLessonLock(r, center, box.y + 47);
        centeredText(r, center, box.y + 76, 1.65f, focused ? selection : ink, "Locked", 12, box.w, true);
        horizontalRule(r, box.x + 36, box.y + 102, box.w - 72, border);
        for (const auto& entry : lessons()) {
            if (entry.column == column)
                centeredText(r, center, box.y + 137 + entry.row * 42, 1.38f, quiet, entry.title, 30, box.w - 40, true);
        }
    }

    void drawLessonCard(SDL_Renderer* r, const Lesson& entry) const
    {
        const auto box = lessonCell(entry);
        if (!SDL_HasRectIntersectionFloat(&box, &lessonCards)) return;
        const bool focused = entry.skill == learningFocus;
        const bool available = lessonAvailable(entry);
        const bool hasRecording = lessonRecordings[static_cast<int>(entry.skill)].has_value();
        const auto titleColor = focused ? selection : available ? ink : quiet;
        fill(r, box.x, box.y, box.w, box.h, focused ? SDL_Color{29, 55, 65, 255} : SDL_Color{15, 31, 46, 255});
        outline(r, box.x, box.y, box.w, box.h, focused ? selection : SDL_Color{53, 83, 99, 255}, focused ? 2 : 1);
        centeredText(r, box.x + box.w / 2, box.y + 15, 1.62f, titleColor, entry.title, 30, 179);
        const auto state = !available ? "Add song" : entry.showsLiveTiming() ? "Timing drill"
            : hasRecording ? "Song excerpt" : "Beat drill";
        centeredText(r, box.x + box.w / 2, box.y + 46, 1.05f, quiet, state, 30, 179);
        for (int pad = 0; pad < 2; ++pad) {
            if (!participating(pad) || !players[pad].hasNamedProfile()) continue;
            const auto found = lessonProgress[pad].find(entry.id);
            const bool attempted = found != lessonProgress[pad].end();
            const auto value = attempted ? found->second : LessonResult{};
            const float x = pad ? box.x + box.w - 62 : box.x + 12;
            const float y = box.y + (box.h - 36) / 2;
            const auto tint = value.passed ? readyGreen : quiet;
            fill(r, x, y, 50, 36, {10, 23, 37, 255});
            if (value.passed) outline(r, x, y, 50, 36,
                entry.goal == LessonGoal::grade && value.score >= lessonMasteryScore ? selection : tint);
            if (entry.goal != LessonGoal::grade && value.passed) drawLessonCheck(r, x + 25, y + 18, 20);
            else centeredText(r, x + 25, y + 18, 1.13f, tint, attempted ? lessonMark(entry, value) : "–", 8, 44, true);
        }
    }

    void drawLearningColumns(SDL_Renderer* r) const
    {
        const int selected = lesson(learningFocus).column;
        {
            const ClipRect clip(r, lessonColumnHeaders);
            for (int column = 0; column < static_cast<int>(learningColumns.size()); ++column) {
                const float x = lessonColumnX(column);
                const bool focused = column == selected;
                text(r, x + 2, 148, 1.8f, focused ? selection : ink, learningColumns[column].title);
                horizontalRule(r, x, 179, lessonCardWidth, focused ? selection : SDL_Color{52, 79, 91, 255});
            }
        }
        {
            const ClipRect clip(r, lessonCards);
            std::array<bool, learningColumns.size()> open{};
            for (int column = 0; column < static_cast<int>(open.size()); ++column) {
                open[column] = learningColumnOpen(column);
                if (!open[column]) drawLessonColumnGate(r, column, column == selected);
            }
            for (const auto& entry : lessons())
                if (open[entry.column]) drawLessonCard(r, entry);
        }
        drawLessonScrollButton(r, -1);
        drawLessonScrollButton(r, 1);
    }

    void drawLearning(SDL_Renderer* r)
    {
        header(r, "Learning");
        text(r, 62, 114, 1.3f, quiet, "Clear every lesson in a column to open the next one.");
        for (int pad = 0; pad < 2; ++pad) {
            const auto box = lessonProfileCard(pad);
            const auto color = learningPadColors[pad];
            const bool active = participating(pad) && players[pad].hasNamedProfile();
            fill(r, box.x, box.y, box.w, box.h, {16, 33, 49, 255});
            if (active) fill(r, box.x, box.y, 3, box.h, color);
            const auto cleared = std::ranges::count_if(lessons(), [&](const Lesson& entry) {
                return lessonPassed(lessonProgress[pad], entry.skill);
            });
            text(r, box.x + 13, box.y + 10, 1.05f, color,
                 std::string(pad ? "RIGHT PAD" : "LEFT PAD") + (confirmed[pad] ? "   READY" : ""));
            centeredText(r, box.x + box.w / 2, box.y + 35, 1.35f, active ? ink : quiet,
                         active ? players[pad].name + "   " + number(cleared) + "/" + number(lessonCount)
                                : participating(pad) ? "Choose a dancer" : "Press Start to join",
                         55, box.w - 22);
        }
        drawLearningColumns(r);
        const auto& selected = lesson(learningFocus);
        const int column = selected.column;
        const bool open = learningColumnOpen(column);
        fill(r, 60, 576, 1160, 103, {16, 34, 49, 255});
        fill(r, 60, 576, 3, 103, selection);
        if (open) {
            text(r, 77, 585, 1.55f, selection, selected.title);
            const auto goal = selected.goal == LessonGoal::panels ? "Hit all four panels"
                : selected.goal == LessonGoal::holds ? "Finish all holds and hit every tap" : "B or higher";
            auto instruction = selected.instruction;
            std::string source;
            if (const auto& recording = lessonRecordings[static_cast<int>(selected.skill)]) {
                const auto& song = *recording->song;
                source = song.title + " · " + (recording->bundled ? song.artist
                    : "Singles " + std::string(selected.source.displayDifficulty()));
                if (!recording->bundled && !selected.source.instruction.empty())
                    instruction = selected.source.instruction;
            } else if (selected.bpm > 0) {
                source = number(selected.bpm) + " BPM";
            } else {
                source = std::string(selected.source.title) + " · Singles " + std::string(selected.source.displayDifficulty());
            }
            text(r, 77, 609, 1.2f, ink, instruction);
            text(r, 77, 634, 1.05f, quiet, std::string(goal) + "   ·   " + source);
        } else {
            text(r, 77, 585, 1.55f, selection, learningColumns[column].title);
            text(r, 77, 609, 1.2f, ink, "Clear every lesson in " + std::string(learningColumns[column - 1].title)
                 + " to open this column.");
            std::string hint = "Press Start to ask the dojo to open this column.";
            if (joined) {
                const bool leftOpen = learningColumnOpenFor(column, 0);
                const bool rightOpen = learningColumnOpenFor(column, 1);
                hint = leftOpen || rightOpen ? players[leftOpen ? 1 : 0].name + " can press Start to ask the dojo."
                    : "Each dancer can press Start to ask the dojo.";
            }
            text(r, 77, 634, 1.05f, quiet, hint);
        }
        if (message.empty()) {
            text(r, 61, 691, 1.04f, quiet,
                 open ? "Left / Right Columns   ·   Up / Down Lessons   ·   Start Play or ready up   ·   Hold Start Arrow speed   ·   Select Back   ·   Hold Select Dancer"
                    : "Left / Right Browse   ·   Start Open column   ·   Select Back   ·   Hold Select Change dancer", 160);
        } else text(r, 61, 691, 1.1f, coral, message);
    }

    void drawColumnUnlockPrompt(SDL_Renderer* r) const
    {
        const auto& prompt = *columnUnlockPrompt;
        const auto& column = learningColumns[prompt.column];
        constexpr SDL_FRect box{300, 213, 680, 264};
        fill(r, 0, 0, width, height, {5, 12, 21, 211});
        fill(r, box.x, box.y, box.w, box.h, {17, 37, 55, 255});
        outline(r, box.x, box.y, box.w, box.h, {83, 125, 143, 255});
        const auto title = std::string(column.title) + (joined ? "   ·   " + players[prompt.pad].name : "");
        centeredText(r, width / 2, 228, 1.35f, learningPadColors[prompt.pad], title, 66, box.w - 48);
        centeredText(r, width / 2, 260, 1.65f, ink, prompt.confirming
            ? "Dancing Ninja will allow you to pass" : "Dancing Ninja stands in your way");
        centeredText(r, width / 2, 287, 1.65f, ink, prompt.confirming
            ? "if you are sure you are ready." : "and glares disapprovingly at you.");
        const std::array labels{"Never Mind", prompt.confirming ? "I'm Ready" : "I'm from another dojo"};
        for (int row = 0; row < static_cast<int>(labels.size()); ++row) {
            const auto button = columnUnlockButton(row);
            const bool selected = row == prompt.row;
            panel(r, button.x, button.y, button.w, button.h, selected);
            outline(r, button.x, button.y, button.w, button.h,
                    selected ? selection : SDL_Color{65, 96, 110, 255}, selected ? 2 : 1);
            centeredText(r, width / 2, button.y + button.h / 2, 1.62f, selected ? selection : ink, labels[row],
                         40, button.w - 24, true);
        }
    }

    void drawLessonResults(SDL_Renderer* r)
    {
        const auto& entry = lesson(learningFocus);
        const bool rehearsal = play->audio.rate() != normalTempo;
        header(r, rehearsal ? "Lesson rehearsal" : "Lesson results");
        text(r, 64, 112, 1.5f, selection, entry.title);
        const float cardWidth = play->count() == 2 ? 548 : 640;
        for (int index = 0; index < play->count(); ++index) {
            const auto& track = play->track(index);
            const int pad = track.pad;
            const float x = play->count() == 2 ? 70 + 590 * index : (width - cardWidth) / 2;
            const float center = x + cardWidth / 2;
            const auto tint = learningPadColors[pad];
            const auto attempt = lessonAttempts[pad];
            const auto& judge = track.judge;
            const auto& score = judge.result();
            fill(r, x, 170, cardWidth, 372, {16, 34, 49, 255});
            fill(r, x, 170, cardWidth, 3, tint);
            centeredText(r, center, 194, 1.55f, tint, track.options.name, 32, cardWidth - 32);
            if (entry.goal != LessonGoal::grade && attempt.passed) drawLessonCheck(r, center, 275, 64);
            else {
                const auto mark = entry.goal == LessonGoal::grade ? lessonMark(entry, attempt) : "TRY AGAIN";
                centeredText(r, center, 245, 4.6f, attempt.passed ? readyGreen : ink, mark, 16, cardWidth - 32);
            }
            std::string state = attempt.passed ? "Lesson cleared" : entry.goal == LessonGoal::grade ? "Earn B or higher" : "Goal incomplete";
            if (entry.goal == LessonGoal::grade && attempt.score >= lessonMasteryScore) state = "Mastered";
            if (rehearsal) state = "Rehearsal at 70% · Progress saves at full tempo";
            else if (lessonBest[pad]) state += "   ·   New best";
            centeredText(r, center, 319, 1.18f, quiet, state, 65, cardWidth - 32);
            const auto taps = std::to_string(score.hits) + "/" + std::to_string(track.chart.notes.size()) + " arrows hit";
            const auto holds = "   ·   " + number(score.holds) + " holds complete";
            centeredText(r, center, 348, 1.14f, ink, score.holds || score.dropped ? taps + holds : taps, 65, cardWidth - 32);
            drawTimingHistogram<39>(r, judge.taps() | std::views::transform(&JudgedTap::error), x + 32, 386, cardWidth - 64);
        }
        for (int index = 0; index < static_cast<int>(lessonReviewLabels.size()); ++index) {
            const auto box = lessonResultButton(index);
            panel(r, box.x, box.y, box.w, box.h, index == reviewAction);
            if (index == reviewAction) outline(r, box.x, box.y, box.w, box.h, selection, 2);
            centeredText(r, box.x + box.w / 2, box.y + box.h / 2, 1.44f, index == reviewAction ? selection : ink,
                         lessonReviewLabels[index], 32, box.w - 18, true);
        }
        if (message.empty()) centeredText(r, width / 2, 661, 1.05f, quiet, "Hold Start to adjust arrow speed.");
        else centeredText(r, width / 2, 661, 1.05f, coral, message);
    }

    void learningClick(float windowX, float windowY)
    {
        SDL_FPoint point{};
        if (!SDL_RenderCoordinatesFromWindow(renderer.get(), windowX, windowY, &point.x, &point.y)) return;
        if (columnUnlockPrompt) {
            for (int row = 0; row < 2; ++row) {
                const auto button = columnUnlockButton(row);
                if (!SDL_PointInRectFloat(&point, &button)) continue;
                columnUnlockPrompt->row = row;
                activateColumnUnlockPrompt(columnUnlockPrompt->pad);
                return;
            }
        } else if (results) {
            for (int row = 0; row < static_cast<int>(lessonReviewLabels.size()); ++row) {
                const auto box = lessonResultButton(row);
                if (!SDL_PointInRectFloat(&point, &box)) continue;
                reviewAction = row;
                startPressed(primaryPad);
                return;
            }
        } else {
            for (int pad = 0; pad < 2; ++pad) {
                const auto box = lessonProfileCard(pad);
                if (!SDL_PointInRectFloat(&point, &box)) continue;
                openDancerPicker(pad, DancerPickerPurpose::learning);
                return;
            }
            for (const int direction : {-1, 1}) {
                const auto button = lessonScrollButton(direction);
                if (SDL_PointInRectFloat(&point, &button)) {
                    advanceLessonWindow(direction);
                    return;
                }
            }
            for (int column = 0; column < static_cast<int>(learningColumns.size()); ++column) {
                const bool open = learningColumnOpen(column);
                const SDL_FRect header{lessonColumnX(column), lessonColumnHeaders.y, lessonCardWidth, lessonColumnHeaders.h};
                const auto gate = lessonColumnGate(column);
                const bool headerHit = SDL_PointInRectFloat(&point, &lessonColumnHeaders)
                    && SDL_PointInRectFloat(&point, &header);
                const bool gateHit = !open && SDL_PointInRectFloat(&point, &lessonCards)
                    && SDL_PointInRectFloat(&point, &gate);
                if (!headerHit && !gateHit) continue;
                if (!open && lesson(learningFocus).column == column) {
                    const int pad = learningColumnOpenFor(column, primaryPad) ? 1 - primaryPad : primaryPad;
                    startPressed(pad);
                } else {
                    focusLearningColumn(column, 0);
                }
                return;
            }
            if (!SDL_PointInRectFloat(&point, &lessonCards)) return;
            for (const auto& entry : lessons()) {
                const auto box = lessonCell(entry);
                if (!SDL_PointInRectFloat(&point, &box)) continue;
                if (entry.skill == learningFocus) startPressed(primaryPad);
                else focusLearningLesson(entry.skill);
                return;
            }
        }
    }

    struct RibbonLabel {
        std::string title, subtitle, bpm, duration;
        bool favorite{};
    };

    enum class RibbonKind { choice, group, song };

    struct RibbonMotion {
        double position;
        int selected;
        float focus;
        float neighbors{1}, opacity{1};
        bool wrap{true}, liftSelection{};
    };


    static std::string bpmLabel(const Song& song)
    {
        const auto display = [](double bpm) {
            std::ostringstream out;
            out.imbue(std::locale::classic());
            out << std::fixed << std::setprecision(0) << std::round(bpm);
            return out.str();
        };
        const auto [lowest, highest] = song.bpmRange;
        if (!lowest) return {};
        if (!noticeableTempoChange(lowest, highest)) return display(highest) + " BPM";
        return display(lowest) + "-" + display(highest) + " BPM";
    }

    template <typename Label>
    void drawRibbon(SDL_Renderer* r, RibbonKind kind, std::size_t count, float y, float rowHeight,
                    RibbonMotion motion, Label label)
    {
        if (!count) return;
        const bool songs = kind == RibbonKind::song;
        const float left = songs ? 46 : 269;
        const float span = songs ? 1188 : 932;
        const float middle = left + span / 2;
        const float stride = songs ? 242 : 172;
        const float frontWidth = stride - 8;
        const float frontHeight = rowHeight - 10;
        const float expansion = std::clamp((rowHeight - 34) / 34, 0.0f, 1.0f);
        const auto selected = static_cast<std::size_t>(motion.selected);
        const double position = motion.position;
        const float radius = std::clamp(count / 2.0f, 1.25f, 2.65f);
        const int first = static_cast<int>(std::ceil(position - radius));
        const int last = static_cast<int>(std::floor(position + radius));
        const ClipRect clip(r, {left, y, span, rowHeight});
        for (int slot = first; slot <= last; ++slot) {
            if (count == 1 && slot != 0) continue;
            if (!motion.wrap && (slot < 0 || slot >= static_cast<int>(count))) continue;
            const auto index = static_cast<std::size_t>(wrappedOption(slot, static_cast<int>(count)));
            if (motion.liftSelection && index == selected) continue;
            const float distance = static_cast<float>(slot - position);
            const float depth = std::clamp(std::abs(distance) / 2.6f, 0.0f, 1.0f);
            const float opacity = std::clamp((radius - std::abs(distance)) * 2, 0.0f, 1.0f)
                * (index == selected ? 1.0f : motion.neighbors) * motion.opacity;
            if (!opacity) continue;
            const auto fade = [&](SDL_Color color) {
                color.a = static_cast<Uint8>(color.a * opacity);
                return color;
            };
            const float w = frontWidth - 28 * depth;
            const float h = frontHeight - (songs ? 23 : 8) * depth * expansion;
            const float cx = middle + distance * stride;
            const float x = cx - w / 2;
            const float top = y + (rowHeight - h) / 2;
            const auto [title, subtitle, bpm, duration, favorite] = label(index);
            fill(r, x, top, w, h, fade({15, 31, 49, 255}));
            outline(r, x, top, w, h, fade({49, 78, 106, 255}));
            const float mid = top + h / 2;
            if (songs) {
                const bool detail = !subtitle.empty() && h >= 65;
                const float size = 1.18f + expansion * .62f - .18f * depth;
                if (favorite) heartIcon(r, x + w - 13, top + 12, 7, fade(favoriteRed));
                centeredText(r, cx, mid - 7 * size - (detail ? 10 : 5), size,
                             fade(index == selected ? ink : quiet), title, 25, w - (favorite ? 42 : 14));
                if (detail) centeredText(r, cx, mid + 9, 1, fade(quiet), subtitle, 25, w - 14);
            } else {
                const bool detail = !subtitle.empty() && h >= 40;
                const float size = 1.3f + expansion * .28f - .12f * depth;
                centeredText(r, cx, mid - (detail ? 5 : 0), size,
                             fade(index == selected || detail ? ink : quiet), title, 22, w - 14, true);
                if (detail) centeredText(r, cx, mid + 13, .86f, fade(quiet), subtitle, 25, w - 14, true);
            }
            constexpr float metaSize = .87f, metaInset = 8;
            const float metaTop = top + h - 14;
            if (!duration.empty()) text(r, x + metaInset, metaTop, metaSize, fade(quiet), duration);
            if (!bpm.empty()) {
                if (const auto* font = UiFont::forRenderer(r)) {
                    const float right = x + w - metaInset;
                    text(r, right - font->measure(metaSize, bpm, bpm.size()), metaTop, metaSize, fade(quiet), bpm);
                }
            }
        }
        const auto highlightAlpha = static_cast<Uint8>(255 * motion.focus * motion.opacity);
        if (!motion.liftSelection) {
            outline(r, middle - frontWidth / 2, y + 5, frontWidth, frontHeight,
                    {83, 123, 153, static_cast<Uint8>(255 * motion.opacity)});
            if (highlightAlpha) {
                outline(r, middle - frontWidth / 2, y + 5, frontWidth, frontHeight,
                        {selection.r, selection.g, selection.b, highlightAlpha}, 2);
            }
        }
        if (highlightAlpha && count > 1) {
            SDL_SetRenderDrawColor(r, selection.r, selection.g, selection.b, highlightAlpha);
            const float mid = y + rowHeight / 2;
            for (int direction : {-1, 1}) {
                if (!motion.wrap && (motion.selected + direction < 0
                    || motion.selected + direction >= static_cast<int>(count))) continue;
                const float tip = middle + direction * (span / 2 - 6);
                SDL_RenderLine(r, tip - direction * 7, mid - 6, tip, mid);
                SDL_RenderLine(r, tip, mid, tip - direction * 7, mid + 6);
            }
        }
    }

    void drawJoinPanels(SDL_Renderer* r, const Play* playing = nullptr)
    {
        const auto* font = UiFont::forRenderer(r);
        for (int pad = 0; pad < 2; ++pad) {
            const auto [x, y, cardWidth, cardHeight] = padStatusBox(pad);
            const auto* profile = playing ? playing->optionsOnPad(pad) : participating(pad) ? &players[pad] : nullptr;
            if (!profile && beforeSongSync) continue;
            fill(r, x, y, cardWidth, cardHeight, {13, 26, 42, 255});
            outline(r, x, y, cardWidth, cardHeight, {37, 61, 85, 255});
            if (!font) continue;
            const std::string_view role = pad == 0 ? "LEFT PAD" : "RIGHT PAD";
            const std::string status = dancerPickers[pad] ? "Choosing a dancer" : profile ? displayName(*profile)
                : !playing ? "Start to join" : playing->canJoin(pad) ? "Start to join in" : "";
            const auto railText = [&](float inset, float size, SDL_Color color, std::string_view label, std::size_t limit) {
                const float available = cardWidth - inset - 8;
                const float natural = font->measure(size, label, limit);
                if (natural > available) size *= available / natural;
                const float origin = pad == 0 ? x + inset
                    : x + cardWidth - inset - std::min(natural, available);
                font->draw(origin, y + 4, size, color, label, limit);
            };
            railText(9, 1, quiet, role, 12);
            railText(89, 1.05f, profile ? ink : quiet, status, 19);
        }
    }

    float drawSongArtwork(SDL_Renderer* r)
    {
        constexpr float bottom = height - padPanelHeight - 12;
        constexpr float maxHeight = 120;
        if (auto* artwork = songPreview.artwork()) {
            const float scale = std::min(370.0f / artwork->w, maxHeight / artwork->h);
            const float w = artwork->w * scale, h = artwork->h * scale;
            const float x = (width - w) / 2, y = bottom - h;
            const PixelGrid grid(r);
            const auto image = grid.rect(grid.bounds(x, y, w, h));
            SDL_RenderTexture(r, artwork, nullptr, &image);
            outline(r, x - 2, y - 2, w + 4, h + 4, {71, 108, 141, 255});
            return y - 2;
        }
        const bool hasArtwork = std::ranges::any_of(currentSong().previewArtwork, [](const auto& path) { return !path.empty(); });
        return hasArtwork ? bottom - maxHeight - 2 : bottom;
    }

    void drawReadyCard(SDL_Renderer* r, float x, float y, float w)
    {
        constexpr float h = 92;
        fill(r, x, y, w, h, {12, 43, 36, 255});
        outline(r, x, y, w, h, readyGreen, 2);
        centeredText(r, x + w / 2, y + 34, 3.15f, readyGreen, "READY", 8, w - 24, true);
        centeredText(r, x + w / 2, y + 68, 1.12f, ink, "Any other button to cancel", 32, w - 24, true);
    }

    const auto& cachedChartStats(int pad, const Chart& chart)
    {
        auto& cache = chartStatsCache[pad];
        if (cache.chart != &chart)
            cache = {&chart, chartStats(chart, pad), chartIntensity(chart, pad, currentSong().musicDuration),
                     chartBpmRange(chart)[1]};
        return cache;
    }

    void drawChartStats(SDL_Renderer* r, float x, float y, int pad, const Chart& chart)
    {
        constexpr float w = chartStatsWidth;
        const auto& cache = cachedChartStats(pad, chart);
        const auto accent = pad == 0 ? selection : aqua;
        const auto& counts = cache.counts;
        const int rowCount = 3 + (counts.gallops > 0) + (counts.stalls > 0) + (counts.speedChanges > 0);
        const float graphTop = y + 68 + 28 * rowCount;
        const float h = graphTop + 88 - y;
        fill(r, x, y, w, h, {13, 28, 46, 255});
        outline(r, x, y, w, h, {42, 72, 105, 255});
        fill(r, x + 1, y + 1, 3, 52, accent);
        text(r, x + 16, y + 12, 1, accent, pad == 0 ? "LEFT CHART" : "RIGHT CHART");
        drawDifficulty(r, x + 16, y + 33, 1.62f, chart, w - 156);
        const auto speed = songSpeed(pad);
        auto speedLabel = speedPercent(speed.resolve(cache.peakBpm));
        if (const auto* preset = speed.preset()) speedLabel = std::string(preset->label) + " · " + speedLabel;
        else speedLabel += " speed";
        if (const auto* font = UiFont::forRenderer(r))
            text(r, x + w - 16 - font->measure(1, speedLabel, speedLabel.size()), y + 15, 1, quiet, speedLabel);
        const auto phase = (menuFrame % 1'000'000'000) / 1'000'000'000.0;
        const float wiggle = 5 * static_cast<float>(std::sin(phase * 2 * std::numbers::pi));
        struct StatRow {
            const char* label;
            int count;
            SDL_Color color{quiet};
            bool hideZero{};
            float wiggle{};
        };
        const std::array rows{
            StatRow{"Taps", counts.taps}, StatRow{"Jumps", counts.jumps}, StatRow{"Holds", counts.holds},
            StatRow{"Gallops", counts.gallops, selection, true},
            StatRow{"Stalls", counts.stalls, stallBlue, true},
            StatRow{"Speed changes", counts.speedChanges, {255, 116, 122, 255}, true, wiggle},
        };
        const auto* font = UiFont::forRenderer(r);
        int visible = 0;
        for (const auto& row : rows) {
            if (row.hideZero && !row.count) continue;
            const float top = y + 62 + 28 * visible;
            fill(r, x + 12, top, w - 24, 26,
                 visible++ % 2 == 0 ? SDL_Color{17, 38, 59, 255} : SDL_Color{15, 32, 51, 255});
            text(r, x + 22 + row.wiggle, top + 4, 1.24f, row.color, row.label);
            const auto value = number(row.count);
            const float size = 1.4f;
            const float textWidth = font ? font->measure(size, value, value.size()) : 0;
            text(r, x + w - 22 - textWidth, top + 3, size, row.hideZero ? row.color : ink, value);
        }
        drawChartIntensity(r, x + 12, graphTop, w - 24, accent, cache.intensity);
        if (confirmed[pad]) {
            fill(r, x + 1, y + 1, w - 2, h - 2, {6, 16, 21, 138});
            drawReadyCard(r, x + 22, y + (h - 92) / 2, w - 44);
        }
    }

    static void drawChartIntensity(SDL_Renderer* r, float x, float y, float w, SDL_Color accent,
                                   const ChartIntensity& intensity)
    {
        constexpr float h = 76;
        fill(r, x, y, w, h, {9, 22, 38, 255});
        text(r, x + 10, y + 5, .98f, quiet, "Relative section difficulty");
        if (const auto* font = UiFont::forRenderer(r)) {
            const auto peak = "Peak NPS  " + number(intensity.peak);
            text(r, x + w - 10 - font->measure(.93f, peak, peak.size()), y + 5, .93f, quiet, peak);
        }
        const SDL_FColor crest{accent.r / 255.0f, accent.g / 255.0f, accent.b / 255.0f, .80f};
        const SDL_FColor base{crest.r, crest.g, crest.b, .17f};
        constexpr auto bins = std::tuple_size_v<decltype(intensity.samples)>;
        std::array<SDL_Vertex, 2 * bins> vertices{};
        std::array<int, 6 * (bins - 1)> indices{};
        const float bottom = y + h - 7;
        for (std::size_t i = 0; i < bins; ++i) {
            const float px = x + 8 + (w - 16) * i / (bins - 1);
            const float difficulty = intensity.peakDifficulty > 0 ? intensity.samples[i] / intensity.peakDifficulty : 0;
            vertices[2 * i] = {{px, bottom - difficulty * 43}, crest, {}};
            vertices[2 * i + 1] = {{px, bottom}, base, {}};
            if (i + 1 < bins) {
                const int a = 2 * static_cast<int>(i);
                const std::array trianglePair{a, a + 1, a + 2, a + 2, a + 1, a + 3};
                std::ranges::copy(trianglePair, indices.begin() + 6 * i);
            }
        }
        SDL_RenderGeometry(r, nullptr, vertices.data(), static_cast<int>(vertices.size()),
                           indices.data(), static_cast<int>(indices.size()));
        horizontalRule(r, x + 8, bottom, w - 16, {45, 76, 103, 255});
    }

    void drawChartColumn(SDL_Renderer* r, float y, float bottom, const std::vector<ChartChoice>& choices)
    {
        constexpr float gutter = 10, padding = 6;
        constexpr float preferredStep = 34, minStep = 22;
        if (choices.empty() || bottom <= y + 2 * padding) return;
        constexpr float typeSize = 1.13f, meterSize = 1.4f, gradeSize = 1.23f;
        const float w = joined ? 320 : 282;
        const float left = (width - w) / 2;
        const std::array bestX{left + 60, left + w - 58};
        const int count = static_cast<int>(choices.size());
        const float listH = std::min(preferredStep * count, bottom - y - 2 * padding);
        fill(r, left, y, w, listH + 2 * padding, {13, 28, 46, 255});
        outline(r, left, y, w, listH + 2 * padding, {42, 72, 105, 255});
        loadChartGrades();

        const float firstY = y + padding;
        const float step = std::max(listH / count, minStep);
        const float visible = listH / step;
        const float maxTop = std::max(0.0f, count - visible);
        std::array<float, 2> markers{};
        for (int pad = 0; pad < 2; ++pad)
            markers[pad] = static_cast<float>(std::clamp(chartFocus[pad].position(menuFrame), 0.0, count - 1.0));
        const int focus = participating(menuPad) ? menuPad : primaryPad;
        float top = std::clamp(markers[focus] + .5f - visible / 2, 0.0f, maxTop);
        if (joined) {
            const auto [a, b] = std::minmax(markers[0], markers[1]);
            if (b - a <= visible - 1) top = std::clamp(top, std::max(0.0f, b + 1 - visible), std::min(a, maxTop));
        }
        const auto rowY = [&](float index) { return firstY + (index - top) * step; };
        const float rowHeight = step - 2;
        const float baselineInRow = rowHeight / 2 + font->baselineOffset(meterSize) - font->inkCenter(meterSize, "0", 1);
        const float typeX = left + (participating(0) ? 88 : 42);
        const float difficultyX = typeX + 67;
        const float difficultyRight = participating(1) ? bestX[1] - 22 : left + w - 22;
        const int beginRow = static_cast<int>(std::floor(top));
        const int endRow = std::min(count, static_cast<int>(std::ceil(top + visible)));
        const ClipRect clip(r, {left, firstY, w, listH});
        for (int row = beginRow; row < endRow; ++row)
            fill(r, left + gutter, rowY(row), w - 2 * gutter, rowHeight, {17, 36, 56, 255});
        for (int pad = 0; pad < 2; ++pad) {
            if (!participating(pad)) continue;
            const float start = joined && pad == 1 ? typeX - 8 : left + gutter;
            const float end = joined && pad == 0 ? difficultyRight : left + w - gutter;
            fill(r, start, rowY(markers[pad]), end - start, rowHeight, {30, 58, 82, 255});
        }
        for (int row = beginRow; row < endRow; ++row) {
            const float at = rowY(row);
            const auto& choice = choices[row];
            const auto& chart = *choice.chart;
            const float baseline = at + baselineInRow;
            const bool newSection = row == 0 || choices[row - 1].chart->style != chart.style;
            if (newSection) {
                if (row > 0) horizontalRule(r, left + gutter, at - 1, w - 2 * gutter, {70, 103, 132, 255});
                text(r, typeX, baseline - font->baselineOffset(typeSize), typeSize, ink, chartStyleName(chart.style));
            }
            drawDifficulty(r, difficultyX, baseline - font->baselineOffset(meterSize), meterSize, chart,
                           difficultyRight - difficultyX);
            const auto& best = chartGrades[choice.chart - currentSong().charts.data()];
            const auto drawGrade = [&](int pad, float x) {
                const auto& value = best[pad];
                centeredText(r, x, baseline - font->baselineOffset(gradeSize), gradeSize,
                             value ? (value->failed ? coral : lime) : quiet, value ? value->grade() : "-");
            };
            for (int pad = 0; pad < 2; ++pad) if (participating(pad)) drawGrade(pad, bestX[pad]);
        }
        for (int pad = 0; pad < 2; ++pad) {
            if (!participating(pad)) continue;
            const float x = pad == 0 ? left + 24 : left + w - 24;
            const float scale = std::min(.37f, (step - 4) / Arrows::baseSize);
            const float inset = 34 * scale + 1;
            const float position = rowY(markers[pad]) + rowHeight / 2;
            const float at = std::clamp(position, firstY + inset, firstY + listH - inset);
            const auto& player = players[pad];
            const Note arrow{0, 0, pad == 0 ? 3 : 0, Subdivision::quarter};
            if (confirmed[pad]) arrows->draw(player.style, x, at, scale, arrow.lane, readyGreen);
            else arrows->tap(player.style, player.palette, arrow, x, at, scale, arrows->previewBeat());
        }
    }

    static void drawBrowseRow(SDL_Renderer* r, float y, float h)
    {
        fill(r, 36, y, 1208, h, {15, 32, 52, 255});
        outline(r, 36, y, 1208, h, {37, 61, 85, 255});
    }

    static void drawBrowseRail(SDL_Renderer* r, float y, float h, std::string_view label,
                               std::string_view action, bool focus)
    {
        const float titleY = y + h / 2 - (!action.empty() && focus ? 17 : 10);
        text(r, 56, titleY, focus ? 1.7f : 1.3f, focus ? selection : ink, label);
        if (!action.empty() && focus) text(r, 56, titleY + 24, .98f, quiet, action);
        verticalRule(r, 253, y + 8, h - 16, {55, 84, 111, 255});
    }

    void drawActiveFilters(SDL_Renderer* r, float y, float h)
    {
        drawBrowseRow(r, y, h);
        text(r, 56, y + 7, 1.3f, quiet, "Active filters");
        const auto choices = filterChoices(browser.filters());
        constexpr float badgeWidth = 171;
        float x = 265;
        for (std::size_t row = 0; row < filterRows.size(); ++row) {
            const int choice = choices[row];
            if (choice == 0) continue;
            fill(r, x, y + 4, badgeWidth, h - 8, {12, 26, 43, 255});
            outline(r, x, y + 4, badgeWidth, h - 8, {58, 90, 114, 255});
            const auto& field = filterRows[row];
            const auto label = row == filterRows.size() - 1 ? std::string(field.options[choice])
                : std::string(field.label) + " · " + field.options[choice];
            centeredText(r, x + badgeWidth / 2, y + h / 2, 1.06f, aqua, label, 40, badgeWidth - 12, true);
            x += badgeWidth + 8;
        }
    }

    void drawLibrary(SDL_Renderer* r)
    {
        drawJoinPanels(r);
        const auto& groups = browser.groups();
        constexpr float first = 10, gap = 6, left = 36, span = 1208;
        constexpr float badgesHeight = 34;
        const float focus = static_cast<float>(std::clamp(browserFocus.position(menuFrame), 0.0, 2.0));
        const float groupIn = std::min(1.0f, focus);
        const float compact = std::clamp(focus - 1, 0.0f, 1.0f);
        const float songExposure = groups.empty() ? 0 : groupIn;
        const bool filtered = browser.filters() != SongFilters{};
        const float browseY = filtered ? first + badgesHeight + gap : first;
        const std::array heights{
            std::lerp(70.0f, 34.0f, groupIn) + compact * 12,
            groups.empty() ? 0.0f : std::lerp(56.0f, 70.0f, 1 - std::abs(focus - 1)) * (1 - compact),
            std::lerp(55.0f, 104.0f, compact) * songExposure};
        const std::array tops{browseY, browseY + heights[0] + gap,
                              browseY + heights[0] + heights[1] + gap + gap * (1 - compact)};
        if (filtered) drawActiveFilters(r, first, badgesHeight);
        for (int row = 0; row < 3; ++row) {
            if (heights[row] < 1) continue;
            drawBrowseRow(r, tops[row], heights[row]);
        }
        const int segment = focus < 1 ? 0 : 1;
        const float progress = focus - segment;
        movingHighlight(r, left, std::lerp(tops[segment], tops[segment + 1], progress), span,
                        std::lerp(heights[segment], heights[segment + 1], progress));
        constexpr std::array groupHeaders{"Pack", "Artist", "Title"};
        const std::array labels{"Browse by", groupHeaders[static_cast<int>(browser.grouping())]};
        for (int row = 0; row < 2; ++row) {
            if (row == 1 && (heights[row] < 36 || groups.empty())) continue;
            const auto* action = row == 0 && filtersHighlighted ? "Down / Start to edit"
                : groups.empty() ? "" : "Down / Start to open";
            drawBrowseRail(r, tops[row], heights[row], labels[row], action, std::abs(focus - row) < .45f);
        }
        const auto groupLabel = [](const auto& item) {
            const auto count = item.songs.size();
            return std::to_string(count) + (count == 1 ? " song" : " songs");
        };
        const auto motion = [&](int row, float neighbors = 1, float opacity = 1) -> RibbonMotion {
            return {browserWheels[row].position(menuFrame), browserChoice(row),
                    std::max(0.0f, 1 - std::abs(focus - row)), neighbors, opacity, true, compact > 0 && row < 2};
        };
        if (compact < 1)
            drawRibbon(r, RibbonKind::choice, browseByCount(), tops[0], heights[0],
                       motion(0, 1 - groupIn, 1 - compact), [](std::size_t index) {
                return RibbonLabel{browseByLabels[index], {}, {}, {}};
            });
        if (groups.empty()) {
            centeredText(r, width / 2, tops[1] + 20, 1.35f, quiet,
                         library.songs.empty() ? "No songs in the library" : "No songs match these filters");
            return;
        }
        const auto& group = groups[browser.groupIndex()];
        if (heights[1] >= 22)
            drawRibbon(r, RibbonKind::group, groups.size(), tops[1], heights[1],
                       motion(1, 1, std::clamp((heights[1] - 22) / 23, 0.0f, 1.0f)), [&](std::size_t index) {
                return RibbonLabel{groups[index].label, groupLabel(groups[index]), {}, {}};
            });
        if (heights[2] >= 24)
            drawRibbon(r, RibbonKind::song, group.songs.size(), tops[2], heights[2], motion(2, 1, songExposure),
                       [&](std::size_t index) {
                const auto& item = library.songs[group.songs[index]];
                return RibbonLabel{item.title, item.artist == "?" ? std::string{} : item.artist, bpmLabel(item),
                                   item.musicDuration > 0 ? timeLabel(item.musicDuration, false) : std::string{},
                                   isFavorite(item, browseFavorites)};
            });
        if (compact > 0) {
            const auto chip = [&](int row, float destination, float targetWidth, float xTravel,
                                  std::string_view title, std::string_view subtitle) {
                const float count = row == 0 ? browseByCount() : groups.size();
                const auto wheel = motion(row);
                const double distance = std::remainder(wheel.selected - wheel.position, count);
                const float fromX = 735 + 172 * static_cast<float>(std::clamp(distance, -1.0, 1.0));
                const float center = std::lerp(fromX, destination, xTravel);
                const float tileWidth = std::lerp(164.0f, targetWidth, compact);
                const float tileHeight = std::lerp(row == 0 ? 24.0f : 60.0f, 36.0f, compact);
                const float mid = std::lerp(tops[row] + heights[row] / 2, tops[0] + heights[0] / 2, compact);
                const float x = center - tileWidth / 2, y = mid - tileHeight / 2;
                fill(r, x, y, tileWidth, tileHeight, {15, 31, 49, 255});
                outline(r, x, y, tileWidth, tileHeight, {83, 123, 153, 255});
                if (row == 1)
                    outline(r, x, y, tileWidth, tileHeight,
                            {selection.r, selection.g, selection.b, static_cast<Uint8>(255 * (1 - compact))}, 2);
                const float caption = subtitle.empty() ? 0 : std::max(0.0f, 1 - 5 * compact);
                centeredText(r, center, mid - 5 * caption, std::lerp(row == 0 ? 1.3f : 1.58f, 1.28f, compact),
                             ink, title, 60, tileWidth - 14, true);
                if (caption > 0)
                    centeredText(r, center, mid + 13, .86f,
                                 {quiet.r, quiet.g, quiet.b, static_cast<Uint8>(255 * caption)},
                                 subtitle, 25, tileWidth - 14, true);
            };
            chip(0, 353, 164, std::min(compact * 1.5f, 1.0f),
                 browseByLabels[static_cast<int>(browser.grouping())], {});
            chip(1, 593, 292, compact, group.label, groupLabel(group));
        }

        const float details = std::clamp((compact - .15f) / .85f, 0.0f, 1.0f);
        if (details == 0) {
            const int lastRow = heights[2] > 1 ? 2 : 1;
            centeredText(r, width / 2, tops[lastRow] + heights[lastRow] + 13, .96f, quiet,
                         beforeSongSync ? "Song Sync / Choose a song" : "Hold Select for dancer options");
            return;
        }

        const float chartY = tops[2] + heights[2] + 50;
        const auto choices = chartChoices();
        if (!message.empty())
            centeredText(r, width / 2, chartY - 38, 1.12f, coral, message, 110, 1000);
        else if (beforeSongSync)
            centeredText(r, width / 2, chartY - 38, 1.2f, selection,
                         choices.empty() ? "Choose a song with a Single chart" : "Start Song Sync / 30 seconds");
        else if (choices.empty())
            centeredText(r, width / 2, chartY - 38, 1.12f, quiet, unavailableChartMessage());
        else {
            const auto* prompt = launchingPlayback() ? "Starting song" : confirmed[0] ? "Waiting for right pad"
                : confirmed[1] ? "Waiting for left pad" : joined ? "Both press Start / Hold Start for speed"
                : "Start to play / Hold Start for speed";
            centeredText(r, width / 2, chartY - 38, 1.2f, selection, prompt);
        }
        centeredText(r, width / 2, chartY - 18, .96f, quiet,
                     beforeSongSync ? "Play the opening on your usual pad" : "Hold Select for dancer options");
        const float artworkTop = drawSongArtwork(r);
        drawChartColumn(r, chartY, artworkTop - 10, choices);
        if (!choices.empty()) {
            for (int pad = 0; pad < 2; ++pad) {
                if (!participating(pad)) continue;
                const float x = pad == 0 ? 36 : width - 36 - chartStatsWidth;
                drawChartStats(r, x, chartY, pad, *choices[selectedChart(choices, pad)].chart);
            }
        }
        if (details < 1)
            fill(r, 0, chartY - 40, width, height - padPanelHeight - chartY + 40,
                 {8, 17, 28, static_cast<Uint8>(255 * (1 - details))});
    }

    static void movingHighlight(SDL_Renderer* r, float x, float y, float w, float h)
    {
        fill(r, x, y, w, h, {30, 61, 89, 255});
        fill(r, x, y, 4, h, selection);
        const PixelGrid grid(r);
        const auto box = grid.bounds(x + 4, y, w - 4, h);
        if (box.h > 0) {
            fillPixels(r, grid, {box.x, box.y, box.w, 1}, {93, 135, 167, 255});
            fillPixels(r, grid, {box.x, box.y + box.h - 1, box.w, 1}, {50, 89, 123, 255});
        }
    }

    void drawNoteskinPreview(SDL_Renderer* r, const PlayerOptions& player, float y, float exposure)
    {
        if (exposure < 1) return;
        const ClipRect clip(r, {152, y, 976, exposure});
        fill(r, 152, y, 976, exposure, {8, 20, 36, 255});
        horizontalRule(r, 152, y, 976, {64, 105, 139, 255});

        constexpr std::array subdivisions{Subdivision::quarter, Subdivision::eighth,
                                          Subdivision::sixteenth, Subdivision::thirtySecond};
        constexpr std::array labels{"1/4", "1/8", "1/16", "1/32"};
        constexpr float scale = 0.78f;
        const double beat = arrows->previewBeat();
        for (int lane = 0; lane < 4; ++lane) {
            const float x = 224 + lane * 110;
            arrows->tap(player.style, player.palette, Note{0, 0, lane, subdivisions[lane]}, x, y + 51, scale, beat);
            centeredText(r, x, y + 104, 1, quiet, labels[lane]);
        }

        verticalRule(r, 609, y + 17, 96, {46, 74, 102, 255});
        arrows->receptor(player.style, 688, y + 51, scale, 2, {107, 140, 158, 255}, false, beat);
        const Note hold{0, 1, 2, Subdivision::quarter};
        arrows->hold(player.style, player.palette, hold, 845, y + 35, y + 76, scale, y + 102, false, beat);
        arrows->hold(player.style, player.palette, hold, 1011, y + 35, y + 76, scale, y + 102, true, beat);
        arrows->holdFlash(player.style, 1011, y + 35, scale, 2, static_cast<Microseconds>(beat * 500'000));
        centeredText(r, 688, y + 104, 1, quiet, "Receptor");
        centeredText(r, 845, y + 104, 1, quiet, "Hold");
        centeredText(r, 1011, y + 104, 1, quiet, "Held");
    }

    void drawSpeedChoice(SDL_Renderer* r, ScrollSpeed speed, float x, float y, SDL_Color tint,
                         std::optional<double> peakBpm = {})
    {
        if (const auto* preset = speed.preset()) {
            centeredText(r, x, y + 7, 1.42f, tint, preset->label);
            const auto description = peakBpm ? speedPercent(speed.resolve(*peakBpm)) : number(preset->targetBpm) + " BPM";
            centeredText(r, x, y + 32, 1.1f, quiet, description);
        } else centeredText(r, x, y + 15, 1.8f, tint, speedPercent(speed.resolve(0)));
    }

    void drawQuickChoice(SDL_Renderer* r, int row, int index, float x, float y, bool active)
    {
        const auto& player = players[menuPad];
        const SDL_Color tint = active ? selection : quiet;
        const SDL_Color nameTint = active ? ink : quiet;
        switch (row) {
        case 0: break;
        case 1: {
            const auto style = static_cast<ArrowStyle>(index);
            arrows->tap(style, player.palette, Note{0, 0, 2, Subdivision::quarter},
                        x, y + 22, 0.53f, arrows->previewBeat());
            centeredText(r, x, y + 41, 1, nameTint, arrows->styleName(style), 19);
            break;
        }
        case 2:
            drawSpeedChoice(r, player.speed.atSlot(index), x, y, nameTint);
            break;
        case 3:
            footIcon(r, x, y + 22, tint, index != 0);
            centeredText(r, x, y + 41, 1, nameTint, index ? "On" : "Off");
            break;
        default:
            centeredText(r, x, y + 18, 1.5f, nameTint, "Leave");
            break;
        }
    }

    template <typename Draw>
    void drawOptionStrip(SDL_Renderer* r, SDL_FRect bounds, int count, int selected,
                         double rawPosition, bool loops, bool focus, Draw draw)
    {
        const float stride = bounds.w / (stripVisible + .35f);
        const float tileWidth = stride - 12, tileHeight = bounds.h - 12;
        const float y = bounds.y + 6;
        const bool scrolling = count > stripVisible;
        const bool wrapping = scrolling && loops;
        const double position = wrapping ? rawPosition : std::clamp(rawPosition, 0.0, count - 1.0);
        const double center = wrapping ? position : stripCenter(position, count);
        const int first = scrolling ? static_cast<int>(std::floor(center)) - 3 : 0;
        const int last = scrolling ? static_cast<int>(std::ceil(center)) + 3 : count - 1;
        const auto tileCenter = [&](double item) {
            return bounds.x + bounds.w / 2 + static_cast<float>((item - center) * stride);
        };
        const auto borderX = tileCenter(position) - tileWidth / 2;
        const ClipRect clip(r, bounds);
        for (int slot = first; slot <= last; ++slot) {
            if (!wrapping && (slot < 0 || slot >= count)) continue;
            fill(r, tileCenter(slot) - tileWidth / 2, y, tileWidth, tileHeight, {11, 23, 40, 255});
        }
        fill(r, borderX, y, tileWidth, tileHeight, focus ? SDL_Color{40, 61, 76, 255} : SDL_Color{24, 42, 60, 255});
        for (int slot = first; slot <= last; ++slot) {
            if (!wrapping && (slot < 0 || slot >= count)) continue;
            const int option = wrapping ? wrappedOption(slot, count) : slot;
            draw(option, tileCenter(slot), y, focus && option == selected);
        }
        const auto border = focus ? selection : SDL_Color{85, 117, 145, 255};
        outline(r, borderX, y, tileWidth, tileHeight, border, focus ? 2 : 1);
    }

    void drawFilterEditor(SDL_Renderer* r)
    {
        const auto& editor = *filterEditor;
        constexpr float left = 116, wide = 1048, top = 112;
        constexpr float rowLeft = left + 24, rowWidth = wide - 48, rowHeight = 68, first = 190, step = 76;
        constexpr float tall = first + applyFilterRow * step + rowHeight + 24 - top;
        fill(r, 0, 0, width, height, {4, 10, 18, 186});
        fill(r, left, top, wide, tall, {13, 28, 46, 255});
        outline(r, left, top, wide, tall, {66, 104, 137, 255});
        text(r, rowLeft + 16, top + 18, 2.8f, ink, "Filters");
        for (int row = 0; row <= applyFilterRow; ++row) {
            fill(r, rowLeft, first + row * step, rowWidth, rowHeight, {17, 39, 60, 255});
        }
        const float focus = static_cast<float>(editor.focus.position(menuFrame));
        movingHighlight(r, rowLeft, first + step * focus, rowWidth, rowHeight);
        for (int row = 0; row < applyFilterRow; ++row) {
            const auto& field = filterRows[row];
            const float y = first + row * step;
            const bool active = row == editor.row;
            text(r, rowLeft + 23, y + 22, 1.75f, active ? ink : quiet, field.label);
            drawOptionStrip(r, {374, y, 744, rowHeight}, static_cast<int>(field.options.size()), editor.choices[row],
                            editor.options[row].position(menuFrame), false, active, [&](int option, float x, float at, bool chosen) {
                const bool hasRange = row == 0 && option != 0;
                centeredText(r, x, at + (hasRange ? 19 : 28), 1.35f, chosen ? selection : ink,
                             field.options[option], 18, 110, true);
                if (hasRange) centeredText(r, x, at + 38, .84f, quiet, speedRanges[option], 20, 110, true);
            });
        }
        constexpr float buttonWidth = 232;
        const float buttonY = first + step * applyFilterRow + 10;
        const bool applyFocused = editor.row == applyFilterRow;
        fill(r, (width - buttonWidth) / 2, buttonY, buttonWidth, rowHeight - 20, {11, 23, 40, 255});
        outline(r, (width - buttonWidth) / 2, buttonY, buttonWidth, rowHeight - 20,
                applyFocused ? selection : SDL_Color{85, 117, 145, 255}, applyFocused ? 2 : 1);
        centeredText(r, width / 2, buttonY + (rowHeight - 20) / 2, 1.85f, applyFocused ? selection : ink,
                     "Apply", 12, buttonWidth - 12, true);
    }

    void drawQuickChoices(SDL_Renderer* r, int row, float y)
    {
        const double position = optionMotion[row].position(menuFrame);
        const bool focus = row == quickRow;
        drawOptionStrip(r, {374, y, 744, 68}, quickChoiceCount(row), quickChoice(row), position,
                        row <= 1, focus, [&](int option, float x, float top, bool active) {
            drawQuickChoice(r, row, option, x, top, active);
        });
    }

    void drawOptionsPanel(SDL_Renderer* r, float top, float panelHeight, std::string_view title)
    {
        fill(r, 0, 0, width, height, {3, 8, 14, 195});
        fill(r, 128, top, 1024, panelHeight, {13, 27, 46, 255});
        outline(r, 128, top, 1024, panelHeight, {62, 103, 142, 255});
        fill(r, 129, top + 1, 1022, 3, {99, 164, 211, 255});
        text(r, 152, top + 17, 2.8f, ink, title);
        horizontalRule(r, 152, top + 58, 976, {47, 76, 107, 255});
    }

    void drawQuick(SDL_Renderer* r)
    {
        constexpr float panelTop = 41, first = 112, step = 72, rowHeight = 68, previewHeight = 136;
        const int rows = joined && menuPad != primaryPad ? 5 : 4;
        const float preview = previewHeight * static_cast<float>(std::clamp(previewOpen.position(menuFrame), 0.0, 1.0));
        const auto rowY = [&](double index) {
            return first + step * static_cast<float>(index)
                + preview * static_cast<float>(std::clamp(index - 1, 0.0, 1.0));
        };
        const float panelHeight = rowY(rows) + (message.empty() ? 12 : 36) - panelTop;
        drawOptionsPanel(r, panelTop, panelHeight, "Pad " + number(menuPad + 1) + " options");

        for (int row = 0; row < rows; ++row)
            fill(r, 152, rowY(row), 976, rowHeight, {18, 37, 60, 255});
        movingHighlight(r, 152, rowY(quickFocus.position(menuFrame)), 976, rowHeight);
        constexpr std::array labels{"Dancer", "Noteskin pack", "Arrow speed", "Suggested feet", "Session"};
        for (int row = 0; row < rows; ++row) {
            const float y = rowY(row);
            text(r, 178, y + (row == 2 ? 12 : 18), 1.8f, row == quickRow ? ink : quiet, labels[row]);
            if (row == 2) text(r, 178, y + 39, .96f, quiet, "Auto presets left of 50%");
            if (row == 0) dancerRow(r, {390, y + 9, 700, 50}, row == quickRow, displayName(players[menuPad]),
                                    "Start to change dancer");
            else drawQuickChoices(r, row, y);
        }
        drawNoteskinPreview(r, players[menuPad], rowY(1) + step, preview);
        if (!message.empty()) text(r, 152, rowY(rows) + 6, 1, coral, message, 108);
    }

    void drawLaunchOptions(SDL_Renderer* r)
    {
        constexpr float step = 72, rowHeight = 68, labelX = 178, stripX = 374, stripWidth = 744;
        const bool learning = screen == MenuScreen::learning;
        const bool practice = !learning && failMode == FailMode::atEnd;
        const int tempoRow = songTempoRow();
        const int rows = tempoRow + practice;
        const float panelHeight = 71 + rows * step + 36;
        const float top = (height - panelHeight) / 2;
        const auto& options = *launchOptions;
        const auto choices = learning ? std::vector<ChartChoice>{} : chartChoices();
        double lessonBpm{};
        if (learning) {
            const auto& recording = lessonRecordings[static_cast<int>(learningFocus)];
            lessonBpm = recording ? chartBpmRange(recording->chart)[1] : lesson(learningFocus).bpm;
        }
        const auto rowY = [top](double row) { return top + 71 + step * static_cast<float>(row); };
        const auto focused = [&](int pad, int row) {
            return participating(pad) && !confirmed[pad] && options.rowFocus[pad].target() == row;
        };
        drawOptionsPanel(r, top, panelHeight, learning ? "Lesson options" : "Song options");
        for (int row = 0; row < rows; ++row)
            fill(r, 152, rowY(row), 976, rowHeight, {18, 37, 60, 255});

        for (int pad = 0; pad < 2; ++pad)
            if (participating(pad) && !confirmed[pad])
                movingHighlight(r, 152, rowY(options.rowFocus[pad].position(menuFrame)), 976, rowHeight);

        for (int pad = 0; pad < 2; ++pad) {
            if (!participating(pad)) continue;
            const int row = arrowSpeedRow(pad);
            const float y = rowY(row);
            const bool active = focused(pad, row);
            text(r, labelX, y + 12, 1.8f, active ? ink : quiet, "Arrow speed");
            {
                const ClipRect clip(r, {labelX, y + 37, stripX - labelX - 10, 25});
                const std::string padName = pad == 0 ? "Left pad · " : "Right pad · ";
                text(r, labelX, y + 38, 1.06f, pad == 0 ? selection : aqua, padName + displayName(players[pad]), 32);
            }
            if (confirmed[pad]) {
                fill(r, stripX, y + 6, stripWidth, rowHeight - 12, {12, 43, 36, 255});
                outline(r, stripX, y + 6, stripWidth, rowHeight - 12, readyGreen);
                centeredText(r, stripX + stripWidth / 2, y + rowHeight / 2, 2.0f, readyGreen, "Ready", 10, stripWidth, true);
                continue;
            }
            const auto speed = options.speed[pad];
            const double peakBpm = learning ? lessonBpm : choices.empty() ? 0
                : cachedChartStats(pad, *choices[selectedChart(choices, pad)].chart).peakBpm;
            drawOptionStrip(r, {stripX, y, stripWidth, rowHeight}, ScrollSpeed::choiceCount, speed.slot(),
                            options.speedFocus[pad].position(menuFrame), false, active,
                            [&](int slot, float center, float at, bool selected) {
                drawSpeedChoice(r, speed.atSlot(slot), center, at, selected ? ink : quiet, peakBpm);
            });
        }
        if (practice) {
            const float y = rowY(tempoRow);
            const bool active = focused(0, tempoRow) || focused(1, tempoRow);
            const bool slower = options.tempo < normalTempo;
            text(r, labelX, y + (joined || slower ? 12 : 18), 1.8f, active ? ink : quiet, "Song tempo");
            if (joined || slower) {
                std::string caption = joined ? "Both pads" : "";
                if (slower) caption += joined ? " · Practice only" : "Practice only";
                text(r, labelX, y + 38, 1.06f, quiet, caption);
            }
            drawOptionStrip(r, {stripX, y, stripWidth, rowHeight}, tempoCount, tempoSlot(options.tempo),
                            options.tempoFocus.position(menuFrame), false, active,
                            [&](int slot, float center, float at, bool selected) {
                centeredText(r, center, at + 15, 1.8f, selected ? ink : quiet, number(slowestTempo + slot * tempoStep) + "%");
            });
        }
        if (message.empty()) text(r, 152, rowY(rows) + 6, 1, quiet,
            learning ? "Left / Right Adjust   ·   Start Apply   ·   Select Cancel   ·   Auto presets left of 50%."
                     : "Auto presets are left of 50%.");
        else text(r, 152, rowY(rows) + 6, 1, coral, message, 108);
    }

    void drawPracticePicker(SDL_Renderer* r)
    {
        header(r, "Practice");
        text(r, 64, 136, 2, quiet, play->song.title, 65);
        const auto first = practiceStart();
        const auto last = std::max<Microseconds>(1, play->length());
        const auto xAt = [&](Microseconds at) {
            return practiceTimeline.x + practiceTimeline.w
                * std::clamp((at - first) / static_cast<float>(last - first), 0.0f, 1.0f);
        };
        panel(r, 64, 231, 1152, 313, false);
        text(r, 87, 260, 2, ink, timeLabel(practicePoint) + "   /   " + number(practiceSpeed) + "% PLAYBACK");
        text(r, 93, 305, 1, quiet, practiceMisses.empty() ? "No misses recorded. Choose anywhere on the timeline."
             : "Red marks show missed steps and dropped holds.");
        const auto x = xAt(practicePoint);
        const auto rangeEnd = practiceEnd(practicePoint, last);
        const auto end = xAt(rangeEnd);
        fill(r, x, 345, std::max(2.0f, end - x), 128, {30, 62, 68, 255});
        for (int player = 0; player < play->count(); ++player) {
            const float y = 373 + player * 52;
            text(r, 91, y - 4, 1, quiet, displayName(play->track(player).options), 17);
            fill(r, practiceTimeline.x, y, practiceTimeline.w, 3, practiceOutside);
            fill(r, x, y, end - x, 3, aqua);
            for (const auto at : practiceMissesByPlayer[player])
                verticalRule(r, xAt(at), y - 9, 21, at >= practicePoint && at < rangeEnd ? coral : SDL_Color{127, 107, 109, 255}, 2);
        }
        verticalRule(r, x, practiceTimeline.y, practiceTimeline.h, lime, 2);
        text(r, 243, 491, 1, quiet, timeLabel(first));
        text(r, 1113, 491, 1, quiet, timeLabel(last));
        if (!message.empty()) text(r, 64, 605, 1, coral, message);
    }

    void drawPlayMenu(SDL_Renderer* r, std::string_view title, std::span<const std::string_view> labels)
    {
        constexpr float menuWidth = 360, left = (width - menuWidth) / 2, step = 51;
        const int rows = static_cast<int>(labels.size());
        const float menuHeight = 71 + step * rows;
        const float top = (height - menuHeight) / 2, first = top + 62;
        panel(r, left, top, menuWidth, menuHeight, false);
        outline(r, left, top, menuWidth, menuHeight, {71, 108, 141, 255});
        centeredText(r, width / 2, top + 17, 2, ink, title);
        for (int row = 0; row < rows; ++row)
            fill(r, left + 18, first + row * step, menuWidth - 36, 44, {13, 27, 46, 255});
        const auto position = static_cast<float>(playMenuFocus.position(menuFrame));
        movingHighlight(r, left + 18, first + position * step, menuWidth - 36, 44);
        for (int row = 0; row < rows; ++row)
            centeredText(r, width / 2, first + row * step + 9, 1.7f, row == playMenuChoice ? selection : ink, labels[row]);
        if (!message.empty()) centeredText(r, width / 2, top + menuHeight + 10, 1.1f, coral, message, 70, 550);
    }

    void drawLifeHistory(SDL_Renderer* r, const PlayTrack& track, Microseconds duration, float x, float y, float span)
    {
        constexpr float labelSize = 0.85f, axisWidth = 37, tall = 65;
        const float left = x + axisWidth, right = x + span;
        const float top = y + 22, bottom = top + tall;
        const auto yAt = [&](int level) { return bottom - 2 - (tall - 4) * level / Result::maxLife; };
        const auto end = std::max<Microseconds>(1, duration);
        const auto xAt = [&](Microseconds at) -> float {
            const auto elapsed = std::clamp(at, Microseconds{0}, end);
            return left + 1 + (right - left - 2) * elapsed / static_cast<double>(end);
        };

        text(r, x, y, 1.2f, ink, "Life");
        fill(r, left, top, right - left, tall, {9, 21, 31, 255});
        for (const int percent : {100, 50, 0}) {
            const float at = yAt(Result::maxLife * percent / 100);
            text(r, x, at - 7, labelSize, quiet, number(percent) + "%");
            if (percent == 50) horizontalRule(r, left, at, right - left, {48, 73, 91, 255});
        }

        constexpr SDL_Color shade{lime.r, lime.g, lime.b, 46};
        const PixelGrid grid(r);
        std::vector<SDL_FRect> area, trace;
        const auto& changes = track.judge.lifeChanges();
        area.reserve(changes.size() + 1);
        trace.reserve(changes.size() * 2 + 1);
        float prevX = xAt(track.joinedAt), prevY = yAt(Result::initialLife);
        const auto extend = [&](float nextX) {
            if (nextX <= prevX) return;
            const auto box = grid.bounds(prevX, prevY, nextX - prevX, bottom - 1 - prevY);
            if (box.w > 0) {
                if (box.h > 0) area.push_back(grid.rect(box));
                trace.push_back(grid.rect({box.x, box.y - 1, box.w, 2}));
            }
            prevX = nextX;
        };
        for (const auto& change : changes) {
            extend(xAt(change.at));
            const float nextY = yAt(change.level);
            const int minY = grid.row(std::min(prevY, nextY)), maxY = grid.row(std::max(prevY, nextY));
            trace.push_back(grid.rect({grid.column(prevX) - 1, minY - 1, 2, maxY - minY + 2}));
            prevY = nextY;
        }
        extend(right - 1);
        paintRects(r, area, shade);
        paintRects(r, trace, lime);
        outline(r, left, top, right - left, tall, {76, 107, 126, 255});
        if (const auto at = track.judge.failedAt()) drawFailureMarker(r, xAt(*at), bottom);

        const auto* font = UiFont::forRenderer(r);
        constexpr float tagHeight = 15;
        if (track.perfectCombo) {
            const float tagY = top - tagHeight - 4;
            fill(r, left, tagY, right - left, tagHeight + 4, selection);
            centeredText(r, (left + right) / 2, tagY + (tagHeight + 4) / 2, 1.05f, {40, 30, 15, 255},
                         perfectComboLabel, 20, right - left - 8, true);
        } else if (font) {
            constexpr float countSize = .95f;
            const float tagY = top - tagHeight - 4;
            for (const auto& combo : track.judge.comboSpans()) {
                const float start = xAt(combo.start), finish = xAt(combo.end);
                const float barWidth = std::max(1.0f, finish - start);
                const auto count = number(combo.count);
                fill(r, start, tagY, barWidth, tagHeight, {24, 60, 76, 255});
                outline(r, start, tagY, barWidth, tagHeight, {80, 141, 158, 255});
                if (barWidth >= font->measure(.7f, count, 12) + 4)
                    centeredText(r, start + barWidth / 2, tagY + tagHeight / 2, countSize, ink, count, 12, barWidth - 4, true);
                fill(r, start, top - 3, barWidth, 3, aqua);
            }
        }

        const auto endTime = timeLabel(duration);
        const float endWidth = font ? font->measure(labelSize, endTime, 100) : 0;
        text(r, left, bottom + 4, labelSize, quiet, timeLabel(0));
        text(r, right - endWidth, bottom + 4, labelSize, quiet, endTime);
    }

    void drawFailureMarker(SDL_Renderer* r, float x, float bottom)
    {
        const float y = bottom - 17;
        constexpr SDL_Color backing{9, 21, 31, 255};
        constexpr SDL_FColor color{coral.r / 255.0f, coral.g / 255.0f, coral.b / 255.0f, 1};
        fill(r, x - 11, y - 11, 22, 21, backing);
        fill(r, x - 1, y + 9, 2, 7, coral);
        const std::array<SDL_Vertex, 8> head{{
            {{x - 5, y - 8}, color, {}}, {{x + 5, y - 8}, color, {}},
            {{x + 8, y - 5}, color, {}}, {{x + 8, y + 2}, color, {}},
            {{x + 4, y + 5}, color, {}}, {{x - 4, y + 5}, color, {}},
            {{x - 8, y + 2}, color, {}}, {{x - 8, y - 5}, color, {}},
        }};
        constexpr std::array indices{0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 4, 5, 0, 5, 6, 0, 6, 7};
        SDL_RenderGeometry(r, nullptr, head.data(), static_cast<int>(head.size()),
                           indices.data(), static_cast<int>(indices.size()));
        fill(r, x - 4, y + 3, 8, 5, coral);
        fill(r, x - 5, y - 3, 4, 4, backing);
        fill(r, x + 1, y - 3, 4, 4, backing);
        fill(r, x - 1, y + 5, 2, 3, backing);
    }

    void drawResults(SDL_Renderer* r)
    {
        if (play->refining()) {
            header(r, "Song sync");
            text(r, 64, 135, 2, quiet, play->song.title, 61);
            fill(r, 64, 230, 1152, 284, {16, 34, 47, 255});
            text(r, 94, 269, 2, quiet, "AUDIO OFFSET");
            text(r, 92, 305, 7, refinementEstimate ? lime : ink, signedMs(offset));
            text(r, 94, 386, 2, refinementEstimate ? ink : coral, message);
            if (refinementEstimate) {
                text(r, 94, 437, 1, quiet, number(refinementEstimate->taps) + " consistent steps / "
                     + number(refinementEstimate->deviationMs) + " ms typical deviation");
            }
            return;
        }
        header(r, play->arcadeFailed() ? "Stage failed" : "Song complete");
        text(r, 64, 135, 2, quiet, play->song.title, 61);
        if (play->audio.rate() != normalTempo)
            text(r, 1026, 143, 1.15f, quiet, number(play->audio.rate()) + "% tempo");
        constexpr float card = 565;
        bool anyFavorite = false;
        for (int player = 0; player < play->count(); ++player) {
            const auto& track = play->track(player);
            const auto& value = track.judge.result();
            const float x = 64 + track.pad * 587.0f;
            fill(r, x, 204, card, 419, {16, 33, 47, 255});
            const float listX = x + card - 176, countRight = x + card - 20;
            const bool namedProfile = track.options.hasNamedProfile();
            if (namedProfile) {
                const bool favorite = isFavorite(play->song, favoritesFor(track.options));
                heartIcon(r, listX - 22, 234, 10, favorite ? favoriteRed : quiet, favorite);
                anyFavorite |= favorite;
            }
            {
                const ClipRect clip(r, {x + 20, 217, card - (namedProfile ? 239 : 206), 37});
                drawPlayerDifficulty(r, x + 20, 220, 2, ink, displayName(track.options), track.chart);
            }
            text(r, x + 20, 262, 5, value.failed ? coral : lime, value.grade());
            text(r, x + 144, 266, 2, ink, number(value.arcadeScore));
            text(r, x + 144, 297, 1, aqua, "EX " + number(value.points) + "/" + number(value.possible)
                 + "   " + percentage(value));
            text(r, x + 144, 318, 1.1f, ink, "Max combo " + number(value.bestCombo));
            if (value.minesHit)
                text(r, x + 144, 339, 1.1f, coral, "Mines hit " + number(value.minesHit));
            constexpr std::array order{Judgment::marvelous, Judgment::perfect, Judgment::great, Judgment::good,
                                       Judgment::ok, Judgment::ng, Judgment::miss};
            const auto* font = UiFont::forRenderer(r);
            for (std::size_t i = 0; i < order.size(); ++i) {
                const auto judgment = order[i];
                const float y = 220 + i * 20;
                const auto count = number(value.judgments[static_cast<int>(judgment)]);
                const float countWidth = font ? font->measure(1.15f, count, 100) : 0;
                text(r, listX, y, 1.1f, quiet, judgmentName(judgment));
                text(r, countRight - countWidth, y, 1.15f, ink, count);
            }
            drawTimingHistogram(r, track.judge.taps() | std::views::transform(&JudgedTap::error), x + 20, 361, card - 40);
            drawLifeHistory(r, track, play->resultDuration(), x + 20, track.advice ? 495 : 508, card - 40);
            if (const auto& advice = track.advice) {
                const auto label = std::string("Practice ") + stepPatternName(advice->pattern) + " · "
                    + number(advice->mistakes) + "/" + number(advice->opportunities)
                    + (advice->pattern == StepPattern::hold ? " missed/dropped · " : " missed · ")
                    + timeLabel(std::max<Microseconds>(0, advice->at));
                text(r, x + 20, 602, 1.06f, selection, label, 72);
            }
        }
        if (!message.empty() && !songOffsetEditor) text(r, 64, 624, 1, coral, message, 132);
        if (savedSongOffset) text(r, 1026, 624, 1, aqua, "Saved song offset " + signedMs(*savedSongOffset));
        const auto actions = reviewActions();
        for (int item = 0; item < static_cast<int>(actions.size()); ++item) {
            const auto [x, y, w, h] = reviewButton(item);
            panel(r, x, y, w, h, false);
        }
        const auto [focusX, focusY, focusW, focusH] = reviewButton(0);
        movingHighlight(r, focusX + (reviewButton(1).x - focusX) * reviewFocus.position(menuFrame), focusY, focusW, focusH);
        for (int item = 0; item < static_cast<int>(actions.size()); ++item) {
            const auto [x, y, w, h] = reviewButton(item);
            static constexpr std::array labels{"Next song", "Practice missed sections", "Song offset"};
            const auto color = reviewAction == item ? selection : ink;
            if (actions[item] == ReviewAction::favorite) {
                heartIcon(r, x + w / 2, y + h / 2, 12, anyFavorite ? favoriteRed : color, anyFavorite);
                continue;
            }
            centeredText(r, x + w / 2, y + h / 2, 1.15f, color,
                         labels[static_cast<int>(actions[item])], 30, w - 20, true);
        }
    }

    void drawSongOffsetEditor(SDL_Renderer* r)
    {
        const auto& editor = *songOffsetEditor;
        fill(r, 0, 0, width, height, {5, 13, 23, 187});
        fill(r, 305, 171, 670, 430, {13, 28, 46, 255});
        outline(r, 305, 171, 670, 430, {77, 113, 142, 255});
        text(r, 327, 188, 2.65f, ink, "Song offset");
        text(r, 327, 235, 1.15f, quiet, "Saved for this song  " + signedMs(editor.saved));

        static constexpr std::array labels{"Offset", "Use player median", "Reset to zero", "Save", "Cancel"};
        for (int row = offsetValueRow; row <= offsetCancelRow; ++row) {
            const auto [x, y, w, h] = songOffsetRow(row);
            panel(r, x, y, w, h, false);
        }
        const auto [x, y, w, h] = songOffsetRow(offsetValueRow);
        const float focusY = y + (songOffsetRow(offsetMedianRow).y - y) * editor.focus.position(menuFrame);
        movingHighlight(r, x, focusY, w, h);
        for (int row = offsetValueRow; row <= offsetCancelRow; ++row) {
            const auto box = songOffsetRow(row);
            const auto color = editor.row == row ? selection : row == offsetMedianRow && !editor.suggestion ? quiet : ink;
            text(r, box.x + 18, box.y + 13, 1.5f, color, labels[row]);
        }
        for (const int direction : {-1, 1}) {
            const auto [stepX, stepY, stepW, stepH] = songOffsetStep(direction);
            outline(r, stepX, stepY, stepW, stepH, {77, 113, 142, 255});
            centeredText(r, stepX + stepW / 2, stepY + stepH / 2, 1.6f, ink,
                         direction < 0 ? "−" : "+", 4, stepW, true);
        }
        centeredText(r, 808, y + h / 2, 1.75f, aqua, signedMs(editor.draft), 12, 140, true);
        const auto median = songOffsetRow(offsetMedianRow);
        centeredText(r, 808, median.y + h / 2, 1.35f, editor.suggestion ? aqua : quiet,
                     editor.suggestion ? signedMs(*editor.suggestion) : "No timed steps", 20, 224, true);
        if (!message.empty()) text(r, 327, 556, 1.05f, coral, message);
    }

    void drawControls(SDL_Renderer* r)
    {
        header(r, "Controls");
        const auto& menu = *controlMenu;
        const bool capture = capturingControl();
        const bool done = menu.row == controlDoneRow;
        const auto center = [](int column) { return controlCell(0, column).x + controlCellWidth / 2; };
        for (int pad = 0; pad < 2; ++pad) {
            const int column = pad * 2;
            const float middle = (center(column) + center(column + 1)) / 2;
            centeredText(r, middle, 144, 1.75f, pad == 0 ? selection : aqua, pad == 0 ? "Left pad" : "Right pad", 20, 450, true);
            centeredText(r, center(column), 192, 1.3f, ink, "Keyboard", 20, controlCellWidth, true);
            centeredText(r, center(column + 1), 184, 1.3f, ink, "Controller", 20, controlCellWidth, true);
            centeredText(r, center(column + 1), 203, .94f, quiet, pads.label(pad), 36, controlCellWidth, true);
        }
        for (int row = 0; row < padControlCount; ++row)
            fill(r, 64, controlTop + row * controlRowStep, 1152, 56, {16, 34, 53, 255});
        const auto rowPosition = static_cast<float>(std::clamp(menu.rowMotion.position(menuFrame), 0.0,
                                                               static_cast<double>(padControlCount - 1)));
        if (!done) movingHighlight(r, 64, controlTop + rowPosition * controlRowStep, 1152, 56);
        for (int row = 0; row < padControlCount; ++row) {
            text(r, 87, controlTop + row * controlRowStep + 17, 1.55f, menu.row == row ? ink : quiet, controlNames[row]);
            for (int column = 0; column < 4; ++column) {
                const auto cell = controlCell(row, column);
                const bool current = menu.column == column && menu.row == row;
                const bool controller = column % 2;
                const int pad = column / 2;
                const auto code = keyboard.key(pad, row);
                const auto* key = code == SDL_SCANCODE_RETURN ? "Enter" : SDL_GetScancodeName(code);
                const auto label = current && capture ? (controller ? "Press a control" : "Press a key")
                    : controller ? pads.controlLabel(pad, row) : (key && *key ? key : "Key " + number(code));
                fill(r, cell.x, cell.y, cell.w, cell.h, current && capture ? SDL_Color{34, 60, 79, 255} : SDL_Color{11, 23, 40, 255});
                centeredText(r, cell.x + cell.w / 2, cell.y + cell.h / 2, 1.37f, current ? selection : ink,
                             label, 35, cell.w - 12, true);
            }
        }
        if (!done) {
            const auto cursor = controlCell(rowPosition, static_cast<float>(menu.columnMotion.position(menuFrame)));
            outline(r, cursor.x, cursor.y, cursor.w, cursor.h, capture ? aqua : selection, 2);
        }
        const auto& status = menu.column % 2 ? pads.message() : menu.message;
        if (!status.empty()) text(r, 64, 588, 1.2f, quiet, status);
        const auto [x, y, w, h] = controlDoneButton;
        if (done) movingHighlight(r, x, y, w, h);
        else panel(r, x, y, w, h, false);
        outline(r, x, y, w, h, done ? selection : SDL_Color{71, 108, 141, 255}, done ? 2 : 1);
        centeredText(r, x + w / 2, y + h / 2, 1.4f, done ? selection : ink, capture ? "Cancel" : "Done", 20, w - 12, true);
    }

    void drawPads(SDL_Renderer* r)
    {
        header(r, "Pad test");
        text(r, 64, 138, 1, quiet, number(static_cast<int>(pads.devices())) + " USB CONTROLLERS");
        for (int pad = 0; pad < 2; ++pad) {
            const float x = 64 + pad * 588;
            fill(r, x, 224, 564, 262, {16, 34, 47, 255});
            text(r, x + 26, 250, 3, ink, pad == 0 ? "Left pad" : "Right pad");
            text(r, x + 27, 292, 1, quiet, pads.label(pad));
            if (lastPadStart[pad] && SDL_GetTicksNS() - lastPadStart[pad] < 2'000'000'000)
                text(r, x + 410, 292, 1, lime, "START RECEIVED");
            for (int lane = 0; lane < 4; ++lane) {
                const float tile = x + 35 + lane * 130;
                const auto on = padDown[pad][lane] || keyboardHeld(lane, pad);
                fill(r, tile, 343, 100, 82, on ? SDL_Color{58, 100, 102, 255} : SDL_Color{10, 25, 38, 255});
                outline(r, tile, 343, 100, 82, on ? lime : SDL_Color{52, 77, 90, 255});
                arrows->draw(currentPlayer().style, tile + 50, 383, 0.9f, lane, on ? laneColors[lane] : quiet);
                text(r, tile + 25, 441, 1, quiet, directions[lane]);
            }
        }
        if (pads.learningPad() >= 0)
            text(r, 64, 526, 2, lime, "Pad " + number(pads.learningPad() + 1)
                 + " / Step on " + directions[pads.learningLane()]);
        else {
            const auto [x, y, w, h] = padSwapButton;
            panel(r, x, y, w, h, false);
            outline(r, x, y, w, h, {71, 108, 141, 255});
            centeredText(r, x + w / 2, y + 7, 1.65f, ink, "Swap pads");
            centeredText(r, x + w / 2, y + 31, 1.05f, quiet, "Hold Start");
            float progress{};
            for (const auto started : startStarted) {
                if (started && *started <= menuFrame)
                    progress = std::max(progress, std::min(1.0f, static_cast<float>(menuFrame - *started) / menuHoldTime));
            }
            if (progress > 0) fill(r, x, y + h - 3, w * progress, 3, selection);
        }
        text(r, 64, 575, 1, quiet, pads.message());
    }

    Options opt;
    const Library& library;
    fs::path settings;
    Pads pads;
    KeyboardBindings keyboard;
    SongBrowser browser;
    struct SongSyncBrowseState {
        BrowseSelection selection;
        SongFilters filters;
        int primaryPad;
        bool joined;
    };
    std::optional<SongSyncBrowseState> beforeSongSync;
    std::optional<SongRecords> records;
    std::optional<ReplayStore> replays;
    std::unordered_map<const Song*, std::optional<std::uint64_t>> favoriteRecordings;
    std::unordered_map<std::string, FavoriteRecordings> profileFavorites;
    FavoriteRecordings browseFavorites;
    const Song* gradeSong{};
    std::array<std::string, 2> gradeProfiles;
    std::vector<std::array<std::optional<Result>, 2>> chartGrades;
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window{nullptr, SDL_DestroyWindow};
    std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)> renderer{nullptr, SDL_DestroyRenderer};
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> logo{nullptr, SDL_DestroyTexture};
    std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> splashLogo{nullptr, SDL_DestroyTexture};
    std::optional<UiFont> font;
    std::optional<Arrows> arrows;
    SongPreview songPreview;
    MenuAudio menuAudio;
    Song lessonBeatSong;
    std::unique_ptr<Play> play, review;
    std::unique_ptr<CalibrationRun> calibration;
    std::optional<OffsetEstimate> refinementEstimate;
    struct SongOffsetEditor {
        std::uint64_t recording{};
        int saved{}, draft{}, row{};
        std::optional<int> suggestion;
        MenuSpring focus;
    };
    std::optional<SongOffsetEditor> songOffsetEditor;
    std::optional<int> savedSongOffset;
    std::size_t songIndex{};
    std::array<std::array<std::size_t, 2>, 3> levels{};
    ChartStyle preferredStyle{ChartStyle::single};
    std::array<std::optional<int>, 2> preferredMeters;
    std::optional<int> preferredCouplesMeter;
    std::array<std::optional<ScrollSpeed>, 2> songSpeedOverride;
    struct LaunchOptions {
        std::array<ScrollSpeed, 2> speed;
        std::array<MenuSpring, 2> speedFocus, rowFocus;
        int tempo{normalTempo};
        MenuSpring tempoFocus;
    };
    std::optional<LaunchOptions> launchOptions;
    std::array<bool, 2> confirmed{};
    struct ScreenTransition {
        Uint64 duration{};
        std::optional<Uint64> began;
        std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)> frame{nullptr, SDL_DestroyTexture};
        std::function<void()> launch;
        bool celebrateCombo{};
        Uint64 celebrationTime() const { return celebrateCombo ? perfectComboTime : 0; }
    };
    std::optional<ScreenTransition> screenTransition;
    std::array<std::array<bool, padControlCount>, 2> unreadyPadPresses{};
    std::array<MenuSpring, 2> chartFocus;
    struct CachedStats { const Chart* chart{}; ChartStats counts; ChartIntensity intensity; double peakBpm{}; };
    std::array<CachedStats, 2> chartStatsCache;
    std::array<PlayerOptions, 2> players{};
    Skill learningFocus{Skill::panels};
    MenuSpring learningColumnScroll;
    std::array<MenuSpring, learningColumns.size()> learningRowScroll;
    float learningWheelDistance{};
    Library bundledLessonLibrary;
    std::array<std::optional<LessonRecording>, lessonCount> lessonRecordings;
    std::unordered_map<std::string, std::array<std::optional<ScrollSpeed>, lessonCount>> lessonSpeedOverrides;
    std::array<LearningProgress, 2> lessonProgress;
    std::array<LearningUnlocks, 2> manualLearningUnlocks;
    struct ColumnUnlockPrompt {
        int column, pad, row{};
        bool confirming{};
    };
    std::optional<ColumnUnlockPrompt> columnUnlockPrompt;
    std::array<LessonResult, 2> lessonAttempts{};
    std::array<bool, 2> lessonBest{};
    std::array<std::optional<DancerPicker>, 2> dancerPickers;
    std::optional<int> nameKeyboardPad;
    SDL_Keycode ignoredNameTextKey{};
    MenuScreen screen{MenuScreen::splash};
    PlayMode mode{PlayMode::solo}, playbackMode{PlayMode::solo};
    FailMode failMode{FailMode::immediate};
    int offset{}, primaryPad{}, activePad{}, menuPad{};
    bool padScreen{}, joined{}, results{}, vsync{}, running{true}, background{true}, windowFocused{true};
    int homeRow{}, reviewAction{}, quickRow{};
    SettingRow settingsRow{SettingRow::clicks};
    Uint64 menuFrame{};
    MenuSpring homeFocus, settingsFocus, quickFocus, previewOpen, browserFocus, reviewFocus, playMenuFocus;
    std::array<MenuSpring, 3> browserWheels;
    bool filtersHighlighted{};
    struct FilterEditor {
        int row{};
        std::array<int, filterRows.size()> choices{};
        MenuSpring focus;
        std::array<MenuSpring, filterRows.size()> options;
    };
    std::optional<FilterEditor> filterEditor;
    std::array<MenuSpring, 5> optionMotion;
    bool quick{}, practicePicker{}, practiceFinished{};
    std::vector<Microseconds> practiceMisses;
    std::array<std::vector<Microseconds>, 2> practiceMissesByPlayer;
    std::optional<std::vector<float>> practicePcm;
    Microseconds practicePoint{};
    int practiceSpeed{normalTempo}, playMenuChoice{};
    std::array<bool, SDL_SCANCODE_COUNT> keys{};
    std::array<std::array<bool, 4>, 2> padDown{};
    struct DirectionHold {
        ScrollArea area;
        int lane;
        SDL_Scancode key;
        Uint64 moveAt, firstRepeatAt;
        bool pending;
    };
    std::array<std::optional<DirectionHold>, 2> directionHolds;
    std::array<bool, SDL_SCANCODE_COUNT> menuKeyPresses{};
    std::array<std::array<MenuPadPress, 4>, 2> menuPadPresses{};
    std::array<Uint64, 2> lastPadStart{};
    std::array<std::optional<Uint64>, 2> selectStarted, startStarted;
    std::array<bool, 2> padChord{};
    struct ControlMenu {
        int row{}, column{};
        MenuSpring rowMotion, columnMotion;
        bool keyboardCapture{};
        std::string message;
    };
    std::optional<ControlMenu> controlMenu;
    std::string message;
};

}  // namespace

int main(int argc, char* argv[])
{
    fs::path bundleParent;
#ifdef __APPLE__
    if (argc < 2) bundleParent = macBundleParent();
#endif
    const bool bundleLaunch = !bundleParent.empty();
    if (argc >= 2 && std::string_view(argv[1]) == "--help") {
        usage();
        return 0;
    }
    if (argc >= 2 && std::string_view(argv[1]) == "--ffmpeg-licenses") {
        printFFmpegLicenses(std::cout);
        return 0;
    }
    const std::unique_ptr<void, void(*)(void*)> sdl(reinterpret_cast<void*>(1), [](void*) { SDL_Quit(); });
    try {
        auto options = parseOptions(argc, argv);
        if (!options.profile.empty() && !validProfile(options.profile))
            throw std::runtime_error("Use 1-32 letters, digits, spaces, hyphens, or underscores for a dancer name");
        if (options.path.empty() && (options.list || !options.song.empty() || options.quitAfter) && !bundleLaunch)
            throw std::runtime_error("Provide a song folder or simfile");
        if (options.calibrateAudio && (options.list || !options.song.empty() || options.quitAfter))
            throw std::runtime_error("Start audio calibration as a separate session");
        SDL_SetAppMetadata(appName, nullptr, "ninja.dancing.game");
        const auto settings = settingsFolder();
        if (options.cache.empty()) options.cache = settings / "songs.sqlite3";
        constexpr auto subsystems = SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD;
        Library library;
#ifdef __APPLE__
        if (bundleLaunch) {
            verify(SDL_Init(subsystems), "Initialize SDL");
            auto selected = loadMacSongLibrary(bundleParent, settings, options.cache);
            if (!selected) return 0;
            library = std::move(*selected);
        }
#endif
        if (!options.path.empty()) library = loadLibrary(options.path, options.cache, probeAudioDuration);
        std::cout << "library songs=" << library.songs.size() << " parsed=" << library.parsed
                  << " reused=" << library.reused << " warnings=" << library.warnings.size() << std::endl;
        if (options.list || library.songs.empty()) {
            for (const auto& warning : library.warnings) std::cerr << warning << '\n';
            for (const auto& song : library.songs) {
                const auto listSong = [&](const std::string& pack) {
                    std::cout << pack << " / " << song.title << (song.video.empty() ? "" : " [video]") << ':';
                    for (const auto& chart : song.charts)
                        std::cout << ' ' << chartStyleName(chart.style) << '/' << chart.difficulty << ' ' << chart.meter;
                    std::cout << '\n';
                };
                listSong(song.pack);
                for (const auto& pack : song.otherPacks) listSong(pack);
            }
        }
        if (options.list) return library.songs.empty() ? 1 : 0;
        if (!bundleLaunch) verify(SDL_Init(subsystems), "Initialize SDL");
        return App(std::move(options), library, settings).run();
    } catch (const std::exception& error) {
        std::cerr << "dancing-ninja: " << error.what() << '\n';
        if (bundleLaunch) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, appName, error.what(), nullptr);
        return 1;
    }
}

