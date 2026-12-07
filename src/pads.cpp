#include "pads.hpp"
#include "settings.hpp"

#include <algorithm>
#include <bit>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <sstream>
#include <utility>

namespace dancing_ninja {

KeyboardBindings::KeyboardBindings(std::filesystem::path file) : file_(std::move(file))
{
    std::ifstream input(file_);
    auto mapping = keys_;
    std::array<bool, SDL_SCANCODE_COUNT> seen{};
    for (auto& pad : mapping) {
        for (auto& key : pad) {
            int code{};
            if (!(input >> code) || code <= SDL_SCANCODE_UNKNOWN || code >= SDL_SCANCODE_COUNT
                || code == SDL_SCANCODE_F12 || seen[code]) return;
            seen[code] = true;
            key = static_cast<SDL_Scancode>(code);
        }
    }
    keys_ = mapping;
}

std::optional<PadControlSlot> KeyboardBindings::action(SDL_Scancode key) const
{
    for (int pad = 0; pad < 2; ++pad) {
        const auto at = std::ranges::find(keys_[pad], key);
        if (at != keys_[pad].end()) return PadControlSlot{pad, static_cast<int>(at - keys_[pad].begin())};
    }
    return {};
}

bool KeyboardBindings::bind(PadControlSlot slot, SDL_Scancode key)
{
    if (key <= SDL_SCANCODE_UNKNOWN || key >= SDL_SCANCODE_COUNT || key == SDL_SCANCODE_F12) return false;
    if (const auto old = action(key)) std::swap(keys_[old->pad][old->lane], keys_[slot.pad][slot.lane]);
    else keys_[slot.pad][slot.lane] = key;
    std::ostringstream output;
    for (const auto& pad : keys_) {
        for (auto value : pad) output << value << ' ';
        output << '\n';
    }
    return saveSetting(file_, output.str());
}

Pads::Pads(std::filesystem::path file) : file_(std::move(file))
{
    std::ifstream input(file_);
    for (auto& binding : saved_) {
        std::string line;
        if (!std::getline(input, line)) break;
        std::istringstream row(line);
        if (!(row >> std::quoted(binding.identity)) || binding.identity.empty()) continue;
        for (int lane = 0; lane < padControlCount; ++lane) {
            if ((row >> std::ws).eof() && lane == 4) break; // Older files stored only the arrow bindings.
            auto& control = binding.controls[lane];
            int kind{};
            if (!(row >> kind >> control.index >> control.value)
                || kind < 0 || kind > static_cast<int>(Kind::unbound) || control.index < 0 || control.index > 255) {
                binding = {};
                break;
            }
            control.kind = static_cast<Kind>(kind);
        }
    }
    int count{};
    std::unique_ptr<SDL_JoystickID, decltype(&SDL_free)> ids(SDL_GetJoysticks(&count), SDL_free);
    for (int i = 0; i < count; ++i) open(ids.get()[i]);
    assign();
}

Pads::~Pads()
{
    while (!devices_.empty()) close(devices_.begin()->first);
}

void Pads::open(SDL_JoystickID id)
{
    if (devices_.contains(id)) return;
    Device device;
    if (SDL_IsGamepad(id)) device.gamepad = SDL_OpenGamepad(id);
    device.joystick = device.gamepad ? SDL_GetGamepadJoystick(device.gamepad) : SDL_OpenJoystick(id);
    if (!device.joystick) return;
    device.ltekPro = SDL_GetJoystickVendor(device.joystick) == 0x37f0
        && SDL_GetJoystickProduct(device.joystick) == 0x1001
        && SDL_GetNumJoystickButtons(device.joystick) >= 4;
    setDefaults(device);
    const auto get = [](const char* value) { return value ? value : ""; };
    device.name = get(SDL_GetJoystickName(device.joystick));
    char guid[33]{};
    SDL_GUIDToString(SDL_GetJoystickGUID(device.joystick), guid, sizeof(guid));
    const std::string rawPath = get(SDL_GetJoystickPath(device.joystick));
    std::string path = rawPath;
#if defined(__linux__)
    // event numbers can change at boot. Linux exposes stable USB-port aliases.
    // Compare resolved paths because equivalent() can reject character devices.
    std::error_code error;
    const auto devicePath = std::filesystem::canonical(rawPath, error);
    if (!rawPath.empty() && !error) {
        for (const auto& entry : std::filesystem::directory_iterator("/dev/input/by-path", error)) {
            if (entry.path().string().ends_with("-event-joystick")
                && std::filesystem::canonical(entry.path(), error) == devicePath && !error) {
                path = entry.path().string();
                break;
            }
        }
    }
#endif
    const std::string serial = get(SDL_GetJoystickSerial(device.joystick));
    const std::string prefix = std::string(guid) + "|" + serial + "|";
    device.identity = prefix + path;
    if (rawPath != path) device.legacyIdentity = prefix + rawPath;
    std::cout << "pad_connected id=" << id << " name=" << std::quoted(device.name)
              << " buttons=" << SDL_GetNumJoystickButtons(device.joystick)
              << " axes=" << SDL_GetNumJoystickAxes(device.joystick)
              << " hats=" << SDL_GetNumJoystickHats(device.joystick)
              << " standard=" << (device.gamepad != nullptr)
              << " ltek_pro=" << device.ltekPro << std::endl;
    devices_.emplace(id, std::move(device));
}

void Pads::close(SDL_JoystickID id)
{
    const auto at = devices_.find(id);
    if (at == devices_.end()) return;
    if (at->second.gamepad) SDL_CloseGamepad(at->second.gamepad);
    else SDL_CloseJoystick(at->second.joystick);
    devices_.erase(at);
}

void Pads::assign()
{
    const auto previous = assigned_;
    assigned_.fill(0);
    for (const auto identity : {&Device::identity, &Device::legacyIdentity}) {
        for (int pad = 0; pad < 2; ++pad) {
            if (assigned_[pad] || saved_[pad].identity.empty()) continue;
            const auto prior = devices_.find(previous[pad]);
            if (prior != devices_.end() && prior->first != assigned_[1 - pad]
                && prior->second.*identity == saved_[pad].identity) {
                assigned_[pad] = prior->first;
                continue;
            }
            for (const auto& [id, device] : devices_) {
                if (id != assigned_[0] && id != assigned_[1] && device.*identity == saved_[pad].identity) {
                    assigned_[pad] = id;
                    break;
                }
            }
        }
    }
    for (int pad = 0; pad < 2; ++pad) {
        if (!saved_[pad].identity.empty()) continue;
        if (previous[pad] && devices_.contains(previous[pad]) && previous[pad] != assigned_[1 - pad])
            assigned_[pad] = previous[pad];
    }
    for (bool knownOnly : {true, false}) {
        for (int pad = 0; pad < 2; ++pad) {
            if (assigned_[pad] || !saved_[pad].identity.empty()) continue;
            for (const auto& [id, device] : devices_) {
                if (knownOnly && !device.gamepad && !device.ltekPro) continue;
                if (id != assigned_[1 - pad]) {
                    assigned_[pad] = id;
                    break;
                }
            }
        }
    }
    for (int pad = 0; pad < 2; ++pad) if (assigned_[pad] != previous[pad]) down_[pad].fill(false);
}

void Pads::begin(int pad)
{
    beginControl({pad, 0});
    learningDirections_ = true;
}

void Pads::beginControl(PadControlSlot slot)
{
    learningPad_ = slot.pad;
    learningLane_ = slot.lane;
    learningDirections_ = false;
    learningDevice_ = 0;
    candidate_ = {};
    down_ = {};
    message_.clear();
}

void Pads::cancel()
{
    learningPad_ = -1;
    learningDevice_ = 0;
    message_.clear();
}

void Pads::setDefaults(Device& device)
{
    const int buttons = SDL_GetNumJoystickButtons(device.joystick);
    device.defaults.fill({Kind::unbound});
    if (device.ltekPro) {
        // L-TEK PRO reports L/R/U/D and the cabinet's green/red buttons in raw order.
        constexpr std::array order{0, 3, 2, 1, 10, 11};
        for (int lane = 0; lane < padControlCount; ++lane)
            if (order[lane] < buttons) device.defaults[lane] = {Kind::button, order[lane], 1};
        return;
    }
    if (device.gamepad) {
        // Use SDL's physical bindings so learned and automatic controls share one event stream.
        int count{};
        std::unique_ptr<SDL_GamepadBinding*, decltype(&SDL_free)> bindings(SDL_GetGamepadBindings(device.gamepad, &count), SDL_free);
        for (int i = 0; bindings && i < count; ++i) {
            const auto& binding = *bindings.get()[i];
            if (binding.output_type != SDL_GAMEPAD_BINDTYPE_BUTTON) continue;
            auto& mapped = device.mappedButtons;
            const int button = binding.output.button;
            switch (binding.input_type) {
            case SDL_GAMEPAD_BINDTYPE_BUTTON:
                mapped.try_emplace(button, Control{Kind::button, binding.input.button, 1});
                break;
            case SDL_GAMEPAD_BINDTYPE_HAT:
                mapped.try_emplace(button, Control{Kind::hat, binding.input.hat.hat, binding.input.hat.hat_mask});
                break;
            case SDL_GAMEPAD_BINDTYPE_AXIS:
                mapped.try_emplace(button, Control{Kind::axis, binding.input.axis.axis, binding.input.axis.axis_max < 0 ? -1 : 1});
                break;
            default: break;
            }
        }
        constexpr std::array order{SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_DOWN,
            SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_BACK};
        for (int lane = 0; lane < padControlCount; ++lane) {
            const auto at = device.mappedButtons.find(order[lane]);
            if (at != device.mappedButtons.end()) device.defaults[lane] = at->second;
            else if (SDL_GamepadHasButton(device.gamepad, order[lane])) device.defaults[lane] = {Kind::gamepad, order[lane], 1};
        }
        return;
    }
    if (SDL_GetNumJoystickHats(device.joystick) > 0) {
        constexpr std::array<int, 4> order{SDL_HAT_LEFT, SDL_HAT_DOWN, SDL_HAT_UP, SDL_HAT_RIGHT};
        for (int lane = 0; lane < 4; ++lane) device.defaults[lane] = {Kind::hat, 0, order[lane]};
    } else if (SDL_GetNumJoystickAxes(device.joystick) >= 2) {
        for (int lane = 0; lane < 4; ++lane)
            device.defaults[lane] = {Kind::axis, lane == 1 || lane == 2 ? 1 : 0, lane == 1 || lane == 3 ? 1 : -1};
    } else {
        for (int lane = 0; lane < std::min(4, buttons); ++lane) device.defaults[lane] = {Kind::button, lane, 1};
    }
    for (int lane = 4; lane < std::min(padControlCount, buttons); ++lane) device.defaults[lane] = {Kind::button, lane, 1};
}

Pads::Control Pads::effective(const Device& device, const Binding& binding, int lane)
{
    const auto& control = binding.controls[lane];
    if (binding.identity.empty() || control.kind == Kind::automatic) return device.defaults[lane];
    if (control.kind == Kind::gamepad) {
        const auto mapped = device.mappedButtons.find(control.index);
        if (mapped != device.mappedButtons.end()) return mapped->second;
    }
    return control;
}

bool Pads::save(const std::array<Binding, 2>& bindings) const
{
    std::ostringstream output;
    for (std::size_t pad = 0; pad < bindings.size(); ++pad) {
        if (pad) output << '\n';
        const auto& binding = bindings[pad];
        output << std::quoted(binding.identity);
        for (const auto& control : binding.controls)
            output << ' ' << static_cast<int>(control.kind) << ' ' << control.index << ' ' << control.value;
    }
    return saveSetting(file_, output.str());
}

bool Pads::swapAssignments()
{
    if (learningPad_ >= 0) return false;

    auto bindings = saved_;
    for (std::size_t pad = 0; pad < bindings.size(); ++pad) {
        if (!assigned_[pad]) continue;
        const auto& device = devices_.at(assigned_[pad]);
        bindings[pad].identity = device.identity;
    }
    if (bindings[0].identity.empty() || bindings[1].identity.empty()) {
        message_ = "Connect both pads to swap them.";
        return false;
    }
    if (bindings[0].identity == bindings[1].identity) {
        message_ = "These controllers report the same ID. Connect them to distinct USB ports.";
        return false;
    }

    std::swap(bindings[0], bindings[1]);
    if (!save(bindings)) {
        message_ = "Could not save pad assignments.";
        return false;
    }
    saved_ = std::move(bindings);
    std::swap(assigned_[0], assigned_[1]);
    std::swap(down_[0], down_[1]);
    message_ = "Pads swapped and saved.";
    return true;
}

void Pads::learn(SDL_JoystickID id, const SDL_Event& event)
{
    if (!devices_.contains(id) || (learningDevice_ && learningDevice_ != id)) return;
    Control control;
    if (event.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN) {
        control = {Kind::button, event.jbutton.button, 1};
    } else if (event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION && std::abs(event.jaxis.value) > 24'000) {
        control = {Kind::axis, event.jaxis.axis, event.jaxis.value > 0 ? 1 : -1};
    } else if (event.type == SDL_EVENT_JOYSTICK_HAT_MOTION
               && std::has_single_bit(static_cast<unsigned>(event.jhat.value))) {
        control = {Kind::hat, event.jhat.hat, event.jhat.value};
    } else {
        return;
    }
    const auto& device = devices_.at(id);
    if (!learningDevice_) {
        const auto& other = saved_[1 - learningPad_].identity;
        if (!other.empty() && (device.identity == other || device.legacyIdentity == other)) {
            message_ = "Controller belongs to the other pad. Use Swap pads in Pad test to flip sides.";
            return;
        }
        learningDevice_ = id;
        if (assigned_[learningPad_] == id) candidate_ = saved_[learningPad_];
        candidate_.identity = device.identity;
    }
    if (learningDirections_) {
        const auto end = candidate_.controls.begin() + learningLane_;
        if (std::find(candidate_.controls.begin(), end, control) != end) return;
    }
    const auto old = effective(device, candidate_, learningLane_);
    for (int lane = learningDirections_ ? padStart : 0; lane < padControlCount; ++lane) {
        if (lane != learningLane_ && effective(device, candidate_, lane) == control)
            candidate_.controls[lane] = old == control ? Control{Kind::unbound} : old;
    }
    candidate_.controls[learningLane_] = control;
    if (learningDirections_ && ++learningLane_ < padStart) return;
    saved_[learningPad_] = std::move(candidate_);
    assigned_[learningPad_] = id;
    assign();
    cancel();
    message_ = save(saved_) ? "Mapping saved" : "Mapping active. Could not write settings.";
}

std::vector<PadEdge> Pads::event(const SDL_Event& event)
{
    std::vector<PadEdge> edges;
    SDL_JoystickID id{};
    switch (event.type) {
    case SDL_EVENT_JOYSTICK_ADDED:
        open(event.jdevice.which);
        assign();
        return edges;
    case SDL_EVENT_JOYSTICK_REMOVED:
        id = event.jdevice.which;
        for (int pad = 0; pad < 2; ++pad) {
            if (assigned_[pad] != id) continue;
            for (int lane = 0; lane < padControlCount; ++lane) {
                if (down_[pad][lane]) edges.push_back({event.common.timestamp, pad, lane, false});
            }
            down_[pad].fill(false);
        }
        if (learningDevice_ == id) {
            cancel();
            message_ = "Controller disconnected";
        }
        close(id);
        assign();
        return edges;
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
    case SDL_EVENT_JOYSTICK_BUTTON_UP: id = event.jbutton.which; break;
    case SDL_EVENT_JOYSTICK_HAT_MOTION: id = event.jhat.which; break;
    case SDL_EVENT_JOYSTICK_AXIS_MOTION: id = event.jaxis.which; break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: id = event.gbutton.which; break;
    default: return edges;
    }
    if (learningPad_ >= 0) {
        learn(id, event);
        return edges;
    }

    for (int pad = 0; pad < 2; ++pad) {
        if (assigned_[pad] != id) continue;
        const auto& device = devices_.at(id);
        const bool gamepadEvent = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN
            || event.type == SDL_EVENT_GAMEPAD_BUTTON_UP;
        for (int lane = 0; lane < padControlCount; ++lane) {
            const auto control = effective(device, saved_[pad], lane);
            bool state = down_[pad][lane];
            // Use the event payload for edges. A very short tap may already
            // have been released by the time SDL's global state is queried.
            if (control.kind == Kind::button && (event.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN
                    || event.type == SDL_EVENT_JOYSTICK_BUTTON_UP) && event.jbutton.button == control.index)
                state = event.jbutton.down;
            else if (control.kind == Kind::gamepad && gamepadEvent && event.gbutton.button == control.index)
                state = event.gbutton.down;
            else if (control.kind == Kind::hat && event.type == SDL_EVENT_JOYSTICK_HAT_MOTION
                     && event.jhat.hat == control.index)
                state = (event.jhat.value & control.value) != 0;
            else if (control.kind == Kind::axis && event.type == SDL_EVENT_JOYSTICK_AXIS_MOTION
                     && event.jaxis.axis == control.index)
                state = event.jaxis.value * control.value > (state ? 11'000 : 20'000);
            else
                continue;
            if (state != down_[pad][lane]) {
                down_[pad][lane] = state;
                edges.push_back({event.common.timestamp, pad, lane, state});
            }
        }
    }
    return edges;
}

std::string Pads::label(int pad) const
{
    if (assigned_[pad]) return devices_.at(assigned_[pad]).name;
    return saved_[pad].identity.empty() ? "Unassigned" : "Saved pad disconnected";
}

std::string Pads::controlLabel(int pad, int lane) const
{
    const auto control = assigned_[pad] ? effective(devices_.at(assigned_[pad]), saved_[pad], lane) : saved_[pad].controls[lane];
    switch (control.kind) {
    case Kind::button: return "Button " + std::to_string(control.index + 1);
    case Kind::axis: return "Axis " + std::to_string(control.index + 1) + (control.value > 0 ? "+" : "−");
    case Kind::hat: {
        const auto* direction = control.value == SDL_HAT_LEFT ? "Left" : control.value == SDL_HAT_RIGHT ? "Right"
            : control.value == SDL_HAT_DOWN ? "Down" : "Up";
        return "Hat " + std::to_string(control.index + 1) + " " + direction;
    }
    case Kind::gamepad: {
        const auto* name = SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(control.index));
        return name ? name : "Gamepad button";
    }
    case Kind::automatic: return "—";
    case Kind::unbound: return "Unbound";
    }
    return "—";
}

}  // namespace dancing_ninja
