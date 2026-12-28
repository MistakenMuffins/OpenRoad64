#include "mods/lua_orders.hpp"

#include <algorithm>
#include <cmath>

#include "game/riders/cpu_attack.hpp"
#include "mods/lua_args.hpp"

namespace {

constexpr float SLOWEST_ORDER = 0.1f;    // metres a second
constexpr float LONGEST_PRESS = 100000;  // seconds

// A RiderInput counts like the N64's stick: up to 5 is nothing, and from 55 on it is full.
constexpr float STICK_DEAD = 5;
constexpr float STICK_WAY = 50;
constexpr float FULL_THROTTLE = 255;

std::int8_t toStick(float part) { return static_cast<std::int8_t>(part == 0 ? 0 : std::lround(std::copysign(STICK_DEAD, part) + part * STICK_WAY)); }
float fromStick(std::int8_t stick) { return stick == 0 ? 0 : (static_cast<float>(stick) - std::copysign(STICK_DEAD, static_cast<float>(stick))) / STICK_WAY; }

float readNumber(const Options& options, const char* name, float least, float most) {
    const CallName place = options.placeOf(name);
    const float number = toFloat(place, "a number", options.get(name));
    if (!(number >= least && number <= most)) {
        fail("{} must be from {} to {}, got {}", place.text(), least, most, number);
    }
    return number;
}

bool isFalse(const Options& options, const char* name) {
    const sol::object given = options.get(name);
    return given.get_type() == sol::type::boolean && !given.as<bool>();
}

// { RideButton.WHEELIE, RideButton.KICK }
RideButtons readButtons(const CallName& call, const sol::object& given) {
    if (given.get_type() != sol::type::table) {
        fail("{} needs a list such as {{ RideButton.WHEELIE }}, got {}", call.text(), describe(given));
    }
    RideButtons buttons;
    for (const auto& [number, button] : given.as<sol::table>()) {
        buttons.set(toEnum<RideButton>(call, button), true);
    }
    return buttons;
}
sol::table buttonsForLua(sol::state_view lua, RideButtons buttons) {
    sol::table list = lua.create_table();
    for (int i = 0; i < RIDE_BUTTON_COUNT; i++) {
        if (const auto button = static_cast<RideButton>(i); buttons.has(button)) {
            list.add(enumToText(button));
        }
    }
    return list;
}

// --- Orders ---

// `false` takes one back.
int riderSetOrders(World&, Rider& rider, const Args& args) {
    args.expectCount(1);
    const Options options(args, 0, {"offset", "dodges", "speed", "most_speed", "hold", "never"});
    RiderOrders orders = rider.orders;  // a mistake in one of them changes none
    if (options.has("offset")) {
        orders.has_offset = !isFalse(options, "offset");
        orders.offset = orders.has_offset ? readNumber(options, "offset", -FARTHEST_ORDER, FARTHEST_ORDER) : 0;
    }
    if (options.has("dodges")) {
        orders.dodges = toBool(options.placeOf("dodges"), "true or false", options.get("dodges"));
    }
    for (const auto& [name, speed] : {std::pair{"speed", &orders.speed}, std::pair{"most_speed", &orders.most_speed}}) {
        if (options.has(name)) {
            *speed = isFalse(options, name) ? 0 : readNumber(options, name, SLOWEST_ORDER, FASTEST_ORDER);
        }
    }
    for (const auto& [name, buttons] : {std::pair{"hold", &orders.held}, std::pair{"never", &orders.kept_off}}) {
        if (options.has(name)) {
            *buttons = isFalse(options, name) ? RideButtons() : readButtons(options.placeOf(name), options.get(name));
        }
    }
    rider.orders = orders;
    return 0;
}

int riderClearOrders(World&, Rider& rider, const Args& args) {
    args.expectCount(0);
    rider.orders = {};
    return 0;
}

sol::table controlsForLua(sol::state_view lua, const RiderOrders& orders) {
    const float throttle = static_cast<float>(orders.throttle) / FULL_THROTTLE;
    return lua.create_table_with("steer", fromStick(orders.steer), "pitch", fromStick(orders.pitch), "throttle", throttle, "buttons", buttonsForLua(lua, orders.buttons));
}

int riderOrders(const World& world, const Rider& rider, const Args& args) {
    sol::state_view lua(args.lua());
    const RiderOrders& orders = rider.orders;
    RideButtons pressed = orders.pressed;
    for (int i = 0; i < RIDE_BUTTON_COUNT; i++) {
        if (orders.press_until[static_cast<std::size_t>(i)] > world.step) {
            pressed.set(static_cast<RideButton>(i), true);
        }
    }
    sol::table given = lua.create_table_with("dodges", orders.dodges, "hold", buttonsForLua(lua, orders.held), "never", buttonsForLua(lua, orders.kept_off),
                                             "pressed", buttonsForLua(lua, pressed));
    if (orders.has_offset) {
        given.raw_set("offset", orders.offset);
    }
    if (orders.speed > 0) {
        given.raw_set("speed", orders.speed);
    }
    if (orders.most_speed > 0) {
        given.raw_set("most_speed", orders.most_speed);
    }
    if (orders.has_controls) {
        given.raw_set("controls", controlsForLua(lua, orders));
    }
    return giveBack(args, given);
}

// For the next step, or for so many seconds of the race. The World keeps in which step it ends, so nobody needs the script for it.
int riderPress(World& world, Rider& rider, const Args& args) {
    if (args.count() != 2) {
        args.expectCount(1);
    }
    const auto button = toEnum<RideButton>(args.call(), args[0]);
    if (args.count() == 1) {
        rider.orders.pressed.set(button, true);
        return 0;
    }
    const float seconds = toFloat(args.call(), "a button and a number of seconds", args[1]);
    if (!(seconds >= 0 && seconds <= LONGEST_PRESS)) {
        fail("{} needs from 0 to {} seconds, got {}", args.call().text(), LONGEST_PRESS, seconds);
    }
    const long rounded = std::lround(seconds * static_cast<float>(world.rules.steps_per_second));
    const long steps = seconds > 0 ? std::max(rounded, 1L) : 0;  // however short, it is a press
    rider.orders.press_until[static_cast<std::size_t>(button)] = world.step + static_cast<std::uint32_t>(steps);
    return 0;
}

// --- All controls ---

int riderSetControls(World&, Rider& rider, const Args& args) {
    args.expectCount(1);
    RiderOrders orders = rider.orders;
    orders.has_controls = args[0].get_type() != sol::type::lua_nil;
    orders.steer = orders.pitch = 0;
    orders.throttle = 0;
    orders.buttons = {};
    if (orders.has_controls) {
        const Options options(args, 0, {"steer", "pitch", "throttle", "buttons"});
        orders.steer = options.has("steer") ? toStick(readNumber(options, "steer", -1, 1)) : std::int8_t{0};
        orders.pitch = options.has("pitch") ? toStick(readNumber(options, "pitch", -1, 1)) : std::int8_t{0};
        orders.throttle = options.has("throttle") ? static_cast<std::uint8_t>(std::lround(readNumber(options, "throttle", 0, 1) * FULL_THROTTLE)) : std::uint8_t{0};
        orders.buttons = options.has("buttons") ? readButtons(options.placeOf("buttons"), options.get("buttons")) : RideButtons();
    }
    rider.orders = orders;
    return 0;
}

// --- What they decide themselves ---

int riderWants(ScriptState& state, const Rider& rider, const Args& args) {
    const CpuState& cpu = rider.cpu;
    // Whoever has finished or left doesn't decide any more, and what is kept there is old.
    if (!cpu.wants.is_known || !rider.is_active || rider.info.finished || rider.info.cop_finished || rider.control != RiderControl::COMPUTER) {
        return giveBack(args, sol::lua_nil);
    }
    sol::state_view lua(args.lua());
    sol::table wants = lua.create_table_with("offset", cpu.wants.offset, "throttle", cpu.wants.throttle / rider.machine.params.max_rpm, "brakes",
                                             cpu.wants.buttons.has(RideButton::BRAKE), "buttons", buttonsForLua(lua, cpu.wants.buttons));
    for (const RiderId target : {cpu.main_target, cpu.near_target}) {
        if (wantsToHit(cpu, target) && state.world->riders.find(target) != nullptr) {
            wants.raw_set("target", riderForLua(state, target));
            break;
        }
    }
    return giveBack(args, wants);
}

constexpr RiderFunction ORDER_RIDER_FUNCTIONS[] = {
    {"setOrders", nullptr, riderSetOrders},
    {"orders", riderOrders},
    {"clearOrders", nullptr, riderClearOrders},
    {"press", nullptr, riderPress},
    {"setControls", nullptr, riderSetControls},
    {"wants", nullptr, nullptr, riderWants},
};

}  // namespace

std::span<const RiderFunction> orderRiderFunctions() { return ORDER_RIDER_FUNCTIONS; }
std::span<const GameFunction> orderFunctions() { return {}; }
