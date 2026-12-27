// Compares our functions with the original's, call by call, while the original's races run:
//
//     int main() {
//         return runCallTest("body_calls", {
//             {.function = "RR_bodyPredictLinear",
//              .ours = [](Call& call) { call.result(RR_bodyPredictLinear(call.body(0), call.ride().length)); }},
//         });
//     }
//
// Whenever a race calls the function, the whole race is read into a World first. Ours changes that World,
// the original changes its RAM, and then every member of every bike and rider must have the same bits. So
// this also finds what a function changes that it shouldn't. See docs/physics.md.
#pragma once

#include <deque>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "game_memory.hpp"
#include "race.hpp"

// One call of the original's function: what it was given, as our types. Things that belong to a rider of
// the race are in world(); others, such as a vector on the stack, are read when they are asked for and
// compared too. The numbers are those of the original's arguments, from 0.
class Call {
public:
    World& world() { return m_world; }
    Ride& ride() { return m_ride; }

    // For Racer*, Bike* and Rider*. Whoever isn't in the race makes the call count as skipped.
    ::Rider& racer(int argument);
    Bike& bike(int argument);
    RiderBody& rider(int argument);
    VehicleId vehicleId(int argument);  // for Traffic*
    Vehicle& vehicle(int argument) { return *m_world.vehicles.find(vehicleId(argument)); }
    PersonId personId(int argument);  // for Prop*
    Person& person(int argument) { return *m_world.people.find(personId(argument)); }
    // The kind of a bike in the race.
    const BikeKind& kind(const Bike& bike);
    ::Rider& owner(const Bike& bike);

    Body& body(int argument);  // anybody's, also of a vehicle, a person or a weapon
    BikeWheel& wheel(int argument);
    GroundPoint& point(int argument);
    Vec3f& vec3(int argument) { return vec3At(raw(argument), argument); }
    Vec3f& vec3At(u32 address, int argument);  // one in a struct that the argument points to
    Vec2f& vec2(int argument);
    float& number(int argument);  // f32*
    int integer(int argument) const { return static_cast<int>(raw(argument)); }
    // For f32 arguments; realFirst for the first two if there are only f32 before them: those are passed
    // in other registers.
    float real(int argument) const;
    float realFirst(int argument) const;
    // For variations: the original gets the new one too.
    void changeReal(int argument, float value);
    void changeRealFirst(int argument, float value);
    u32 raw(int argument) const;

    // What our function returned.
    void result(float value);
    void result(int value);
    void result(bool value) { result(static_cast<int>(value)); }

    // What the original should leave in a u16 that it was given the address of; only the bits of the mask count.
    void leaves(int argument, u16 value, u16 mask = 0xFFFF) { m_left.push_back({argument, value, mask}); }

    // This call can't be compared, for example because it is about traffic. The report counts them.
    [[noreturn]] void skip(const char* why);

    // Reads more of the original's memory, for what isn't in our World yet.
    GameMemory& memory() { return m_memory; }

private:
    friend class CallTester;
    struct Skipped {
        const char* why;
    };
    template <typename T>
    struct Loose {
        u32 address;
        int argument;
        T value;
    };

    Call(GameMemory& memory, World& world, const Registers& registers);
    void writeLoose();                          // after a variation changed them
    std::vector<Difference> compareLoose();
    ::Rider& riderOf(RiderId id);

    GameMemory& m_memory;
    World& m_world;
    std::vector<RideEvent> m_events;
    Ride m_ride;
    Registers m_registers;
    std::deque<Loose<Body>> m_bodies;  // deques: what they hold stays where it is
    std::deque<Loose<GroundPoint>> m_points;
    std::deque<Loose<Vec3f>> m_vec3s;
    std::deque<Loose<Vec2f>> m_vec2s;
    std::deque<Loose<float>> m_numbers;
    struct Left {
        int argument;
        u16 value;
        u16 mask;
    };
    std::vector<Left> m_left;
    enum class Result { NONE, FLOAT, INT } m_result_kind = Result::NONE;
    float m_float_result = 0;
    int m_int_result = 0;
};

struct CallCheck {
    const char* function;               // the original's name
    std::function<void(Call&)> ours;    // calls ours with the same arguments
    // After each real call it is tried this many times more with something changed: `vary` may change
    // everything in the call's World and arguments.
    int variations = 0;
    std::function<void(Call&, Random&)> vary = nullptr;
    int only_every = 1;                 // compare only each so many-th call, for what is called all the time
    int least_calls = 1;                // the test fails with fewer
    // To test what a bug's switch does: ours runs with this one off. Then members whose name has one of
    // these texts in it may differ, and must at least once; all others must still be the same.
    std::optional<OriginalBug> without = std::nullopt;
    std::vector<std::string> may_differ = {};
    bool is_all_fixed = false;          // ours runs with all of them off and still has to do the same
};

// Changes a number a little, or now and then to something quite different.
void vary(Random& random, float& number, float most);
void vary(Random& random, Vec3f& v, float most);

// 8 races on several tracks, levels and bikes with all kinds of drivers, side by side.
std::span<const RaceSetup> standardRaces();

// Runs the races and compares all calls. Prints a line for each function and the first differences.
// The result is main()'s: 0 if every bit was the same. Without the ROM it says "skipped: no ROM".
int runCallTest(const char* name, const std::vector<CallCheck>& checks, std::span<const RaceSetup> races = standardRaces());

// The files that CMake was told about; nothing without them.
std::shared_ptr<const OriginalGame> originalGameForTests();
