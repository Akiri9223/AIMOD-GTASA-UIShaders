#include "config/IniFile.h"

#include "common/StringUtil.h"

#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace uipbr {
namespace {

bool IsSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::string StripInlineComment(std::string_view value) {
    bool inSingleQuote = false;
    bool inDoubleQuote = false;
    for (std::size_t i = 0; i < value.size(); ++i) {
        const char c = value[i];
        if (c == '\'' && !inDoubleQuote) {
            inSingleQuote = !inSingleQuote;
        } else if (c == '"' && !inSingleQuote) {
            inDoubleQuote = !inDoubleQuote;
        } else if ((c == ';' || c == '#') && !inSingleQuote && !inDoubleQuote) {
            if (i == 0 || IsSpace(value[i - 1])) {
                return TrimAscii(value.substr(0, i));
            }
        }
    }
    return TrimAscii(value);
}

std::string Unquote(std::string_view value) {
    if (value.size() >= 2) {
        const char first = value.front();
        const char last = value.back();
        if ((first == '"' && last == '"') || (first == '\'' && last == '\'')) {
            return std::string(value.substr(1, value.size() - 2));
        }
    }
    return std::string(value);
}

} // namespace

bool IniFile::Load(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::in | std::ios::binary);
    if (!stream.is_open()) {
        return false;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return LoadFromString(buffer.str(), PathToUtf8(path));
}

bool IniFile::LoadFromString(std::string_view text, std::string_view sourceName) {
    m_values.clear();
    m_entries.clear();
    m_warnings.clear();

    // Strip a UTF-8 BOM.
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
        text.remove_prefix(3);
    }

    std::string currentSection;
    unsigned int lineNumber = 0;
    std::size_t cursor = 0;
    while (cursor <= text.size()) {
        const std::size_t next = text.find('\n', cursor);
        const std::size_t end = next == std::string_view::npos ? text.size() : next;
        std::string_view rawLine = text.substr(cursor, end - cursor);
        if (!rawLine.empty() && rawLine.back() == '\r') {
            rawLine.remove_suffix(1);
        }
        ++lineNumber;
        ParseLine(rawLine, lineNumber, currentSection);
        if (next == std::string_view::npos) {
            break;
        }
        cursor = next + 1;
    }

    if (m_warnings.empty() && m_values.empty() && !text.empty()) {
        m_warnings.push_back(std::string(sourceName) + ": no valid keys found");
    }
    return true;
}

bool IniFile::HasSection(std::string_view section) const {
    return m_values.find(Normalize(section)) != m_values.end();
}

bool IniFile::HasKey(std::string_view section, std::string_view key) const {
    const auto sectionIt = m_values.find(Normalize(section));
    if (sectionIt == m_values.end()) {
        return false;
    }
    return sectionIt->second.find(Normalize(key)) != sectionIt->second.end();
}

std::string IniFile::GetString(std::string_view section, std::string_view key,
                               std::string_view defaultValue) const {
    const auto sectionIt = m_values.find(Normalize(section));
    if (sectionIt == m_values.end()) {
        return std::string(defaultValue);
    }
    const auto keyIt = sectionIt->second.find(Normalize(key));
    if (keyIt == sectionIt->second.end()) {
        return std::string(defaultValue);
    }
    return keyIt->second;
}

int IniFile::GetInt(std::string_view section, std::string_view key, int defaultValue, int minValue,
                    int maxValue, bool* clamped) const {
    if (clamped) {
        *clamped = false;
    }
    const std::string text = GetString(section, key, {});
    if (text.empty()) {
        return defaultValue;
    }
    errno = 0;
    char* end = nullptr;
    const long parsed = std::strtol(text.c_str(), &end, 0);
    if (errno != 0 || end == text.c_str() || *end != '\0') {
        return defaultValue;
    }
    int value = static_cast<int>(parsed);
    if (value < minValue) {
        value = minValue;
        if (clamped) {
            *clamped = true;
        }
    } else if (value > maxValue) {
        value = maxValue;
        if (clamped) {
            *clamped = true;
        }
    }
    return value;
}

float IniFile::GetFloat(std::string_view section, std::string_view key, float defaultValue,
                        float minValue, float maxValue, bool* clamped) const {
    if (clamped) {
        *clamped = false;
    }
    const std::string text = GetString(section, key, {});
    if (text.empty()) {
        return defaultValue;
    }
    errno = 0;
    char* end = nullptr;
    const double parsed = std::strtod(text.c_str(), &end);
    if (errno != 0 || end == text.c_str() || *end != '\0') {
        return defaultValue;
    }
    float value = static_cast<float>(parsed);
    if (!(value == value)) { // NaN
        return defaultValue;
    }
    if (value < minValue) {
        value = minValue;
        if (clamped) {
            *clamped = true;
        }
    } else if (value > maxValue) {
        value = maxValue;
        if (clamped) {
            *clamped = true;
        }
    }
    return value;
}

bool IniFile::GetBool(std::string_view section, std::string_view key, bool defaultValue,
                      bool* invalid) const {
    if (invalid) {
        *invalid = false;
    }
    const std::string text = ToLowerAscii(TrimAscii(GetString(section, key, {})));
    if (text.empty()) {
        return defaultValue;
    }
    if (text == "1" || text == "true" || text == "yes" || text == "on") {
        return true;
    }
    if (text == "0" || text == "false" || text == "no" || text == "off") {
        return false;
    }
    if (invalid) {
        *invalid = true;
    }
    return defaultValue;
}

void IniFile::ParseLine(std::string_view rawLine, unsigned int lineNumber,
                        std::string& currentSection) {
    const std::string line = TrimAscii(rawLine);
    if (line.empty() || line[0] == ';' || line[0] == '#') {
        return;
    }

    if (line.front() == '[') {
        const std::size_t close = line.find(']');
        if (close == std::string::npos) {
            m_warnings.push_back("line " + std::to_string(lineNumber) + ": unterminated section");
            return;
        }
        currentSection = Normalize(TrimAscii(std::string_view(line).substr(1, close - 1)));
        if (currentSection.empty()) {
            m_warnings.push_back("line " + std::to_string(lineNumber) + ": empty section");
        }
        return;
    }

    const std::size_t equals = line.find('=');
    if (equals == std::string::npos) {
        m_warnings.push_back("line " + std::to_string(lineNumber) + ": missing '='");
        return;
    }

    std::string key = Normalize(TrimAscii(std::string_view(line).substr(0, equals)));
    std::string value = Unquote(StripInlineComment(std::string_view(line).substr(equals + 1)));
    if (key.empty()) {
        m_warnings.push_back("line " + std::to_string(lineNumber) + ": empty key");
        return;
    }
    if (currentSection.empty()) {
        m_warnings.push_back("line " + std::to_string(lineNumber) + ": key outside a section");
        return;
    }

    auto& section = m_values[currentSection];
    if (section.find(key) != section.end()) {
        m_warnings.push_back("line " + std::to_string(lineNumber) + ": duplicate key [" +
                             currentSection + "] " + key + " (last value wins)");
    }
    section[key] = value;
    m_entries.push_back(Entry{currentSection, key, value, lineNumber});
}

std::string IniFile::Normalize(std::string_view value) {
    return ToLowerAscii(TrimAscii(value));
}

} // namespace uipbr
