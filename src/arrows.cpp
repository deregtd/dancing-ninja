#include "arrows.hpp"
#include "media.hpp"
#include "path.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <span>
#include <stdexcept>

namespace dancing_ninja {
namespace {

constexpr char defaultArrowPack[] = "Note";
constexpr int noteTile = 128;
constexpr int noteFrames = 8;
constexpr int noteColors = 8;
constexpr float noteFlashScale = 72.0f / 64.0f;

// An original faceted silhouette. Texture space is centered on the receptor.
constexpr std::array chisel{
    SDL_FPoint{0, -55}, SDL_FPoint{48, -10}, SDL_FPoint{50, 2}, SDL_FPoint{39, 10},
    SDL_FPoint{28, 10}, SDL_FPoint{23, 40}, SDL_FPoint{0, 52}, SDL_FPoint{-23, 40},
    SDL_FPoint{-28, 10}, SDL_FPoint{-39, 10}, SDL_FPoint{-50, 2}, SDL_FPoint{-48, -10}
};

constexpr std::array beacon{
    SDL_FPoint{-4, -52}, SDL_FPoint{4, -52}, SDL_FPoint{51, -7}, SDL_FPoint{53, 0},
    SDL_FPoint{48, 8}, SDL_FPoint{42, 11}, SDL_FPoint{23, 11}, SDL_FPoint{23, 43},
    SDL_FPoint{19, 49}, SDL_FPoint{12, 52}, SDL_FPoint{-12, 52}, SDL_FPoint{-19, 49},
    SDL_FPoint{-23, 43}, SDL_FPoint{-23, 11}, SDL_FPoint{-42, 11}, SDL_FPoint{-48, 8},
    SDL_FPoint{-53, 0}, SDL_FPoint{-51, -7}
};

float signedDistance(std::span<const SDL_FPoint> shape, float x, float y)
{
    bool inside = false;
    float nearestSquared = 20'000;
    for (std::size_t i = 0; i < shape.size(); ++i) {
        const auto a = shape[i];
        const auto b = shape[(i + 1) % shape.size()];
        const auto dx = b.x - a.x;
        const auto dy = b.y - a.y;
        const auto t = std::clamp(((x - a.x) * dx + (y - a.y) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
        const auto px = x - a.x - t * dx;
        const auto py = y - a.y - t * dy;
        nearestSquared = std::min(nearestSquared, px * px + py * py);
        if ((a.y > y) != (b.y > y) && x < a.x + (y - a.y) * dx / dy) inside = !inside;
    }
    return (inside ? 1 : -1) * std::sqrt(nearestSquared);
}

std::uint8_t byte(float value)
{
    return static_cast<std::uint8_t>(std::clamp(value, 0.0f, 255.0f));
}

struct Pixel {
    float light{}, opacity{};
};

template <class Draw>
SDL_Texture* bake(SDL_Renderer* renderer, int width, int height, Draw draw)
{
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> pixels(
        SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32), SDL_DestroySurface);
    if (!pixels) throw std::runtime_error(SDL_GetError());

    for (int row = 0; row < height; ++row) {
        auto* out = static_cast<std::uint8_t*>(pixels->pixels) + row * pixels->pitch;
        for (int col = 0; col < width; ++col) {
            const auto pixel = draw(col - width / 2.0f + 0.5f, row - height / 2.0f + 0.5f);
            out[col * 4] = out[col * 4 + 1] = out[col * 4 + 2] = byte(pixel.light);
            out[col * 4 + 3] = byte(pixel.opacity * 255);
        }
    }
    auto* texture = SDL_CreateTextureFromSurface(renderer, pixels.get());
    if (!texture) throw std::runtime_error(SDL_GetError());
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
    return texture;
}

SDL_Texture* bakeArrow(SDL_Renderer* renderer, ArrowStyle style, ArrowFace face)
{
    return bake(renderer, 120, 120, [=](float x, float y) {
        const bool rounded = style == ArrowStyle::beacon;
        const std::span<const SDL_FPoint> outline = rounded ? std::span<const SDL_FPoint>(beacon)
                                                           : std::span<const SDL_FPoint>(chisel);
        const float edge = signedDistance(outline, x, y);
        float opacity = std::clamp(edge + 2.25f, 0.0f, 1.0f);
        if (edge < 1.5f) return Pixel{20, opacity};
        if (face == ArrowFace::receptor)
            return Pixel{edge < 5.5f ? 236.0f : 64.0f, edge < 5.5f ? opacity : 0.55f};
        if (face == ArrowFace::contrast)
            return Pixel{edge < 7 ? 92.0f : 253.0f, opacity};
        if (edge < 5) return Pixel{250, opacity};
        float light = (rounded ? 214 : 206) - y * 0.45f;
        if (rounded && std::abs(x) < 6 && y > -7 && y < 37) light = 252 - y * 0.65f;
        if (!rounded && x < y * 0.36f) light -= 36;
        if (!rounded && edge < 11 && y < 2) light += 20;
        return Pixel{light, opacity};
    });
}

void modulate(SDL_Texture* texture, SDL_Color tint)
{
    SDL_SetTextureColorMod(texture, tint.r, tint.g, tint.b);
    SDL_SetTextureAlphaMod(texture, tint.a);
}

constexpr SDL_Color white{255, 255, 255, 255};
// These StepMania sprites face Down.
constexpr std::array<double, 4> noteAngles{90, 0, 180, -90};

double phase(double cycles) { return cycles - std::floor(cycles); }

void noteSprite(SDL_Renderer* renderer, SDL_Texture* texture, float x, float y, float size, int lane,
                SDL_Color tint = white, SDL_BlendMode blend = SDL_BLENDMODE_BLEND, const SDL_FRect* source = nullptr)
{
    const SDL_FRect destination{x - size / 2, y - size / 2, size, size};
    modulate(texture, tint);
    SDL_SetTextureBlendMode(texture, blend);
    SDL_RenderTextureRotated(renderer, texture, source, &destination, noteAngles[lane % 4], nullptr, SDL_FLIP_NONE);
}

}  // namespace

const char* skinName(Noteskin skin)
{
    switch (skin) {
    case Noteskin::rhythm: return "Classic Note";
    case Noteskin::extended: return "Extended Note";
    case Noteskin::direction: return "Direction";
    case Noteskin::highContrast: return "High contrast";
    }
    return "Classic Note";
}

SDL_Color noteColor(Noteskin skin, const Note& note)
{
    constexpr SDL_Color red{255, 66, 70, 255};
    constexpr SDL_Color blue{82, 153, 255, 255};
    constexpr SDL_Color yellow{255, 218, 62, 255};
    constexpr SDL_Color green{107, 240, 96, 255};
    constexpr std::array<SDL_Color, 9> extended{{
        red, blue, {208, 123, 255, 255}, yellow, {255, 131, 192, 255},
        {255, 157, 63, 255}, {102, 224, 231, 255}, green, {179, 194, 208, 255}
    }};
    constexpr std::array<SDL_Color, 4> directions{{
        {109, 230, 255, 255}, {187, 246, 103, 255}, {249, 193, 107, 255}, {250, 131, 142, 255}
    }};
    if (skin == Noteskin::highContrast) return {248, 252, 255, 255};
    if (skin == Noteskin::direction) return directions[note.lane % 4];
    if (skin == Noteskin::extended) return extended[static_cast<int>(note.subdivision)];
    switch (note.subdivision) {
    case Subdivision::quarter: return red;
    case Subdivision::eighth: return blue;
    case Subdivision::sixteenth: return yellow;
    default: return green;
    }
}

Noteskin loadNoteskin(const std::filesystem::path& file)
{
    std::ifstream input(file);
    std::string value;
    std::getline(input, value);
    for (const auto skin : {Noteskin::rhythm, Noteskin::extended, Noteskin::direction, Noteskin::highContrast}) {
        if (value == skinName(skin)) return skin;
    }
    return Noteskin::rhythm;
}

const std::string& Arrows::styleName(ArrowStyle style) const
{
    return artwork_[static_cast<int>(style)].name;
}

ArrowStyle Arrows::defaultStyle() const
{
    const auto match = std::ranges::find(artwork_, defaultArrowPack, &Artwork::name);
    return match == artwork_.end() ? ArrowStyle::beacon : static_cast<ArrowStyle>(match - artwork_.begin());
}

ArrowStyle Arrows::loadStyle(const std::filesystem::path& file) const
{
    std::ifstream input(file);
    std::string value;
    std::getline(input, value);
    const auto match = std::ranges::find(artwork_, value, &Artwork::name);
    return match == artwork_.end() ? defaultStyle() : static_cast<ArrowStyle>(match - artwork_.begin());
}

ArrowStyle Arrows::nextStyle(ArrowStyle style, int direction) const
{
    const int count = static_cast<int>(artwork_.size());
    return static_cast<ArrowStyle>((static_cast<int>(style) + direction + count) % count);
}

Arrows::Arrows(SDL_Renderer* renderer, const std::filesystem::path& packs) : renderer_(renderer), artwork_(2)
{
    for (const auto style : {ArrowStyle::beacon, ArrowStyle::chisel}) {
        auto& assets = artwork_[static_cast<int>(style)];
        const bool rounded = style == ArrowStyle::beacon;
        assets.name = rounded ? "Beacon" : "Chisel";
        assets.note.reset(bakeArrow(renderer, style, ArrowFace::note));
        assets.receptor.reset(bakeArrow(renderer, style, ArrowFace::receptor));
        assets.contrast.reset(bakeArrow(renderer, style, ArrowFace::contrast));
        const auto band = [rounded](float x, float y) {
            const float dist = std::abs(x);
            const float edge = y > 0
                ? (rounded ? 15 - std::hypot(x, y) : 15 - dist - y * 0.85f) : 15 - dist;
            float light = rounded ? 163 : 138;
            if (dist < (rounded ? 3 : 5)) light = rounded ? 239 : 207;
            if (edge > 1.5f && edge < 4) light = 245;
            if (edge <= 1.5f) light = 25;
            return Pixel{light, std::clamp(edge + 0.5f, 0.0f, 1.0f)};
        };
        assets.body.reset(bake(renderer, 32, 1, band));
        assets.cap.reset(bake(renderer, 32, 38, band));
    }
    const auto loadTexture = [&](const auto& path, int atlasWidth = 0, int atlasHeight = 0, bool neutral = false) {
        std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> pixels(
            decodeSpriteSheet(path, atlasWidth, atlasHeight), SDL_DestroySurface);
        if (neutral) {
            // Retain alpha and shading when the player selects a custom palette.
            for (int y = 0; y < pixels->h; ++y) {
                auto* pixel = static_cast<std::uint8_t*>(pixels->pixels) + y * pixels->pitch;
                for (int x = 0; x < pixels->w; ++x, pixel += 4)
                    pixel[0] = pixel[1] = pixel[2] = std::max({pixel[0], pixel[1], pixel[2]});
            }
        }
        Texture texture(SDL_CreateTextureFromSurface(renderer_, pixels.get()), SDL_DestroyTexture);
        if (!texture) throw std::runtime_error(SDL_GetError());
        SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(texture.get(), SDL_SCALEMODE_LINEAR);
        return texture;
    };
    if (const auto* base = SDL_GetBasePath()) {
        const auto folder = fromUtf8(base) / "noteskins" / defaultArrowPack;
        if (std::filesystem::is_directory(folder)) {
            try {
                const auto hold = [&](const std::string& name) {
                    const auto down = "Down " + name;
                    return NoteHold{
                        loadTexture(folder / (down + " Head Active.png")),
                        {loadTexture(folder / (down + " Body Inactive (doubleres).png")),
                         loadTexture(folder / (down + " BottomCap Inactive (doubleres).png"), 128, 64)},
                        {loadTexture(folder / (down + " Body Active (doubleres).png")),
                         loadTexture(folder / (down + " BottomCap Active (doubleres).png"), 128, 64)},
                        loadTexture(folder / ("Left " + name + " BottomCap Active.png")),
                        loadTexture(folder / ("Up " + name + " BottomCap Active.png"))
                    };
                };
                const auto tapSheet = folder / "_Down Tap Note 8x8 (doubleres).png";
                Artwork art;
                art.name = defaultArrowPack;
                art.stepManiaNote.emplace(NotePack{
                    loadTexture(tapSheet, noteTile * noteFrames, noteTile * noteColors),
                    loadTexture(tapSheet, noteTile * noteFrames, noteTile * noteColors, true),
                    loadTexture(folder / "_Down Tap Receptor (doubleres).png"),
                    loadTexture(folder / "_Down Tap Flash.png"),
                    loadTexture(folder / "Down Tap Explosion Bright.png"),
                    loadTexture(folder / "Down Tap Explosion Dim.png"),
                    hold("Hold"), hold("Roll")
                });
                std::cout << "arrow_pack name=" << std::quoted(art.name)
                          << " tap_frames=" << noteFrames << " beat_animated=1" << std::endl;
                artwork_.push_back(std::move(art));
            } catch (const std::exception& error) {
                std::cerr << "Bundled " << defaultArrowPack << ": " << error.what() << '\n';
            }
        }
    }
    if (packs.empty() || !std::filesystem::is_directory(packs)) return;
    std::vector<std::filesystem::path> folders;
    for (const auto& folder : std::filesystem::directory_iterator(packs)) {
        if (folder.is_directory()) folders.push_back(folder.path());
    }
    std::ranges::sort(folders);
    const auto sheet = [&](const auto& dir, const char* name) {
        const auto png = dir / (std::string(name) + ".png");
        const auto path = std::filesystem::exists(png) ? png : dir / (std::string(name) + ".bmp");
        return loadTexture(path);
    };
    for (const auto& folder : folders) {
        try {
            Artwork art;
            art.name = toUtf8(folder.filename());
            if (std::ranges::find(artwork_, art.name, &Artwork::name) != artwork_.end()) continue;
            std::ifstream config(folder / "fps.txt");
            art.fps = 12;
            int value{};
            if (config >> value) art.fps = std::clamp(value, 1, 60);
            art.note = sheet(folder, "tap");
            art.receptor = sheet(folder, "receptor");
            art.body = sheet(folder, "hold-body");
            art.cap = sheet(folder, "hold-tail");
            std::cout << "arrow_pack name=" << std::quoted(art.name)
                      << " tap_frames=" << art.note->w / art.note->h
                      << " receptor_frames=" << art.receptor->w / art.receptor->h
                      << " hold_body_frames=" << art.body->w / art.body->h
                      << " hold_tail_frames=" << art.cap->w / art.cap->h
                      << " fps=" << art.fps << std::endl;
            artwork_.push_back(std::move(art));
        } catch (const std::exception& error) {
            std::cerr << "Arrow pack " << toUtf8(folder.filename()) << ": " << error.what() << '\n';
        }
    }
}

SDL_FRect Arrows::frameOf(const Artwork& artwork, const SDL_Texture* texture) const
{
    const int frames = texture->w / texture->h;
    const auto frame = (now_ / 1'000'000 * artwork.fps / 1000) % frames;
    const float size = static_cast<float>(texture->h);
    return {frame * size, 0, size, size};
}

void Arrows::draw(ArrowStyle style, float x, float y, float scale, int lane, SDL_Color tint, ArrowFace face) const
{
    constexpr std::array<double, 4> angles{-90, 180, 0, 90};
    const auto& assets = artwork_[static_cast<int>(style)];
    if (const auto& art = assets.stepManiaNote) {
        if (face == ArrowFace::receptor) receptor(style, x, y, scale, lane, tint, false, previewBeat());
        else noteTap(art->neutralTaps.get(), x, y, scale, lane, 0, tint, previewBeat());
        return;
    }
    auto* texture = face == ArrowFace::receptor ? assets.receptor.get()
        : face == ArrowFace::contrast && assets.contrast ? assets.contrast.get() : assets.note.get();
    modulate(texture, tint);
    const float size = baseSize * scale;
    const SDL_FRect destination{x - size / 2, y - size / 2, size, size};
    const auto source = assets.fps ? frameOf(assets, texture) : SDL_FRect{};
    SDL_RenderTextureRotated(renderer_, texture, assets.fps ? &source : nullptr, &destination,
                             angles[lane % 4], nullptr, SDL_FLIP_NONE);
}

void Arrows::noteTap(SDL_Texture* texture, float x, float y, float scale, int lane, int color,
                     SDL_Color tint, double beat) const
{
    const int frame = std::min(static_cast<int>(phase(beat / 2) * noteFrames), noteFrames - 1);
    const float tile = noteTile;
    const SDL_FRect source{tile * frame, tile * color, tile, tile};
    noteSprite(renderer_, texture, x, y, baseSize * scale, lane, tint, SDL_BLENDMODE_BLEND, &source);
}

void Arrows::tap(ArrowStyle style, Noteskin palette, const Note& note, float x, float y, float scale, double beat) const
{
    const auto& art = artwork_[static_cast<int>(style)].stepManiaNote;
    if (!art) {
        draw(style, x, y, scale, note.lane, noteColor(palette, note),
             palette == Noteskin::highContrast ? ArrowFace::contrast : ArrowFace::note);
        return;
    }
    const bool originalColors = palette == Noteskin::rhythm;
    const int color = originalColors ? std::min(static_cast<int>(note.subdivision), noteColors - 1) : 0;
    noteTap(originalColors ? art->taps.get() : art->neutralTaps.get(), x, y, scale, note.lane,
            color, originalColors ? white : noteColor(palette, note), beat);
}

void Arrows::receptor(ArrowStyle style, float x, float y, float scale, int lane, SDL_Color tint, bool held,
                      double beat, Microseconds pressAge) const
{
    const auto& art = artwork_[static_cast<int>(style)].stepManiaNote;
    if (!art) {
        draw(style, x, y, scale, lane, tint, held ? ArrowFace::note : ArrowFace::receptor);
        return;
    }
    const float press = pressAge < 0 ? 1.0f : std::min(pressAge / 120'000.0f, 1.0f);
    const float size = baseSize * scale * (0.85f + 0.15f * press);
    noteSprite(renderer_, art->receptor.get(), x, y, size, lane);
    const auto pulse = byte(255 * std::max(0.0, 1.0 - phase(beat + 0.05) / 0.2));
    noteSprite(renderer_, art->receptor.get(), x, y, size, lane, {255, 255, 255, pulse}, SDL_BLENDMODE_ADD);
    if (held)
        noteSprite(renderer_, art->press.get(), x, y, size * 70 / 64, lane,
                   {255, 255, 255, 153}, SDL_BLENDMODE_ADD);
}

void Arrows::hold(ArrowStyle style, Noteskin palette, const Note& note, float x, float head, float tail,
                  float scale, float bottom, bool active, double beat) const
{
    const auto& assets = artwork_[static_cast<int>(style)];
    if (const auto& art = assets.stepManiaNote) {
        const auto& hold = note.roll ? art->roll : art->hold;
        const auto& sprites = active ? hold.active : hold.inactive;
        const float size = baseSize * scale;
        const auto section = [&](SDL_Texture* texture, float top, float y, float height, float fullHeight) {
            const float sourceScale = texture->h / fullHeight;
            const SDL_FRect source{0, (y - top) * sourceScale, static_cast<float>(texture->w), height * sourceScale};
            const SDL_FRect destination{x - size / 2, y, size, height};
            SDL_RenderTexture(renderer_, texture, &source, &destination);
        };
        // Anchor the repeated body at the cap so it stays joined while scrolling.
        const float top = std::max(head, -size);
        const float bodyEnd = std::min(tail, bottom);
        for (float y = top; y < bodyEnd;) {
            const float left = std::fmod(tail - y, size);
            const float visible = left < 0.01f ? size : left;
            const float next = std::min(y + visible, bodyEnd);
            if (next <= y) break;
            section(sprites.body.get(), y + visible - size, y, next - y, size);
            y = next;
        }
        const int lane = note.lane % 4;
        auto* cap = sprites.cap.get();
        if (lane == 0) cap = hold.leftCap.get();
        if (lane == 2) cap = hold.upCap.get();
        const float capHeight = size * cap->h / cap->w;
        const float capTop = std::max(tail, top);
        const float capEnd = std::min(tail + capHeight, bottom);
        if (capEnd > capTop) {
            modulate(cap, active || (lane != 0 && lane != 2) ? white : SDL_Color{128, 128, 128, 128});
            section(cap, tail, capTop, capEnd - capTop, capHeight);
        }
        noteSprite(renderer_, hold.head.get(), x, head, size, note.lane,
                   active ? white : SDL_Color{128, 128, 128, 255});
        return;
    }
    tail = std::min(tail, bottom);
    if (tail > head) {
        auto tint = noteColor(palette, note);
        const float width = style == ArrowStyle::beacon ? 30 : 24;
        tint.a = active ? 255 : 192;
        modulate(assets.body.get(), tint);
        const SDL_FRect body{x - width / 2, head, width, tail - head};
        const auto bodyFrame = assets.fps ? frameOf(assets, assets.body.get()) : SDL_FRect{};
        SDL_RenderTexture(renderer_, assets.body.get(), assets.fps ? &bodyFrame : nullptr, &body);
        modulate(assets.cap.get(), tint);
        const SDL_FRect src = assets.fps ? frameOf(assets, assets.cap.get()) : SDL_FRect{0, 19, 32, 19};
        const SDL_FRect cap{x - width / 2, tail, width, width * 19 / 32};
        SDL_RenderTexture(renderer_, assets.cap.get(), &src, &cap);
    }
    tap(style, palette, note, x, head, scale, beat);
}

void Arrows::hitFlash(ArrowStyle style, float x, float y, float scale, int lane,
                      Judgment judgment, Microseconds age) const
{
    const auto& art = artwork_[static_cast<int>(style)].stepManiaNote;
    if (!art || age < 0 || age >= 150'000) return;
    constexpr SDL_Color yellow{255, 240, 100, 230};
    const float size = baseSize * scale * noteFlashScale;
    if (judgment == Judgment::marvelous || judgment == Judgment::ok) {
        if (age < 100'000)
            noteSprite(renderer_, art->brightFlash.get(), x, y, size * (0.7f + age / 400'000.0f),
                       lane, judgment == Judgment::ok ? yellow : SDL_Color{255, 255, 255, 230}, SDL_BLENDMODE_ADD);
        return;
    }
    if (judgment < Judgment::perfect || judgment > Judgment::good) return;
    const float fraction = age / 150'000.0f;
    constexpr std::array colors{yellow, SDL_Color{63, 255, 63, 230}, SDL_Color{62, 255, 191, 230}};
    auto tint = colors[static_cast<int>(judgment) - static_cast<int>(Judgment::perfect)];
    tint.a = byte(230 * (1 - fraction));
    noteSprite(renderer_, art->dimFlash.get(), x, y, size * (1 + 0.25f * fraction), lane, tint, SDL_BLENDMODE_ADD);
    if (judgment == Judgment::perfect && age < 83'333)
        noteSprite(renderer_, art->brightFlash.get(), x, y,
                   size * (0.54f + 0.16f * std::min(1.0f, age / 50'000.0f)), lane, white, SDL_BLENDMODE_ADD);
}

void Arrows::holdFlash(ArrowStyle style, float x, float y, float scale, int lane, Microseconds age) const
{
    const auto& art = artwork_[static_cast<int>(style)].stepManiaNote;
    if (!art || age < 0) return;
    constexpr Microseconds interval = 66'667;
    for (auto pulse = age % interval; pulse <= age && pulse < 150'000; pulse += interval) {
        const float progress = pulse / 150'000.0f;
        noteSprite(renderer_, art->dimFlash.get(), x, y, baseSize * scale * noteFlashScale * (1 + 0.25f * progress),
                   lane, {255, 240, 100, byte(230 * (1 - progress))}, SDL_BLENDMODE_ADD);
    }
}

}  // namespace dancing_ninja
