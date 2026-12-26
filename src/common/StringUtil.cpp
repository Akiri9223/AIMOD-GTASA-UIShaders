#include "common/StringUtil.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cwctype>

namespace uipbr {

std::string TrimAscii(std::string_view value) {
    std::size_t first = 0;
    while (first < value.size()) {
        const unsigned char c = static_cast<unsigned char>(value[first]);
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            break;
        }
        ++first;
    }

    std::size_t last = value.size();
    while (last > first) {
        const unsigned char c = static_cast<unsigned char>(value[last - 1]);
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            break;
        }
        --last;
    }
    return std::string(value.substr(first, last - first));
}

std::string ToLowerAscii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const char raw : value) {
        const unsigned char c = static_cast<unsigned char>(raw);
        result.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : static_cast<char>(c));
    }
    return result;
}

bool IEqualsAscii(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') {
            ca = static_cast<unsigned char>(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = static_cast<unsigned char>(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return false;
        }
    }
    return true;
}

bool IStartsWithAscii(std::string_view value, std::string_view prefix) {
    return value.size() >= prefix.size() && IEqualsAscii(value.substr(0, prefix.size()), prefix);
}

std::string NormalizeResourceName(std::string_view value) {
    std::string result = TrimAscii(value);
    // A few game paths use forward slashes in TXD names loaded from IDE/IPL
    // files. Fold those to backslashes so the on-disk folder spelling is stable.
    for (char& c : result) {
        if (c == '/') {
            c = '\\';
        }
    }
    return ToLowerAscii(result);
}

std::string WideToUtf8(std::wstring_view value) {
    if (value.empty()) {
        return {};
    }
    const int needed = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string result(static_cast<std::size_t>(needed), '\0');
    const int written = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                                            result.data(), needed, nullptr, nullptr);
    if (written != needed) {
        return {};
    }
    return result;
}

std::wstring Utf8ToWide(std::string_view value) {
    if (value.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                           static_cast<int>(value.size()), nullptr, 0);
    if (needed <= 0) {
        // Fall back to the active code page for legacy ANSI configs.
        const int ansiNeeded = MultiByteToWideChar(CP_ACP, 0, value.data(),
                                                   static_cast<int>(value.size()), nullptr, 0);
        if (ansiNeeded <= 0) {
            return {};
        }
        std::wstring result(static_cast<std::size_t>(ansiNeeded), L'\0');
        MultiByteToWideChar(CP_ACP, 0, value.data(), static_cast<int>(value.size()),
                            result.data(), ansiNeeded);
        return result;
    }
    std::wstring result(static_cast<std::size_t>(needed), L'\0');
    const int written = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                            static_cast<int>(value.size()), result.data(), needed);
    if (written != needed) {
        return {};
    }
    return result;
}

std::filesystem::path Utf8ToPath(std::string_view value) {
    return std::filesystem::path(Utf8ToWide(value));
}

std::string PathToUtf8(const std::filesystem::path& value) {
    return WideToUtf8(value.native());
}

std::string JoinKey(std::string_view txd, std::string_view texture) {
    std::string key;
    key.reserve(txd.size() + texture.size() + 1);
    key.append(txd);
    key.push_back('\x1f');
    key.append(texture);
    return key;
}

std::string HexPointer(const void* pointer) {
    std::array<char, 32> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "0x%08X",
                  static_cast<unsigned int>(reinterpret_cast<std::uintptr_t>(pointer)));
    return std::string(buffer.data());
}

} // namespace uipbr
