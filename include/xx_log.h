#pragma once

#include <stdexcept>
#include <string>
#include <string_view>

namespace xx {

    // Synchronously append a diagnostic before an exception escapes the engine.
    void LogError(std::string_view message, char const* file = nullptr, int line = 0) noexcept;

    [[noreturn]] void ThrowLogged(std::string message, char const* file, int line);
    [[noreturn]] void ThrowLogged(std::string_view message, char const* file, int line);
    [[noreturn]] void ThrowLogged(char const* message, char const* file, int line);
    [[noreturn]] void ThrowLogged(std::logic_error exception, char const* file, int line);

}

#define XX_LOG_ERROR(message) ::xx::LogError((message), __FILE__, __LINE__)
#ifndef XX_ENABLE_ERROR_TRACE
#define XX_ENABLE_ERROR_TRACE 0
#endif
#if XX_ENABLE_ERROR_TRACE
#define XX_LOG_ERROR_TRACE(message) XX_LOG_ERROR(message)
#else
#define XX_LOG_ERROR_TRACE(message) ((void)0)
#endif
#define XX_THROW(message) ::xx::ThrowLogged((message), __FILE__, __LINE__)
#define XX_THROW_LOGIC(message) ::xx::ThrowLogged(std::logic_error((message)), __FILE__, __LINE__)
