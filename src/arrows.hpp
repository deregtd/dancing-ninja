#pragma once

#include "chart.hpp"
#include "judge.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <memory>
#include <optional>

namespace dancing_ninja {

enum class Noteskin { rhythm, extended, direction, highContrast };
enum class ArrowStyle { beacon, chisel };
enum class ArrowFace { note, receptor, contrast };

const char* skinName(Noteskin skin);
SDL_Color noteColor(Noteskin skin, const Note& note);
Noteskin loadNoteskin(const std::filesystem::path& file);

class Arrows {
public:
    static constexpr float baseSize = 68;

    explicit Arrows(SDL_Renderer* renderer, const std::filesystem::path& packs = {});
    const std::string& styleName(ArrowStyle style) const;
    ArrowStyle defaultStyle() const;
    ArrowStyle loadStyle(const std::filesystem::path& file) const;
    ArrowStyle nextStyle(ArrowStyle style, int direction = 1) const;
    int styleCount() const { return static_cast<int>(artwork_.size()); }
    void animationClock(Uint64 now) { now_ = now; }
    double previewBeat() const { return now_ / 500'000'000.0; }
    void draw(ArrowStyle style, float x, float y, float scale, int lane, SDL_Color tint,
              ArrowFace face = ArrowFace::note) const;
    void tap(ArrowStyle style, Noteskin palette, const Note& note, float x, float y, float scale, double beat) const;
    void receptor(ArrowStyle style, float x, float y, float scale, int lane, SDL_Color tint, bool held,
                  double beat, Microseconds pressAge = -1) const;
    void hold(ArrowStyle style, Noteskin palette, const Note& note, float x, float head, float tail,
              float scale, float bottom, bool active, double beat) const;
    void hitFlash(ArrowStyle style, float x, float y, float scale, int lane, Judgment judgment, Microseconds age) const;
    void holdFlash(ArrowStyle style, float x, float y, float scale, int lane, Microseconds age) const;

private:
    using Texture = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
    struct HoldSprites {
        Texture body;
        Texture cap;
    };
    struct NoteHold {
        Texture head;
        HoldSprites inactive;
        HoldSprites active;
        Texture leftCap;
        Texture upCap;
    };
    struct NotePack {
        Texture taps;
        Texture neutralTaps;
        Texture receptor;
        Texture press;
        Texture brightFlash;
        Texture dimFlash;
        NoteHold hold;
        NoteHold roll;
    };
    struct Artwork {
        Texture note{nullptr, SDL_DestroyTexture};
        Texture receptor{nullptr, SDL_DestroyTexture};
        Texture contrast{nullptr, SDL_DestroyTexture};
        Texture body{nullptr, SDL_DestroyTexture};
        Texture cap{nullptr, SDL_DestroyTexture};
        std::string name;
        int fps{};
        std::optional<NotePack> stepManiaNote;
    };
    SDL_Renderer* renderer_;
    SDL_FRect frameOf(const Artwork& artwork, const SDL_Texture* texture) const;
    void noteTap(SDL_Texture* texture, float x, float y, float scale, int lane, int color,
                 SDL_Color tint, double beat) const;
    std::vector<Artwork> artwork_;
    Uint64 now_{};
};

}  // namespace dancing_ninja
