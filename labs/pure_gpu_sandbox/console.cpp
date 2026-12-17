#include <cstdio>
#include <string_view>

// Route framework diagnostics to stderr when building without the engine UI.
namespace xx {
void ConsoleWriteError(std::string_view text) noexcept {
    std::fwrite(text.data(), 1, text.size(), stderr);
}
}
