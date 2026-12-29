#include "mods/lua_play.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>

#include "assets/asset_names.hpp"
#include "assets/heard_names.hpp"
#include "game/core/angles.hpp"
#include "game/cues.hpp"
#include "game/riders/orders.hpp"
#include "mods/lua_args.hpp"
#include "mods/lua_things.hpp"

namespace {

constexpr std::int64_t STEPS_PER_CUE = 1000;  // it takes memory outside of Lua too
constexpr float FARTHEST = 1e6f;              // metres

// ui.lua has its own, at any time but while it loads. `now` gets the step for the race's.
Cues& cuesToChange(ScriptState& state, const CallName& call, std::uint32_t& now) {
    if (state.is_ui) {
        if (state.moment == Moment::LOADING) {
            fail("{} doesn't work while the mod loads: do it in an event, a menu or a piece of the HUD", call.text());
        }
        return state.own_cues;
    }
    World& world = raceToChange(state, call);
    now = world.step;
    return world.cues;
}

bool isKind(const TextId& id, std::string_view kind) { return std::string_view(id.text()).substr(id.mod().size() + 1).starts_with(kind); }

TextId readWhat(const ScriptState& state, const Args& args, const char* kind) {
    TextId id = toId(args.call(), "an ID", args[0]);
    const bool is_group = std::string_view(kind) == "sound_" && (numberIn(SOUND_GROUPS, id) >= 0 || (state.playable.contains(id) && !isKind(id, "song_") && !isKind(id, "effect_")));
    const bool is_known = state.playable.contains(id) || isGameAsset(id) || numberIn(GAME_EFFECTS, id) >= 0;
    if (!is_group && (!isKind(id, kind) || !is_known)) {
        fail("{}: there is no {}, in mods/{}/{}s/ or in the game, for '{}'", args.call().text(), std::string_view(kind).substr(0, std::string_view(kind).size() - 1), std::string(id.mod()),
             std::string_view(kind).substr(0, std::string_view(kind).size() - 1), id.text());
    }
    return id;
}

Vec3f readPlace(const Options& options, const char* name) {
    const CallName place = options.placeOf(name);
    const Options numbers(place, options.get(name), {"x", "y", "z"});
    return {numbers.number("x", -FARTHEST, FARTHEST, 0), numbers.number("y", -FARTHEST, FARTHEST, 0), numbers.number("z", -FARTHEST, FARTHEST, 0)};
}

// `at`, `rider`, `vehicle`, `object` and `loop`, which sounds and effects have alike.
void readCommon(const ScriptState& state, const Args& args, const Options& options, Cue& cue) {
    if (options.has("at") + options.has("rider") + options.has("vehicle") + options.has("object") > 1) {
        fail("{}: only one of `at`, `rider`, `vehicle` and `object`", args.call().text());
    }
    if (options.has("at")) {
        cue.has_place = true;
        // A rider, a person, a vehicle or an object is a place too. Only those have a metatable.
        const sol::object at = options.get("at");
        const bool is_thing = at.get_type() == sol::type::table && at.as<sol::table>()[sol::metatable_key].valid();
        cue.place = is_thing ? placeOf(*state.world, aimFromLua(state, options.placeOf("at"), at)) : readPlace(options, "at");
    }
    if (options.has("rider")) {
        cue.rider = riderFromLua(state, options.get("rider"));
        if (!cue.rider) {
            fail("{} needs a rider, got {}", options.placeOf("rider").text(), describe(options.get("rider")));
        }
        if (state.world == nullptr || state.world->riders.find(cue.rider) == nullptr) {
            fail("{}: this rider is no longer in the race", options.placeOf("rider").text());
        }
    }
    if (options.has("vehicle")) {
        cue.vehicle = idOf<Vehicle>(thingFromLua(state.vehicles, options.get("vehicle")));
        if (!cue.vehicle) {
            fail("{} needs a vehicle, got {}", options.placeOf("vehicle").text(), describe(options.get("vehicle")));
        }
        if (state.world == nullptr || state.world->vehicles.find(cue.vehicle) == nullptr) {
            fail("{}: this vehicle is no longer in the race", options.placeOf("vehicle").text());
        }
    }
    if (options.has("object")) {
        cue.object = idOf<MovingObject>(thingFromLua(state.objects, options.get("object")));
        if (!cue.object) {
            fail("{} needs an object, got {}", options.placeOf("object").text(), describe(options.get("object")));
        }
        if (state.world == nullptr || state.world->objects.find(cue.object) == nullptr) {
            fail("{}: this object is no longer in the race", options.placeOf("object").text());
        }
    }
    cue.lasts = options.isOn("loop");
}

int add(ScriptState& state, const Args& args, const Cue& cue) {
    std::uint32_t now = 0;
    Cues& cues = cuesToChange(state, args.call(), now);
    state.sandbox.useSteps(STEPS_PER_CUE);
    const std::uint32_t number = addCue(cues, cue, now);
    if (number == 0) {
        fail("{}: {} sounds, effects and tire marks at the same time are too many. What has `loop = true` goes on until it is stopped", args.call().text(), MOST_CUES);
    }
    return giveBack(args, static_cast<lua_Integer>(number));
}

// The number that play() gave.
std::uint32_t toNumber(const Args& args, int which) {
    const float number = toFloat(args.call(), "the number that play() gave", args[which]);
    return number >= 1 && number < 16777216.0f ? static_cast<std::uint32_t>(number) : 0;
}

int stop(ScriptState& state, const Args& args) {
    args.expectCount(1);
    std::uint32_t now = 0;
    stopCue(cuesToChange(state, args.call(), now), toNumber(args, 0), now);
    return 0;
}

int soundPlay(ScriptState& state, const Args& args) {
    if (args.count() != 2) {
        args.expectCount(1);
    }
    std::uint32_t now = 0;
    cuesToChange(state, args.call(), now);  // an error at the wrong time comes first
    if (const sol::object name = args[0]; state.is_ui && args.count() == 1 && name.get_type() == sol::type::string && name.as<std::string>().find(':') == std::string::npos) {
        const std::string page_sound = name.as<std::string>();
        if (state.program_sound.play_page && !state.program_sound.play_page(page_sound)) {
            fail("{}: there is no sound '{}'", args.call().text(), page_sound.substr(0, 100));
        }
        return 0;
    }
    Cue cue;
    cue.kind = CueKind::SOUND;
    cue.what = readWhat(state, args, "sound_");
    if (args.count() == 2) {
        const Options options(args, 1, {"at", "rider", "vehicle", "object", "loop", "volume", "pitch", "range"});
        readCommon(state, args, options, cue);
        cue.volume = options.number("volume", 0, 1, 1);
        cue.pitch = options.number("pitch", -48, 48, 0);
        cue.range = options.number("range", 1, 10000, 0);
    }
    return add(state, args, cue);
}

template <float Cue::*MEMBER>
int change(ScriptState& state, const Args& args, float least, float most) {
    args.expectCount(2);
    std::uint32_t now = 0;
    Cue* const cue = findCue(cuesToChange(state, args.call(), now), toNumber(args, 0));
    const float value = toFloat(args.call(), "a number", args[1]);
    if (!(value >= least && value <= most)) {
        fail("{} needs a number from {} to {}, got {}", args.call().text(), least, most, value);
    }
    if (cue != nullptr) {
        cue->*MEMBER = value;
    }
    return 0;
}
int soundSetVolume(ScriptState& state, const Args& args) { return change<&Cue::volume>(state, args, 0, 1); }
int soundSetPitch(ScriptState& state, const Args& args) { return change<&Cue::pitch>(state, args, -48, 48); }

int musicPlay(ScriptState& state, const Args& args) {
    args.expectCount(1);
    std::uint32_t now = 0;
    Cues& cues = cuesToChange(state, args.call(), now);
    cues.song = readWhat(state, args, "song_");
    return 0;
}
int musicPlayUsual(ScriptState& state, const Args& args) {
    args.expectCount(0);
    std::uint32_t now = 0;
    cuesToChange(state, args.call(), now).song = {};
    return 0;
}

void expectUi(const ScriptState& state, const Args& args) {
    args.expectCount(0);
    if (!state.is_ui) {
        fail("{} only works in ui.lua: every player hears another song", args.call().text());
    }
}
int musicSong(ScriptState& state, const Args& args) {
    expectUi(state, args);
    const std::string song = state.program_sound.song ? state.program_sound.song() : "";
    return song.empty() ? giveBack(args, sol::lua_nil) : giveBack(args, song);
}
int musicNext(ScriptState& state, const Args& args) {
    expectUi(state, args);
    if (state.program_sound.next_song) {
        state.program_sound.next_song();
    }
    return 0;
}

int effectsPlay(ScriptState& state, const Args& args) {
    args.expectCount(2);
    Cue cue;
    cue.kind = CueKind::EFFECT;
    std::uint32_t now = 0;
    cuesToChange(state, args.call(), now);
    cue.what = readWhat(state, args, "effect_");
    const Options options(args, 1, {"at", "rider", "vehicle", "object", "loop", "position", "size"});
    readCommon(state, args, options, cue);
    const bool goes_with_one = cue.rider || cue.vehicle || cue.object;
    if (!goes_with_one && !cue.has_place) {
        fail("{} needs a place: at = {{ x = ..., y = ..., z = ... }}, rider = rider, vehicle = vehicle or object = object", args.call().text());
    }
    if (options.has("position")) {
        if (!goes_with_one) {
            fail("{} goes with `rider`, `vehicle` or `object`: metres ahead of, to the left of and above the bike's middle, the vehicle's on the ground or the object's foot", options.placeOf("position").text());
        }
        cue.place = readPlace(options, "position");
    }
    cue.size = options.number("size", 0.01f, 100, 1);
    return add(state, args, cue);
}

// One mark that lies on the ground.
int marksAdd(ScriptState& state, const Args& args) {
    raceToChange(state, args.call());
    args.expectCount(1);
    const Options options(args, 0, {"x", "y", "z", "heading", "size", "front"});
    Cue cue;
    cue.kind = CueKind::TIRE_MARK;
    cue.has_place = true;
    cue.place = {options.number("x", -FARTHEST, FARTHEST), options.number("y", -FARTHEST, FARTHEST), options.number("z", -FARTHEST, FARTHEST, 0)};
    cue.heading = options.number("heading", -36000, 36000, 0) * PI / 180;
    cue.size = options.number("size", 0.01f, 100, 1);
    cue.on_front = options.isOn("front");
    cue.on_rear = !cue.on_front;
    add(state, args, cue);
    return 0;
}

// From now on wheels leave marks wherever they touch the ground, also without sliding.
int marksStart(ScriptState& state, const Args& args) {
    raceToChange(state, args.call());
    args.expectCount(1);
    const Options options(args, 0, {"rider", "vehicle", "rear", "front"});
    Cue cue;
    cue.kind = CueKind::TIRE_MARK;
    readCommon(state, args, options, cue);
    if (!cue.rider && !cue.vehicle) {
        fail("{} needs rider = rider or vehicle = vehicle", args.call().text());
    }
    cue.on_rear = !options.has("rear") || options.isOn("rear");
    cue.on_front = !options.has("front") || options.isOn("front");
    cue.lasts = true;
    return add(state, args, cue);
}

constexpr GameFunction PLAY_FUNCTIONS[] = {
    {"sound", "play", soundPlay},
    {"sound", "stop", stop},
    {"sound", "setVolume", soundSetVolume},
    {"sound", "setPitch", soundSetPitch},
    {"music", "play", musicPlay},
    {"music", "playUsual", musicPlayUsual},
    {"music", "song", musicSong},
    {"music", "next", musicNext},
    {"effects", "play", effectsPlay},
    {"effects", "stop", stop},
    {"marks", "add", marksAdd},
    {"marks", "start", marksStart},
    {"marks", "stop", stop},
};

}  // namespace

std::span<const GameFunction> playFunctions() { return PLAY_FUNCTIONS; }

void takePlayable(ScriptState& state, const Mod& mod) {
    for (const std::string_view folder : {"sounds/", "songs/", "effects/"}) {
        for (auto file = mod.files.lower_bound(std::string(folder)); file != mod.files.end() && file->first.starts_with(folder); ++file) {
            const std::string name = file->first.substr(folder.size(), file->first.find('.') - folder.size());
            if (const std::optional<TextId> id = TextId::parse(mod.info.id + ":" + name)) {
                state.playable.insert(*id);
            }
        }
    }
    for (const auto& [group, members] : mod.sound_groups) {
        if (const std::optional<TextId> id = TextId::parse(group)) {
            state.playable.insert(*id);
        }
    }
}
