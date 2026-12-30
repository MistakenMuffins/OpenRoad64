// What friends see on Discord while somebody plays: "Bayside", "3 laps, place 2 of 11", and for how long. Discord calls it rich
// presence.
//
//     startDiscord(DISCORD_APP_ID);
//     if (isDiscordDue(settings.discord_presence)) {      // every picture
//         showOnDiscord({track, mode});
//     }
//     stopDiscord();
//
// All of it goes to the Discord program on this PC, on a thread of its own, so the game never waits for it. If Discord isn't
// there it is looked for again now and then. Use these functions on the main thread only.
#pragma once

#include <string>

// Our application at discord.com/developers. Its name there is the game's name on Discord, and its icon the picture. The number
// is no secret. Without one there is nothing to show, and the switch in the settings can't be used.
constexpr const char* DISCORD_APP_ID = "1587753246250762314";
constexpr bool HAS_DISCORD_APP = DISCORD_APP_ID[0] != '\0';

// Never put in here what others shouldn't know, such as addresses.
struct DiscordActivity {
    std::string what;  // the time that Discord shows begins anew with each other one
    std::string more;  // below it; may be empty
    bool operator==(const DiscordActivity&) const = default;
};

// Does nothing without an app. `pipe_name` is another one only in the test: Discord's has a number from 0 to 9 behind it.
void startDiscord(const std::string& app_id, const std::string& pipe_name = "discord-ipc-");
void stopDiscord();  // and nothing is shown any more

// Whether it is time to say what goes on, which is once a second. `is_on`: the player's switch. Off takes away what is shown.
bool isDiscordDue(bool is_on);
// Does nothing while the switch was off the last time.
void showOnDiscord(const DiscordActivity& activity);
