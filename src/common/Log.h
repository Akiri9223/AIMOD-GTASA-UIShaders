#pragma once

#include <cstdarg>
#include <filesystem>
#include <string>

namespace uipbr {

enum class LogLevel {
    Debug = 0,
    Info,
    Warning,
    Error,
};

// Thread-safe file logger. The log is intentionally small and never used from
// the render hot path at debug level unless DebugMode is enabled.
class Log {
public:
    static bool Initialize(const std::filesystem::path& logPath, bool debugEnabled);
    static void Shutdown();
    static void SetDebugEnabled(bool enabled);
    static bool DebugEnabled();

    static void Debug(const char* format, ...);
    static void Info(const char* format, ...);
    static void Warning(const char* format, ...);
    static void Error(const char* format, ...);

private:
    static void Write(LogLevel level, const char* format, va_list args);
};

} // namespace uipbr
