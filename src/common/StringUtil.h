#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace uipbr {

// Resource names in GTA SA are ASCII. Case-insensitive comparison is therefore
// deliberately ASCII-only and does not depend on the user's locale.
std::string TrimAscii(std::string_view value);
std::string ToLowerAscii(std::string_view value);
bool IEqualsAscii(std::string_view a, std::string_view b);
bool IStartsWithAscii(std::string_view value, std::string_view prefix);

// Normalizes a TXD / texture name for the material lookup key. The result is
// trimmed and ASCII-lowercased. Game resource names are never guessed from the
// display purpose of an UI element.
std::string NormalizeResourceName(std::string_view value);

// UTF-8 <-> native Windows wide path conversion. Both functions return an empty
// value on failure; callers must handle that and fall back to no material.
std::string WideToUtf8(std::wstring_view value);
std::wstring Utf8ToWide(std::string_view value);
std::filesystem::path Utf8ToPath(std::string_view value);
std::string PathToUtf8(const std::filesystem::path& value);

std::string JoinKey(std::string_view txd, std::string_view texture);
std::string HexPointer(const void* pointer);

} // namespace uipbr
