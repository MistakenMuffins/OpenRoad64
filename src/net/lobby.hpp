// What the players of an online game see of each other besides the race: who is there, who is ready, and what they write.
// The host has it and tells it. None of it is in the World, so it can't change a race.
#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "game/world.hpp"

constexpr std::size_t MAX_CHAT_BYTES = 240;   // of one line; what is longer gets cut
constexpr std::size_t CHAT_LINES_KEPT = 50;   // at the host for those who come later, and at each client

// What the host decides about a race. All of it is sent.
struct RaceSetup {
    TextId track;
    RaceRules rules;  // has_own_randoms is always on
    OriginalBugs bugs = OriginalBugs::defaults(BugScope::IN_RACE);
};

struct LobbyPlayer {
    std::uint32_t number = 0;  // Rider::player. Nobody else ever gets the same one
    std::uint32_t pc = 0;      // the number of the first player at the same PC; the host can only remove all of those
    std::string name;
    TextId bike;  // what he wants to ride next
    RiderFigure figure;
    bool is_ready = false;
    bool is_host = false;
    bool is_own = false;   // at this PC
    bool is_away = false;  // nothing is heard from his PC
    int ping_ms = 0;       // there and back, as the host measures it
};

struct ChatLine {
    std::uint32_t number = 0;  // counts on, so that a new line is easy to notice
    std::uint32_t player = 0;  // LobbyPlayer::number; perhaps he has left
    std::string name;          // as it was then
    std::string text;
};

struct LobbyState {
    std::vector<LobbyPlayer> players;  // in the order in which their PCs came
    std::deque<ChatLine> chat;         // the oldest first
    // While is_race_on, that race. Else what the host has chosen for the next one.
    RaceSetup race;
    bool is_race_on = false;
    bool is_picking = false;  // the race is chosen, and begins once everybody is ready with his bike
};

// How often one connection may write: some lines at once, then one each second. The client keeps to a little less than
// the host allows, so that nothing honest is dropped when lines arrive closer together than they were sent.
class ChatLimit {
public:
    explicit ChatLimit(double lines_at_once) : m_most(lines_at_once), m_left(lines_at_once) {}

    // Whether another line is allowed now, in seconds. If so, it counts.
    bool take(double now) {
        m_left = std::min(m_left + std::max(now - m_last, 0.0), m_most);
        m_last = now;
        if (m_left < 1) {
            return false;
        }
        m_left -= 1;
        return true;
    }

private:
    double m_most;
    double m_left;
    double m_last = 0;
};
constexpr double CLIENT_LINES_AT_ONCE = 5;
constexpr double HOST_LINES_AT_ONCE = 8;
