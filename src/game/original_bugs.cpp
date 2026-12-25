#include "original_bugs.hpp"

std::string settingName(OriginalBug bug) {
    std::string name(ORIGINAL_BUGS[static_cast<std::size_t>(bug)].constant);
    for (char& c : name) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return name;
}

std::optional<OriginalBug> findBug(std::string_view setting_name) {
    for (const OriginalBugInfo& info : ORIGINAL_BUGS) {
        if (settingName(info.bug) == setting_name) {
            return info.bug;
        }
    }
    return std::nullopt;
}
