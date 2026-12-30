// What GitHub's answers mean. It asks nobody.
#include "../check_test.hpp"
#include "updates/updates.hpp"

int main() {
    expect(isNewerVersion("0.1.1", "0.1") && isNewerVersion("0.2", "0.1.9") && isNewerVersion("1.0", "0.9"), "a higher version is newer");
    expect(isNewerVersion("0.10", "0.9") && !isNewerVersion("0.9", "0.10"), "its parts are numbers, not letters");
    expect(!isNewerVersion("0.1", "0.1") && !isNewerVersion("0.1.0", "0.1") && !isNewerVersion("0.1", "0.1.1"), "the same or an older one isn't");
    for (const char* const nonsense : {"", ".", "1.", ".1", "1..2", "v2", "2-beta", "-1", "2 ", "99999999999999"}) {
        expect(!isNewerVersion(nonsense, "0.1"), "nor is what is no version");
    }
    expect(versionInAnswer(R"({"url": "x", "tag_name": "v0.1.1", "assets": [{"name": "a.zip"}]})") == "0.1.1", "the version is in the tag's name");
    expect(versionInAnswer(R"({"tag_name": "0.2"})") == "0.2", "with or without a v");
    for (const char* const answer : {"", "<html>", "{}", "[]", R"({"message": "Not Found"})", R"({"tag_name": 2})", R"({"tag_name": "nightly"})", R"({"tag_name": "v0.2 <b>"})"}) {
        expect(versionInAnswer(answer).empty(), "no other answer has one");
    }
    expect(UpdateCheck().newerVersion().empty(), "who hasn't asked knows of none");
    return finishTest("updates_test");
}
