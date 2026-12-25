#pragma once
#include <filesystem>
#include <string>

#include "debug/log.hpp"

// What the player sees after a crash. Without the crash handler in the build, these do nothing.

// Installs the crash handler, with the message in built-in English: no language file is read yet.
void installCrashReports(const std::filesystem::path& folder, const std::string& program_version);

// Takes the message from the chosen language. Call it whenever that changes.
void translateCrashMessage();

#if OR64_CRASH_HANDLER
struct CrashMessage {
    wchar_t title[256];
    wchar_t text[2400];
};

// The message in the player's language, from the one the crash handler made. For the test too.
const CrashMessage& crashMessage(const wchar_t* title, const wchar_t* text);
#endif
