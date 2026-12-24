#include "check.hpp"

#include <cstring>
#include <vector>

#include "callstack.hpp"
#include "crash.hpp"
#include "platform.hpp"

namespace {

std::atomic<bool> s_stop_on_failure = true;

// The length of the first value's name: up to a comma that isn't inside brackets or quotes.
std::size_t firstNameLength(const char* names) {
    int depth = 0;
    char quote = '\0';
    std::size_t length = 0;
    for (; names[length] != '\0'; length++) {
        const char c = names[length];
        if (quote != '\0') {
            if (c == '\\' && names[length + 1] != '\0') {
                length++;
            } else if (c == quote) {
                quote = '\0';
            }
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (std::strchr("([{", c) != nullptr) {
            depth++;
        } else if (std::strchr(")]}", c) != nullptr) {
            depth--;
        } else if (c == ',' && depth == 0) {
            break;
        }
    }
    return length;
}

}  // namespace

void setStopOnFailedCheck(bool stop) {
    s_stop_on_failure = stop;
}

void addCheckValue(std::string& text, const char*& names, const std::string& value) {
    const std::size_t length = firstNameLength(names);
    text += std::format("; {} = {}", std::string_view(names, length), value);
    names += length;
    while (*names == ',' || *names == ' ') {
        names++;
    }
}

bool reportFailedCheck(const CheckPlace& place, unsigned failures, const std::string& text) {
    std::string message = std::format("CHECK({}) failed: {}", place.condition, text);
    const std::string summary = std::format("{}  ({}:{})", message, place.file, place.line);
    if (failures > 1) {
        message += std::format(" [failed {} times here]", failures);
    }
    std::vector<char> memory(32 * 1024);
    TextBuffer stack(memory.data(), memory.size());
    addThisCallStack(stack, 2);  // without this function and checkFailed()
    message += "\n";
    message += stack.text();
    writeLog(LOG_LEVEL_ERROR, "check", place.file, place.line, message);

    if (debuggerAttached()) {
        return true;
    }
    if (s_stop_on_failure) {
        crashNow(summary.c_str());
    }
    return false;
}
