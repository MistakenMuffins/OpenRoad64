#include "online_ui.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "settings/race_choices.hpp"

namespace {

// Numbers of players and lines are whole ones, which a double has room for.
double number(std::uint32_t value) { return value; }

UiValue playerForScript(const LobbyPlayer& player, const Content& content) {
    UiValue::Fields fields = {{"number", number(player.number)}, {"pc", number(player.pc)},     {"name", player.name},
                              {"bike", player.bike.text()},      {"is_ready", player.is_ready}, {"is_host", player.is_host},
                              {"is_own", player.is_own},         {"is_away", player.is_away},   {"ping", player.ping_ms}};
    if (const BikeKind* const bike = content.bikes.find(player.bike)) {
        fields["bike_key"] = bike->name_key;
    }
    for (int rider = 0; rider < RIDER_CHOICES; rider++) {
        if (figureOf({.bike = player.bike, .rider = rider, .name = {}}, content) == player.figure) {
            fields["rider"] = rider + 1;
        }
    }
    return fields;
}

UiValue lineForScript(const ChatLine& line) {
    return UiValue::Fields{{"number", number(line.number)}, {"player", number(line.player)}, {"name", line.name}, {"text", line.text}};
}

int ownPlayers(const OnlineGame& game) { return static_cast<int>(std::ranges::count(game.lobby().players, true, &LobbyPlayer::is_own)); }

}  // namespace

UiValue::Fields raceFields(const TextId& track, const RaceRules& rules) {
    UiValue::Fields weather;
    for (const auto& [name, part] : WEATHER_PARTS) {
        weather[name] = rules.weather.*part;
    }
    return {{"track", track.text()},
            {"mode", scriptText(rules.mode)},
            {"level", scriptText(rules.level)},
            {"steps_per_second", rules.steps_per_second},
            {"has_n64_jumps", rules.has_n64_jumps},
            {"handling", scriptText(rules.handling)},
            {"computer_riders", rules.computer_riders.count},
            {"computer_skill", static_cast<int>(std::lround(rules.computer_riders.skill * 100))},
            {"computer_aggression", rules.computer_riders.aggression},
            {"vehicles_per_km", rules.vehicles_per_km},
            {"people_per_km", rules.people_per_km},
            {"police_riders", rules.police.most_riders},
            {"police_per_km", rules.police.per_km},
            {"sun_height", rules.sun_height},
            {"day_minutes", rules.day_minutes},
            {"weather_minutes", rules.weather_minutes},
            {"weather", std::move(weather)}};
}

void addLobbyFunctions(UiScripts& scripts, std::function<OnlineGame*()> game) {
    // `otherwise` is what they give without an online game.
    const auto ask = [&scripts, game](const char* name, UiValue otherwise, auto run) {
        scripts.addFunction({"online", name, UiUse::QUESTION, [game, otherwise = std::move(otherwise), run](const UiArgs& args) {
            const OnlineGame* const online = game();
            return online != nullptr ? UiValue(run(*online, args)) : otherwise;
        }});
    };
    const auto command = [&scripts, game](const char* name, auto run) {
        scripts.addFunction({"online", name, UiUse::COMMAND, [game, run](const UiArgs& args) {
            OnlineGame* const online = game();
            if (online == nullptr) {
                args.fail("this only works in an online game");
            }
            return UiValue(run(*online, args));
        }});
    };
    ask("isOnline", false, [](const OnlineGame&, const UiArgs&) { return true; });
    ask("isHost", false, [](const OnlineGame& online, const UiArgs&) { return online.isHost(); });
    ask("isConnected", false, [](const OnlineGame& online, const UiArgs&) { return online.isConnected(); });
    ask("isRaceOn", false, [](const OnlineGame& online, const UiArgs&) { return online.lobby().is_race_on; });
    ask("isPicking", false, [](const OnlineGame& online, const UiArgs&) { return online.lobby().is_picking; });
    ask("status", "", [](const OnlineGame& online, const UiArgs&) { return online.statusText(); });
    // The race that the host has chosen.
    ask("race", UiValue(), [](const OnlineGame& online, const UiArgs&) {
        const World& world = online.client().world();
        return online.isConnected() ? UiValue(raceFields(world.track, world.rules)) : UiValue();
    });
    ask("players", UiValue::List(), [](const OnlineGame& online, const UiArgs&) {
        UiValue::List players;
        for (const LobbyPlayer& player : online.lobby().players) {
            players.push_back(playerForScript(player, online.client().content()));
        }
        return players;
    });
    // All lines that are kept, or only those after the one with that number.
    ask("chat", UiValue::List(), [](const OnlineGame& online, const UiArgs& args) {
        const double after = args.isNil() ? 0 : args.number();
        UiValue::List lines;
        for (const ChatLine& line : online.lobby().chat) {
            if (line.number > after) {
                lines.push_back(lineForScript(line));
            }
        }
        return lines;
    });
    ask("missingMods", UiValue::List(), [](const OnlineGame& online, const UiArgs&) {
        UiValue::List names;
        if (online.client().state() == ClientState::ASKING_FOR_MODS) {
            for (const std::string& mod : online.missingMods()) {
                names.push_back(mod);
            }
        }
        return names;
    });

    ask("missingSize", "", [](const OnlineGame& online, const UiArgs&) { return online.client().state() == ClientState::ASKING_FOR_MODS ? online.missingModsSize() : ""; });
    command("getMods", [](OnlineGame& online, const UiArgs& args) {
        if (online.client().state() != ClientState::ASKING_FOR_MODS) {
            args.fail("no mods are missing");
        }
        online.client().answerMods(true);
        return UiValue();
    });
    // For all players at this PC.
    command("setReady", [](OnlineGame& online, const UiArgs& args) {
        for (int player = 0; player < ownPlayers(online); player++) {
            online.setReady(args.boolean(), player);
        }
        return UiValue();
    });
    // Whether it was sent. The second argument: which of the players at this PC says it.
    command("say", [](OnlineGame& online, const UiArgs& args) {
        const int player = args.isNil(1) ? 1 : args.whole(1, 1, std::max(ownPlayers(online), 1));
        return online.say(args.text(), player - 1);
    });
    command("kick", [](OnlineGame& online, const UiArgs& args) {
        if (!online.isHost()) {
            args.fail("only the host can do this");
        }
        online.kick(static_cast<std::uint32_t>(args.whole(0, 0, std::numeric_limits<int>::max())));
        return UiValue();
    });
}
