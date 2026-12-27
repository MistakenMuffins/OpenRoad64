// A single race of the original with a human player, whose controller we hold.
//
//     OriginalRace race(game, {.name = "wild", .track = 3, .driver = Driver::WILD});
//     race.start();
//     while (race.step()) { ... race.memory() ... }
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "console.hpp"
#include "game_memory.hpp"

// How the player rides. All follow the road by themselves.
enum class Driver {
    STEADY,   // full throttle on the road
    WILD,     // off the road, wheelies, hard brakes, into walls, and now and then thrown into the air
    DAWDLER,  // stops, starts, burns his tires and turns
    VISITOR,  // put down in the water and in the air before a wall, to hop over it, in turn
};

struct RaceSetup {
    std::string name;
    int track = 0;                              // 0 to 37
    RaceLevel level = RaceLevel::LEVEL_1;       // up to INSANITY
    GameMode mode = GameMode::THRASH;
    int bike = 0;                               // the player's: the original's number, see bikeId()
    int riders = 11;                            // with the player, without the police
    int police = 2;
    float traffic_per_km = 0;
    float people_per_km = 0;
    Driver driver = Driver::STEADY;
    u32 seed = 1;
    float seconds = 40;                         // of the race; 3 more go by before the start
    int frames_per_second = 30;                 // the original gets 20 to 30
    // 0, or how many players: then the original's setup for several does it. They all hold the same controller.
    int multi_players = 0;
    std::vector<std::string> left_out = {};     // functions of the original that do nothing in this race
    bool shows_results = false;                 // the race goes on behind them, until its time is over
    bool has_sounds = false;                    // the original also works out its sounds, with numbers from the race's row
};

class OriginalRace {
public:
    OriginalRace(const OriginalGame& game, RaceSetup setup);

    void start();  // up to the countdown, where all bikes stand in their places
    bool step();   // one frame; false once the time is over or the race is left

    // Everything at this moment, to go on from there again and again.
    ConsoleState save() const { return m_console.save(); }
    void load(const ConsoleState& state) { m_console.load(state); }

    // Who drives instead of the setup's driver, if set.
    std::function<Controller()> drive;

    Console& console() { return m_console; }
    GameMemory& memory() { return m_memory; }
    const RaceSetup& setup() const { return m_setup; }
    float raceSeconds();

private:
    void runFrame() { m_console.run(); }
    void setUpRace();
    Controller autopilot();
    void throwAround();
    void visit();
    void burnTires();

    RaceSetup m_setup;
    Console m_console;
    GameMemory m_memory;
    Random m_random;  // only for the driver
    int m_frame = 0;  // since the start
    float m_wanted_offset = 0;
    int m_next_change = 0;
    u16 m_stunt_buttons = 0;
    s8 m_stunt_stick_y = 0;
};
