// Whether there is a newer version of the game.
//
//     UpdateCheck updates;
//     updates.start(OR64_VERSION);                  // asks GitHub, once
//     if (!updates.newerVersion().empty()) { ... }  // every picture; empty until there is an answer
//
// It only asks: nothing is downloaded or changed. The player gets a new version from RELEASES_PAGE in a browser. GitHub is told
// nothing but the program's name, though as with every page it sees the PC's address. Without an answer there is just no news.
#pragma once

#include <memory>
#include <string>
#include <string_view>

constexpr const char* RELEASES_PAGE = "https://github.com/MistakenMuffins/OpenRoad64/releases/latest";
constexpr const char* DISCORD_INVITE = "https://discord.gg/R2DrzDS9vx";

// "0.1.1" is newer than "0.1", and "0.10" than "0.9". What isn't made of numbers and points is never newer.
bool isNewerVersion(std::string_view version, std::string_view than);

// The version in GitHub's answer about the latest release, "0.2" for the tag "v0.2". Empty if there is none in it.
std::string versionInAnswer(std::string_view answer);

// Use it on one thread only.
class UpdateCheck {
public:
    // Does nothing the second time. The program never waits for it, not even at its end.
    void start(const std::string& own_version);
    // Empty if there is none, or none is known yet.
    std::string newerVersion() const;

private:
    struct Answer;
    std::shared_ptr<Answer> m_answer;
};
