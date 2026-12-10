#include "xx_includes.h"
#include "xx_log.h"
#include "xx_string.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace xx {
namespace {

    std::mutex& ErrorLogMutex() noexcept {
        static std::mutex mutex;
        return mutex;
    }

    std::filesystem::path ErrorLogPath() {
#if defined(_WIN32)
        std::wstring buffer(32768, L'\0');
        auto length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length && length < buffer.size()) {
            buffer.resize(length);
            return std::filesystem::path(buffer).parent_path() / L"xx_error.log";
        }
#endif
        return std::filesystem::current_path() / "xx_error.log";
    }

    std::string ErrorLogLine(std::string_view message, char const* file, int line) {
        using namespace std::chrono;
        auto now = system_clock::now();
        auto time = system_clock::to_time_t(now);
        auto millis = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;
        std::tm local{};
#if defined(_WIN32)
        localtime_s(&local, &time);
#else
        localtime_r(&time, &local);
#endif

        char timestamp[64]{};
        std::snprintf(timestamp, sizeof(timestamp), "%04d-%02d-%02d %02d:%02d:%02d.%03lld",
            local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
            local.tm_hour, local.tm_min, local.tm_sec,
            static_cast<long long>(millis.count()));

        std::string result;
        result.reserve(message.size() + 128);
        result += '[';
        result += timestamp;
        result += "] ERROR";
        if (file && *file) {
            result += " [";
            result += file;
            if (line > 0) {
                result += ':';
                result += std::to_string(line);
            }
            result += ']';
        }
        result += ' ';
        result.append(message.data(), message.size());
        result += '\n';
        return result;
    }

}

void LogError(std::string_view message, char const* file, int line) noexcept {
    try {
        auto text = ErrorLogLine(message, file, line);
        std::lock_guard lock(ErrorLogMutex());
        auto path = ErrorLogPath();
        {
            std::ofstream output(path, std::ios::binary | std::ios::app);
            if (output) {
                output.write(text.data(), static_cast<std::streamsize>(text.size()));
                output.flush();
            }
        }
#if defined(_WIN32)
        OutputDebugStringA(text.c_str());
#endif
        std::fwrite(text.data(), 1, text.size(), stderr);
        std::fflush(stderr);
        ConsoleWriteError(text);      // in-game console, when a GameBase console exists
    }
    catch (...) {
        // Error reporting must never replace the original exception.
    }
}

[[noreturn]] void ThrowLogged(std::string message, char const* file, int line) {
    LogError(message, file, line);
    throw std::move(message);
}

[[noreturn]] void ThrowLogged(std::string_view message, char const* file, int line) {
    LogError(message, file, line);
    throw message;
}

[[noreturn]] void ThrowLogged(char const* message, char const* file, int line) {
    LogError(message ? std::string_view(message) : std::string_view{}, file, line);
    throw std::string(message ? message : "");
}

[[noreturn]] void ThrowLogged(std::logic_error exception, char const* file, int line) {
    LogError(exception.what(), file, line);
    throw std::move(exception);
}

}
