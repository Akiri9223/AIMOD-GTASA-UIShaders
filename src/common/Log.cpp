#include "common/Log.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <mutex>

namespace uipbr {
namespace {

std::mutex g_logMutex;
std::ofstream* g_stream = nullptr;
bool g_debugEnabled = false;
std::filesystem::path g_logPath;

const char* LevelTag(LogLevel level) {
    switch (level) {
    case LogLevel::Debug:
        return "D";
    case LogLevel::Info:
        return "I";
    case LogLevel::Warning:
        return "W";
    case LogLevel::Error:
        return "E";
    }
    return "?";
}

void RotateIfNeeded() {
    if (!g_stream || !g_stream->is_open()) {
        return;
    }
    g_stream->flush();
    std::error_code ec;
    const auto size = std::filesystem::file_size(g_logPath, ec);
    if (ec || size < 4u * 1024u * 1024u) {
        return;
    }

    g_stream->close();
    auto oldPath = g_logPath;
    oldPath += L".old";
    std::filesystem::remove(oldPath, ec);
    std::filesystem::rename(g_logPath, oldPath, ec);
    g_stream->open(g_logPath, std::ios::out | std::ios::app);
}

} // namespace

bool Log::Initialize(const std::filesystem::path& logPath, bool debugEnabled) {
    std::lock_guard<std::mutex> lock(g_logMutex);
    delete g_stream;
    g_stream = nullptr;
    g_debugEnabled = debugEnabled;
    g_logPath = logPath;

    std::error_code ec;
    if (g_logPath.has_parent_path()) {
        std::filesystem::create_directories(g_logPath.parent_path(), ec);
    }

    g_stream = new std::ofstream(g_logPath, std::ios::out | std::ios::app);
    if (!g_stream->is_open()) {
        delete g_stream;
        g_stream = nullptr;
        return false;
    }

    SYSTEMTIME time{};
    GetLocalTime(&time);
    *g_stream << "\n===== UIShaders " << time.wYear << '-' << time.wMonth << '-' << time.wDay << ' '
              << time.wHour << ':' << time.wMinute << ':' << time.wSecond << " =====\n";
    g_stream->flush();
    return true;
}

void Log::Shutdown() {
    std::lock_guard<std::mutex> lock(g_logMutex);
    if (g_stream) {
        g_stream->flush();
        g_stream->close();
        delete g_stream;
        g_stream = nullptr;
    }
    g_debugEnabled = false;
}

void Log::SetDebugEnabled(bool enabled) {
    g_debugEnabled = enabled;
}

bool Log::DebugEnabled() {
    return g_debugEnabled;
}

void Log::Debug(const char* format, ...) {
    if (!g_debugEnabled) {
        return;
    }
    va_list args;
    va_start(args, format);
    Write(LogLevel::Debug, format, args);
    va_end(args);
}

void Log::Info(const char* format, ...) {
    va_list args;
    va_start(args, format);
    Write(LogLevel::Info, format, args);
    va_end(args);
}

void Log::Warning(const char* format, ...) {
    va_list args;
    va_start(args, format);
    Write(LogLevel::Warning, format, args);
    va_end(args);
}

void Log::Error(const char* format, ...) {
    va_list args;
    va_start(args, format);
    Write(LogLevel::Error, format, args);
    va_end(args);
}

void Log::Write(LogLevel level, const char* format, va_list args) {
    char message[2048]{};
    std::vsnprintf(message, sizeof(message), format, args);

    SYSTEMTIME time{};
    GetLocalTime(&time);

    char line[2304]{};
    std::snprintf(line, sizeof(line), "[%02u:%02u:%02u.%03u] [%s] %s\n", time.wHour, time.wMinute,
                  time.wSecond, time.wMilliseconds, LevelTag(level), message);

    std::lock_guard<std::mutex> lock(g_logMutex);
    OutputDebugStringA(line);
    if (g_stream && g_stream->is_open()) {
        *g_stream << line;
        g_stream->flush();
    }
    RotateIfNeeded();
}

} // namespace uipbr
