#include "ui_font.hpp"

#include "path.hpp"
#include "utf8.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace dancing_ninja {
namespace {

constexpr char property[] = "dancing-ninja.ui-font";
constexpr int maxPixelEm = 512;

SDL_FPoint renderPixelScale(SDL_Renderer* renderer)
{
    SDL_FPoint scale{1, 1};
    SDL_GetRenderScale(renderer, &scale.x, &scale.y);

    int width{}, height{};
    SDL_RendererLogicalPresentation mode{};
    if (SDL_GetRenderLogicalPresentation(renderer, &width, &height, &mode) &&
        mode != SDL_LOGICAL_PRESENTATION_DISABLED && width > 0 && height > 0) {
        SDL_FRect presentation{};
        SDL_GetRenderLogicalPresentationRect(renderer, &presentation);
        scale.x *= presentation.w / width;
        scale.y *= presentation.h / height;
    }
    return scale;
}

}  // namespace

struct UiFont::FontCache {
    static constexpr int pageSize = 1024;
    static constexpr std::size_t maxPages = 8;
    using Texture = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;

    struct Glyph {
        std::uint32_t codepoint;
        FT_Face face;
        FT_UInt index;
        float advance, top, bottom;
    };

    struct Bitmap {
        SDL_Rect rect{};
        int left{}, top{};
        SDL_Texture* atlas{};
    };

    struct Page {
        Texture texture{nullptr, SDL_DestroyTexture};
        int x{}, y{}, lineHeight{};

        std::optional<SDL_Rect> place(int width, int height)
        {
            if (x + width > pageSize) {
                x = 0;
                y += lineHeight;
                lineHeight = 0;
            }
            if (y + height > pageSize) return {};
            const SDL_Rect box{x, y, width, height};
            x += width;
            lineHeight = std::max(lineHeight, height);
            return box;
        }
    };

    struct Typeface {
        explicit Typeface(std::string file) : file(std::move(file)) {}

        FT_Face open(FT_Library library)
        {
            if (tried) return face.get();
            tried = true;
            FT_Face font{};
            std::size_t bytes{};
            data.reset(SDL_LoadFile(file.c_str(), &bytes));
            if (data && !FT_New_Memory_Face(library, static_cast<const FT_Byte*>(data.get()),
                                           static_cast<FT_Long>(bytes), 0, &font))
                face.reset(font);
            if (!face) std::cerr << "Could not load UI font " << file << '\n';
            return face.get();
        }

        std::string file;
        bool tried{};
        std::unique_ptr<void, decltype(&SDL_free)> data{nullptr, SDL_free};
        std::unique_ptr<FT_FaceRec_, decltype(&FT_Done_Face)> face{nullptr, FT_Done_Face};
    };

    FontCache(SDL_Renderer* renderer, const std::filesystem::path& folder)
        : renderer(renderer),
          fonts{Typeface(toUtf8(folder / "BarlowSemiCondensed-SemiBold.ttf")),
                Typeface(toUtf8(folder / "NotoSansCJKjp-Medium.otf")),
                Typeface(toUtf8(folder / "NotoSansMath-Regular.ttf"))}
    {
        FT_Library engine{};
        if (FT_Init_FreeType(&engine)) throw std::runtime_error("Could not initialize FreeType");
        library.reset(engine);
        if (!fonts.front().open(library.get())) throw std::runtime_error("Could not load the primary UI font");
        glyph('?');
    }

    const Glyph& glyph(std::uint32_t codepoint)
    {
        if (const auto found = glyphs.find(codepoint); found != glyphs.end()) return found->second;
        for (auto& font : fonts) {
            if (const auto face = font.open(library.get())) {
                const auto index = FT_Get_Char_Index(face, codepoint);
                if (!index || FT_Load_Glyph(face, index, FT_LOAD_NO_SCALE)) continue;
                const auto& metrics = face->glyph->metrics;
                const float units = face->units_per_EM;
                // Keep layout stable when the physical pixel size and hinting change.
                return glyphs.emplace(codepoint, Glyph{
                    codepoint, face, index, metrics.horiAdvance / units,
                    -metrics.horiBearingY / units, (metrics.height - metrics.horiBearingY) / units
                }).first->second;
            }
        }
        if (codepoint == '?') throw std::runtime_error("Missing replacement glyph in UI fonts");
        return glyphs.emplace(codepoint, glyphs.at('?')).first->second;
    }

    std::vector<const Glyph*> layout(std::string_view text, std::size_t limit)
    {
        std::vector<const Glyph*> result;
        result.reserve(std::min(limit, text.size()));
        while (!text.empty() && result.size() < limit) {
            const auto codepoint = readUtf8(text);
            if (codepoint < 32 || codepoint == 127 || (codepoint >= 0xfe00 && codepoint <= 0xfe0f)) continue;
            result.push_back(&glyph(codepoint == invalidUtf8 ? 0xfffd : codepoint));
        }
        if (!text.empty() && !result.empty()) result.back() = &glyph(0x2026);
        return result;
    }

    Bitmap bitmap(const Glyph& glyph, int pixelEm, const auto& flush)
    {
        const auto key = (static_cast<std::uint64_t>(pixelEm) << 32) | glyph.codepoint;
        if (const auto found = bitmaps.find(key); found != bitmaps.end()) return found->second;

        // An upload may recycle the page referenced by the caller's pending quads.
        flush();
        auto* face = glyph.face;
        if (face->size->metrics.y_ppem != pixelEm && FT_Set_Pixel_Sizes(face, 0, pixelEm)) return {};
        // Fit vertical stems to the pixel grid so adjacent strokes stay distinct at small sizes.
        constexpr auto flags = FT_LOAD_RENDER | FT_LOAD_NO_BITMAP | FT_LOAD_TARGET_NORMAL | FT_LOAD_FORCE_AUTOHINT;
        if (FT_Load_Glyph(face, glyph.index, flags)) return {};
        const auto raster = upload(*face->glyph);
        if (raster) bitmaps.emplace(key, *raster);
        return raster.value_or(Bitmap{});
    }

    std::optional<Bitmap> upload(const FT_GlyphSlotRec& raster)
    {
        const auto& bitmap = raster.bitmap;
        if (!bitmap.width || !bitmap.rows) return Bitmap{};
        if (bitmap.pixel_mode != FT_PIXEL_MODE_GRAY || bitmap.width > pageSize - 2 || bitmap.rows > pageSize - 2)
            return {};
        const int w = static_cast<int>(bitmap.width), h = static_cast<int>(bitmap.rows);
        auto box = pages.empty() ? std::nullopt : pages.back().place(w + 2, h + 2);
        if (!box) {
            Texture texture(SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                              pageSize, pageSize), SDL_DestroyTexture);
            if (!texture) return {};
            SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_BLEND);
            if (pages.size() == maxPages) {
                auto* oldest = pages.front().texture.get();
                std::erase_if(bitmaps, [oldest](const auto& entry) { return entry.second.atlas == oldest; });
                pages.pop_front();
            }
            pages.push_back({std::move(texture)});
            box = pages.back().place(w + 2, h + 2);
        }
        const int pitch = box->w * 4;
        std::vector<Uint8> pixels(static_cast<std::size_t>(pitch) * box->h, 255);
        for (std::size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 0;
        for (int y = 0; y < h; ++y) {
            const auto* row = bitmap.pitch < 0 ? bitmap.buffer + (h - 1 - y) * -bitmap.pitch
                                               : bitmap.buffer + y * bitmap.pitch;
            for (int x = 0; x < w; ++x) pixels[(y + 1) * pitch + 4 * (x + 1) + 3] = row[x];
        }
        auto* atlas = pages.back().texture.get();
        if (!SDL_UpdateTexture(atlas, &*box, pixels.data(), pitch)) return {};
        return Bitmap{{box->x + 1, box->y + 1, w, h}, raster.bitmap_left, -raster.bitmap_top, atlas};
    }

    SDL_Renderer* renderer;
    std::unique_ptr<FT_LibraryRec_, decltype(&FT_Done_FreeType)> library{nullptr, FT_Done_FreeType};
    std::array<Typeface, 3> fonts;
    std::unordered_map<std::uint32_t, Glyph> glyphs;
    std::unordered_map<std::uint64_t, Bitmap> bitmaps;
    std::deque<Page> pages;
};

UiFont::UiFont(SDL_Renderer* renderer) : renderer_(renderer)
{
    const char* base = SDL_GetBasePath();
    if (!base) throw std::runtime_error("Cannot find the UI font");
    cache_ = std::make_unique<FontCache>(renderer_, fromUtf8(base) / "ui");
    if (!SDL_SetPointerProperty(SDL_GetRendererProperties(renderer_), property, this))
        throw std::runtime_error(SDL_GetError());
}

UiFont::~UiFont()
{
    SDL_ClearProperty(SDL_GetRendererProperties(renderer_), property);
}

const UiFont* UiFont::forRenderer(SDL_Renderer* renderer)
{
    return static_cast<const UiFont*>(SDL_GetPointerProperty(SDL_GetRendererProperties(renderer), property, nullptr));
}

float UiFont::measure(float size, std::string_view text, std::size_t limit) const
{
    float width{};
    for (const auto* glyph : cache_->layout(text, limit)) width += glyph->advance;
    return width * emSize(size);
}

float UiFont::inkCenter(float size, std::string_view text, std::size_t limit) const
{
    bool hasInk = false;
    float top{}, bottom{};
    for (const auto* glyph : cache_->layout(text, limit)) {
        if (glyph->top >= glyph->bottom) continue;
        top = hasInk ? std::min(top, glyph->top) : glyph->top;
        bottom = hasInk ? std::max(bottom, glyph->bottom) : glyph->bottom;
        hasInk = true;
    }
    return baselineOffset(size) + (top + bottom) / 2 * emSize(size);
}

void UiFont::draw(float x, float y, float size, SDL_Color tint, std::string_view text, std::size_t limit,
                  float outlineRadius) const
{
    if (size <= 0 || !tint.a || text.empty() || !limit) return;
    const auto scale = renderPixelScale(renderer_);
    if (scale.x <= 0 || scale.y <= 0) return;
    const float physicalEm = emSize(size) * scale.y;
    const int pixelEm = static_cast<int>(std::round(std::clamp(physicalEm, 1.0f, static_cast<float>(maxPixelEm))));
    const float rasterScale = std::max(1.0f, physicalEm / maxPixelEm);
    const float baseline = std::round((y + baselineOffset(size)) * scale.y);
    float pen = x * scale.x;
    const float advanceScale = emSize(size) * scale.x;

    const SDL_FColor color{tint.r / 255.0f, tint.g / 255.0f, tint.b / 255.0f, tint.a / 255.0f};
    const auto glyphs = cache_->layout(text, limit);
    std::vector<SDL_Vertex> vertices;
    vertices.reserve(glyphs.size() * (outlineRadius > 0 ? 54 : 6));
    SDL_Texture* atlas = nullptr;
    const auto flush = [&] {
        if (!vertices.empty()) {
            SDL_SetTextureScaleMode(atlas, rasterScale > 1 ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
            SDL_RenderGeometry(renderer_, atlas, vertices.data(), static_cast<int>(vertices.size()), nullptr, 0);
        }
        vertices.clear();
        atlas = nullptr;
    };
    for (const auto* glyph : glyphs) {
        const float origin = std::round(pen);
        pen += glyph->advance * advanceScale;
        if (glyph->top >= glyph->bottom) continue;
        const auto bitmap = cache_->bitmap(*glyph, pixelEm, flush);
        if (!bitmap.atlas) continue;
        if (atlas != bitmap.atlas) {
            flush();
            atlas = bitmap.atlas;
        }

        const float u0 = static_cast<float>(bitmap.rect.x) / atlas->w;
        const float v0 = static_cast<float>(bitmap.rect.y) / atlas->h;
        const float u1 = static_cast<float>(bitmap.rect.x + bitmap.rect.w) / atlas->w;
        const float v1 = static_cast<float>(bitmap.rect.y + bitmap.rect.h) / atlas->h;
        const float left = origin + bitmap.left * rasterScale, top = baseline + bitmap.top * rasterScale;
        // Guard against SDL's software renderer truncating a subpixel rounding error.
        constexpr float bias = .01f;
        const float x0 = (left + std::copysign(bias, left)) / scale.x;
        const float y0 = (top + std::copysign(bias, top)) / scale.y;
        const float x1 = x0 + (bitmap.rect.w * rasterScale + bias) / scale.x;
        const float y1 = y0 + (bitmap.rect.h * rasterScale + bias) / scale.y;
        const auto appendQuad = [&](float dx, float dy, SDL_FColor tint) {
            const std::array<SDL_Vertex, 4> quad{{
                {{x0 + dx, y0 + dy}, tint, {u0, v0}}, {{x1 + dx, y0 + dy}, tint, {u1, v0}},
                {{x1 + dx, y1 + dy}, tint, {u1, v1}}, {{x0 + dx, y1 + dy}, tint, {u0, v1}},
            }};
            for (int index : {0, 1, 2, 0, 2, 3}) vertices.push_back(quad[index]);
        };
        if (outlineRadius > 0) {
            constexpr float diagonal = 0.7071f;
            constexpr std::array<SDL_FPoint, 8> offsets{{
                {-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-diagonal, -diagonal}, {diagonal, -diagonal},
                {-diagonal, diagonal}, {diagonal, diagonal},
            }};
            for (const auto offset : offsets)
                appendQuad(offset.x * outlineRadius, offset.y * outlineRadius, {0, 0, 0, color.a});
        }
        appendQuad(0, 0, color);
    }
    flush();
}

}  // namespace dancing_ninja
