// Why a race ended, or never began, for this player. The keys are for langText().
#pragma once

#include <string>

struct EndReason {
    std::string key;     // one of those below; empty while nothing has ended
    std::string detail;  // for the language text's {detail} and the log: a mod, a script's error
};

// For a client:
constexpr const char* END_LEFT = "net.end.left";
constexpr const char* END_NO_ANSWER = "net.end.no_answer";
constexpr const char* END_HOST_LEFT = "net.end.host_left";
constexpr const char* END_DROPPED = "net.end.dropped";
constexpr const char* END_REMOVED = "net.end.removed";
constexpr const char* END_FULL = "net.end.full";
constexpr const char* END_OTHER_VERSION = "net.end.other_version";
constexpr const char* END_MODS_REFUSED = "net.end.mods_refused";
constexpr const char* END_MODS_MISSING = "net.end.mods_missing";  // and the host doesn't send them
constexpr const char* END_BAD_MOD = "net.end.bad_mod";
constexpr const char* END_MOD_TOO_LARGE = "net.end.mod_too_large";
constexpr const char* END_CONTENT_DIFFERS = "net.end.content_differs";
constexpr const char* END_BAD_HOST = "net.end.bad_host";
// For a client and a host:
constexpr const char* END_MOD_FAILED = "net.end.mod_failed";
// For a host:
constexpr const char* END_MODS_DONT_FIT = "net.end.mods_dont_fit";
constexpr const char* END_NO_TRACK = "net.end.no_track";
constexpr const char* END_HOST_STOPPED = "net.end.host_stopped";
