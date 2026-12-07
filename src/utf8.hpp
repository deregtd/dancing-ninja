#pragma once

#include <cstdint>
#include <string_view>

namespace dancing_ninja {

inline constexpr std::uint32_t invalidUtf8 = 0xffffffff;

inline std::uint32_t readUtf8(std::string_view& text)
{
    const auto first = static_cast<unsigned char>(text.front());
    text.remove_prefix(1);
    if (first < 0x80) return first;
    const std::size_t count = first < 0xc2 ? 0 : first < 0xe0 ? 1 : first < 0xf0 ? 2 : first < 0xf5 ? 3 : 0;
    if (!count || count > text.size()) return invalidUtf8;
    auto codepoint = std::uint32_t(first & (0x7f >> (count + 1)));
    for (std::size_t i = 0; i < count; ++i) {
        const auto byte = static_cast<unsigned char>(text[i]);
        if ((byte & 0xc0) != 0x80) return invalidUtf8;
        codepoint = (codepoint << 6) | (byte & 0x3f);
    }
    text.remove_prefix(count);
    if ((count == 2 && codepoint < 0x800) || (count == 3 && codepoint < 0x10000)
        || (codepoint >= 0xd800 && codepoint <= 0xdfff) || codepoint > 0x10ffff) return invalidUtf8;
    return codepoint;
}

inline bool validUtf8(std::string_view text)
{
    while (!text.empty())
        if (readUtf8(text) == invalidUtf8) return false;
    return true;
}

}  // namespace dancing_ninja
