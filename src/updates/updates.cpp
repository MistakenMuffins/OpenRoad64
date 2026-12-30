#include "updates/updates.hpp"

#include <algorithm>
#include <charconv>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "core/json.hpp"
#include "debug/log.hpp"
#include "updates/web_text.hpp"

namespace {

constexpr const char* HOST = "api.github.com";
constexpr const char* PATH = "/repos/MistakenMuffins/OpenRoad64/releases/latest";  // no drafts and no pre-releases

std::optional<std::vector<int>> numbersOf(std::string_view version) {
    std::vector<int> numbers;
    const char* at = version.data();
    const char* const end = at + version.size();
    while (true) {
        int number = 0;
        const auto [after, error] = std::from_chars(at, end, number);
        if (error != std::errc() || number < 0) {
            return std::nullopt;
        }
        numbers.push_back(number);
        if (after == end) {
            return numbers;
        }
        if (*after != '.') {
            return std::nullopt;
        }
        at = after + 1;
    }
}

}  // namespace

bool isNewerVersion(std::string_view version, std::string_view than) {
    std::optional<std::vector<int>> ours = numbersOf(than), theirs = numbersOf(version);
    if (!ours || !theirs) {
        return false;
    }
    const std::size_t size = std::max(ours->size(), theirs->size());  // 0.1 is the same as 0.1.0
    ours->resize(size);
    theirs->resize(size);
    return *theirs > *ours;
}

std::string versionInAnswer(std::string_view answer) {
    std::string error;
    const std::optional<Json> json = parseJson(answer, error);
    const Json* const member = json ? json->find("tag_name") : nullptr;
    const std::string* const tag = member != nullptr ? member->as<std::string>() : nullptr;
    if (tag == nullptr) {
        return "";
    }
    const std::string version = tag->starts_with('v') ? tag->substr(1) : *tag;
    return numbersOf(version) ? version : "";
}

struct UpdateCheck::Answer {
    std::mutex mutex;
    std::string newer_version;
};

void UpdateCheck::start(const std::string& own_version) {
    if (m_answer != nullptr) {
        return;
    }
    m_answer = std::make_shared<Answer>();
    // On its own, as an answer may take seconds, and nobody wants to wait for that when leaving the game.
    std::thread([answer = m_answer, own_version] {
        const std::optional<std::string> text = readWebText(HOST, PATH);
        const std::string version = text ? versionInAnswer(*text) : "";
        const bool is_newer = isNewerVersion(version, own_version);
        LOG_INFO("updates", "{}", version.empty() ? "nothing is known of newer versions" : is_newer ? "there is version " + version : "this is the newest version");
        if (is_newer) {
            const std::lock_guard lock(answer->mutex);
            answer->newer_version = version;
        }
    }).detach();
}

std::string UpdateCheck::newerVersion() const {
    if (m_answer == nullptr) {
        return "";
    }
    const std::lock_guard lock(m_answer->mutex);
    return m_answer->newer_version;
}
