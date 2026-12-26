#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace uipbr {

// Minimal, deterministic INI reader.
//
// - Section and key names are ASCII case-insensitive.
// - ';' and '#' comments are accepted at line start and as inline comments when
//   preceded by whitespace and outside quotes.
// - Duplicate keys are reported and the last value wins.
// - The parser never throws for malformed content; malformed lines are kept in
//   warnings so the caller can log and continue with defaults.
class IniFile {
public:
    struct Entry {
        std::string section;
        std::string key;
        std::string value;
        unsigned int line = 0;
    };

    bool Load(const std::filesystem::path& path);
    bool LoadFromString(std::string_view text, std::string_view sourceName);

    bool HasSection(std::string_view section) const;
    bool HasKey(std::string_view section, std::string_view key) const;

    std::string GetString(std::string_view section, std::string_view key,
                          std::string_view defaultValue) const;
    int GetInt(std::string_view section, std::string_view key, int defaultValue, int minValue,
               int maxValue, bool* clamped = nullptr) const;
    float GetFloat(std::string_view section, std::string_view key, float defaultValue,
                   float minValue, float maxValue, bool* clamped = nullptr) const;
    bool GetBool(std::string_view section, std::string_view key, bool defaultValue,
                 bool* invalid = nullptr) const;

    const std::vector<std::string>& Warnings() const { return m_warnings; }
    const std::vector<Entry>& Entries() const { return m_entries; }

private:
    void ParseLine(std::string_view rawLine, unsigned int lineNumber, std::string& currentSection);
    static std::string Normalize(std::string_view value);

    std::map<std::string, std::map<std::string, std::string>> m_values;
    std::vector<Entry> m_entries;
    std::vector<std::string> m_warnings;
};

} // namespace uipbr
