// The same program is built with the switches on and off, and looks for the tools' texts in its
// own file. It must build in both cases, too.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

#include "quiet.hpp"

#include "debug/check.hpp"
#include "debug/crash.hpp"
#include "debug/log.hpp"
#include "debug/watchdog.hpp"

namespace {

int s_evaluated = 0;
volatile bool s_true = true;  // the compiler must not know that the CHECK passes
int s_failures = 0;

[[maybe_unused]] bool evaluate() {
    s_evaluated++;
    return s_true;
}

void expect(const char* name, bool found, bool wanted) {
    const bool good = found == wanted;
    std::printf("%-4s  %s: %s\n", good ? "ok" : "FAIL", name, found ? "present" : "gone");
    s_failures += good ? 0 : 1;
}

}  // namespace

int main(int, char** argv) {
    keepErrorsQuiet();
    installCrashHandler({"switches_test_out", "MARK_version, a text too long to end up inside an instruction", "", ""});
    startWatchdog(5.0);
    reportAlive();
    LOG_INFO("test", "MARK_info");
    LOG_DEBUG("test", "MARK_debug {}", evaluate());
    CHECK(evaluate(), "MARK_check", evaluate());
    CHECK_FINITE(evaluate() ? 1.0f : 2.0f);
    stopWatchdog();

    std::ifstream file(argv[0], std::ios::binary);
    const std::string program(std::istreambuf_iterator<char>(file), {});
    // The texts to look for are written backwards here, or each would always find itself.
    const auto has = [&program](std::string backwards) {
        return program.find(std::string(backwards.rbegin(), backwards.rend())) != std::string::npos;
    };
    expect("info log text", has("ofni_KRAM"), true);
    expect("debug log text", has("gubed_KRAM"), OR64_DEV_TOOLS);
    expect("CHECK message", has("kcehc_KRAM"), OR64_DEV_TOOLS);
    expect("CHECK condition", has(")(etaulave"), OR64_DEV_TOOLS);
    expect("watchdog text", has("nezorf neeb sah pool niam eht"), OR64_DEV_TOOLS);
    expect("arguments that were evaluated", s_evaluated > 0, OR64_DEV_TOOLS);
    expect("version text for reports", has("noitcurtsni na edisni pu dne ot gnol oot txet a ,noisrev_KRAM"), OR64_CRASH_HANDLER);
    expect("crash report text", has("senil gol tsaL"), OR64_CRASH_HANDLER);
    expect("dbghelp import", has("lld.plehgbd"), OR64_DEV_TOOLS || OR64_CRASH_HANDLER);
    expect("call stack import", has("xEklaWkcatS"), OR64_DEV_TOOLS || OR64_CRASH_HANDLER);
    expect("minidump import", has("pmuDetirWpmuDiniM"), OR64_CRASH_HANDLER);
    return s_failures == 0 ? 0 : 1;
}
