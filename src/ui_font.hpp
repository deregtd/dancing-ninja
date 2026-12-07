#pragma once

#include <SDL3/SDL.h>

#include <memory>
#include <string_view>

namespace dancing_ninja {

class UiFont {
public:
    explicit UiFont(SDL_Renderer* renderer);
    ~UiFont();
    UiFont(const UiFont&) = delete;
    UiFont& operator=(const UiFont&) = delete;

    static const UiFont* forRenderer(SDL_Renderer* renderer);
    float baselineOffset(float size) const { return 0.75f * emSize(size); }
    void draw(float x, float y, float size, SDL_Color tint, std::string_view text, std::size_t limit,
              float outlineRadius = 0) const;
    float measure(float size, std::string_view text, std::size_t limit) const;
    float inkCenter(float size, std::string_view text, std::size_t limit) const;

private:
    struct FontCache;
    static float emSize(float size) { return 14 * size; }

    SDL_Renderer* renderer_{};
    std::unique_ptr<FontCache> cache_;
};

}  // namespace dancing_ninja
