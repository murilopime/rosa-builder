// SPDX-License-Identifier: GPL-2.0-only
// Kept apart from raylib, whose names clash with those of windows.h.
#include "file_dialogs.hpp"

#include <stdexcept>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace pafta::app_internal {

void start_game(const std::filesystem::path& exe) {
#ifdef _WIN32
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process{};
    auto command = L"\"" + exe.wstring() + L"\"";
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, exe.parent_path().c_str(), &startup, &process)) {
        throw std::runtime_error("Windows could not start the game (error " + std::to_string(GetLastError()) + ")");
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
#else
    (void)exe;
    throw std::runtime_error("The game only opens on Windows");
#endif
}

}
