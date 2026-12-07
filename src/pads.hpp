#pragma once

#include <SDL3/SDL.h>

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace dancing_ninja {

inline constexpr int padStart = 4;
inline constexpr int padBack = 5;
inline constexpr int padControlCount = 6;

struct PadControlSlot { int pad, lane; };

class KeyboardBindings {
public:
    explicit KeyboardBindings(std::filesystem::path file);
    SDL_Scancode key(int pad, int lane) const { return keys_[pad][lane]; }
    std::optional<PadControlSlot> action(SDL_Scancode key) const;
    bool bind(PadControlSlot slot, SDL_Scancode key);

private:
    using Mapping = std::array<std::array<SDL_Scancode, padControlCount>, 2>;
    std::filesystem::path file_;
    Mapping keys_{{
        {SDL_SCANCODE_A, SDL_SCANCODE_S, SDL_SCANCODE_W, SDL_SCANCODE_D, SDL_SCANCODE_SPACE, SDL_SCANCODE_ESCAPE},
        {SDL_SCANCODE_LEFT, SDL_SCANCODE_DOWN, SDL_SCANCODE_UP, SDL_SCANCODE_RIGHT, SDL_SCANCODE_RETURN, SDL_SCANCODE_BACKSPACE}
    }};
};

struct PadEdge {
    Uint64 timestamp{};
    int pad{}, lane{};
    bool down{};
};

class Pads {
public:
    explicit Pads(std::filesystem::path file);
    ~Pads();
    Pads(const Pads&) = delete;
    Pads& operator=(const Pads&) = delete;

    std::vector<PadEdge> event(const SDL_Event& event);
    void begin(int pad);
    void beginControl(PadControlSlot slot);
    void cancel();
    bool swapAssignments();
    int learningPad() const { return learningPad_; }
    int learningLane() const { return learningLane_; }
    std::string label(int pad) const;
    std::string controlLabel(int pad, int lane) const;
    bool connected(int pad) const { return assigned_[pad] != 0; }
    const std::string& message() const { return message_; }
    std::size_t devices() const { return devices_.size(); }

private:
    enum class Kind { button, hat, axis, gamepad, automatic, unbound };
    struct Control {
        Kind kind{Kind::automatic};
        int index{}, value{};
        bool operator==(const Control&) const = default;
    };
    struct Binding {
        std::string identity;
        std::array<Control, padControlCount> controls{};
    };
    struct Device {
        SDL_Joystick* joystick{};
        SDL_Gamepad* gamepad{};
        std::string identity;
        std::string legacyIdentity;
        std::string name;
        bool ltekPro{};
        std::map<int, Control> mappedButtons;
        std::array<Control, padControlCount> defaults;
    };

    void open(SDL_JoystickID id);
    void close(SDL_JoystickID id);
    void assign();
    static void setDefaults(Device& device);
    static Control effective(const Device& device, const Binding& binding, int lane);
    bool save(const std::array<Binding, 2>& bindings) const;
    void learn(SDL_JoystickID id, const SDL_Event& event);

    std::filesystem::path file_;
    std::map<SDL_JoystickID, Device> devices_;
    std::array<Binding, 2> saved_;
    std::array<SDL_JoystickID, 2> assigned_{};
    std::array<std::array<bool, padControlCount>, 2> down_{};
    SDL_JoystickID learningDevice_{};
    Binding candidate_;
    int learningPad_{-1}, learningLane_{};
    bool learningDirections_{};
    std::string message_;
};

}  // namespace dancing_ninja
