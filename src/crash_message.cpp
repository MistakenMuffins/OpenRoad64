#include "crash_message.hpp"

#include "debug/crash.hpp"

#if OR64_CRASH_HANDLER

#define NOMINMAX
#include <windows.h>

#include <atomic>
#include <cwchar>
#include <iterator>

#include "core/lang.hpp"

namespace {

constexpr const char* BUILT_IN_TITLE = "Open Road 64 has crashed";
constexpr const char* BUILT_IN_TEXT = "Sorry, Open Road 64 has crashed. A report of what went wrong is in this folder:";

// Made ready beforehand, because after a crash neither the heap nor the texts can be trusted.
wchar_t s_title[256];
wchar_t s_text[1024];
std::atomic<bool> s_translated = false;

bool toWide(const std::string& text, wchar_t* out, size_t size) {
    return MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, out, static_cast<int>(size)) != 0;
}

// Runs on the crash handler's own thread.
void showCrashMessage(const wchar_t* title, const wchar_t* text) {
    const CrashMessage& message = crashMessage(title, text);
    MessageBoxW(nullptr, message.text, message.title, MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
}

}  // namespace

void installCrashReports(const std::filesystem::path& folder, const std::string& program_version) {
    installCrashHandler({folder, program_version, BUILT_IN_TITLE, BUILT_IN_TEXT, showCrashMessage});
}

void translateCrashMessage() {
    s_translated = false;  // a crash in here shows the built-in message
    const std::string title = langText("crash.title");
    const std::string text = langText("crash.text");
    // Without lang/en.json there is only the key.
    if (title != "crash.title" && text != "crash.text") {
        s_translated = toWide(title, s_title, std::size(s_title)) && toWide(text, s_text, std::size(s_text));
    }
}

const CrashMessage& crashMessage(const wchar_t* title, const wchar_t* text) {
    static CrashMessage s_message;
    // The crash handler puts the report's folder below our text, as the last line.
    const wchar_t* const line_end = std::wcsrchr(text, L'\n');
    if (s_translated && line_end != nullptr) {
        std::swprintf(s_message.title, std::size(s_message.title), L"%ls", s_title);
        std::swprintf(s_message.text, std::size(s_message.text), L"%ls\n\n%ls", s_text, line_end + 1);
    } else {
        std::swprintf(s_message.title, std::size(s_message.title), L"%ls", title);
        std::swprintf(s_message.text, std::size(s_message.text), L"%ls", text);
    }
    return s_message;
}

#else

void installCrashReports(const std::filesystem::path&, const std::string&) {}
void translateCrashMessage() {}

#endif
