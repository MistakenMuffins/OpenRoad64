// What friends see on Discord of a race that goes on in the race screen.
#pragma once

#include "discord/discord.hpp"
#include "race_driver.hpp"

DiscordActivity raceActivity(RaceDriver& driver, const RaceChoices& choices);
