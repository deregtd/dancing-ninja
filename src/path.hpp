#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace dancing_ninja {

inline std::filesystem::path fromUtf8(std::string_view value)
{
    return std::filesystem::path(std::u8string(value.begin(), value.end()));
}

inline std::string toUtf8(const std::filesystem::path& path)
{
    const auto value = path.generic_u8string();
    return std::string(value.begin(), value.end());
}

}  // namespace dancing_ninja
