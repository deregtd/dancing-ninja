#pragma once

#include <SDL3/SDL_timer.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace dancing_ninja {

inline bool saveSetting(const std::filesystem::path& file, std::string_view value)
{
    namespace fs = std::filesystem;
    std::error_code error;
    fs::create_directories(file.parent_path(), error);
    if (error) return false;
    const auto pending = file.parent_path() / (file.filename().string()
        + "." + std::to_string(SDL_GetPerformanceCounter()) + ".tmp");
    std::ofstream output(pending);
    output << value << '\n';
    output.close();
    if (output) fs::rename(pending, file, error);
    if (output && !error) return true;
    fs::remove(pending, error);
    return false;
}

}  // namespace dancing_ninja
