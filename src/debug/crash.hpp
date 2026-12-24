// The crash handler. Each crash gets a folder with report.txt, for people, and crash.dmp, a
// minidump for Visual Studio or WinDbg. They stay on this PC; nothing is sent anywhere.
#pragma once

#include "log.hpp"

#if OR64_CRASH_HANDLER

#include <string>

struct CrashSettings {
    std::filesystem::path folder;  // gets one folder per crash
    std::string program_version;   // for the report, such as "Open Road 64 0.1"
    // The message box for the player, in the player's language. The crash's folder is added below
    // the text. No text: no box.
    std::string message_title;
    std::string message_text;
    // Shows the message in another way, such as for tests. Null: a Windows message box.
    void (*show_message)(const wchar_t* title, const wchar_t* text) = nullptr;
};

// Call it first thing in main(): threads that already run aren't fully covered.
void installCrashHandler(const CrashSettings& settings);

// Ends the program here with a crash report.
[[noreturn]] void crashNow(const char* what);

#else

#include <cstdlib>

// A macro, so that the settings and their texts aren't in the program either.
#define installCrashHandler(...) ((void)0)
[[noreturn]] inline void crashNow(const char*) {
    std::abort();
}

#endif
