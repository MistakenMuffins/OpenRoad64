// Finds the games that others host nearby: asks everybody in this PC's own networks once a second, and lists who answers.
// Games on the internet can't be found this way; for those one needs the address. Nothing is sent before it is made.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/text_id.hpp"
#include "net/transport.hpp"

constexpr std::size_t FIND_BYTES = 256;  // of a FIND, padded: no answer is longer
enum GameFlags : std::uint8_t { GAME_HAS_RACE = 1 };

struct FoundGame {
    Address address;
    std::string name;  // of the host
    int players = 0;
    bool is_race_on = false;
    bool is_other_version = false;  // of the program: then the rest isn't known, and nobody can join
    TextId track;                   // of the race, or of the next one
    std::uint64_t number = 0;       // each game has its own
    double heard_at = 0;
};

class GameSearch {
public:
    // Asks at each of these addresses.
    GameSearch(std::unique_ptr<Transport> transport, std::vector<Address> where);

    void update(double now);  // in seconds
    const std::vector<FoundGame>& games() const { return m_games; }  // the first one found first

private:
    void receive(Address from, const Bytes& packet, double now);

    std::unique_ptr<Transport> m_transport;
    std::vector<Address> m_where;
    std::vector<FoundGame> m_games;
    std::uint64_t m_number;  // of our questions, so that nobody can answer who hasn't heard them
    double m_asked_at = -1;
};
