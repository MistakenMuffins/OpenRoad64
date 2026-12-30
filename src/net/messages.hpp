// What host and clients tell each other inside DATA packets.
#pragma once

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "game/world.hpp"
#include "mods/race_scripts.hpp"
#include "net/bytes.hpp"
#include "net/world_parts.hpp"

constexpr std::uint32_t INPUT_HISTORY = 256;  // steps of input kept on each side: at least 4 seconds

// A client rides at most this far ahead of the last step that it has heard of from the host: more is only guesswork, so
// then its picture waits. The host keeps no input for later than that. As it has done that last step already, no honest
// client's input is too early for it.
constexpr double LONGEST_AHEAD_SECONDS = 1.5;
// In slow motion a step takes long, but the news of one can still get lost.
constexpr std::uint32_t FEWEST_STEPS_AHEAD = 4;
inline std::uint32_t mostStepsAhead(double step_seconds) { return std::max(static_cast<std::uint32_t>(LONGEST_AHEAD_SECONDS / step_seconds), FEWEST_STEPS_AHEAD); }

// No limits of the game's design. They stop one bad packet from filling the memory.
constexpr std::size_t MAX_PLAYERS_PER_CLIENT = 16;  // on one connection
constexpr std::uint32_t MAX_SENT_MODS = 1024;
constexpr std::size_t MAX_SHOWN_MOD_NAME = 64;  // bytes; what is longer gets cut
constexpr std::size_t MAX_LISTED_PLAYERS = 10000;

// Steps are the host's, which count on through all races. "Player" is a number that the host gave to somebody for as long
// as he stays: Rider::player.
enum class HostMessage : std::uint8_t {
    WELCOME,    // rejoin key u64, one player u32 for each at that PC, number of mods var, whether it sends those that are missing u8
    MOD_ENTRY,  // ID, name, version u32, size u32, hash, number of options var, then for each of those that change the race: ID, value as text
    MOD_DATA,   // mod var, the next piece of it
    PLAYERS,    // whether they pick their bikes now u8, then everybody who is there. For each PC: PcFlags u8, ping in ms var, number of players u8, then for each of those
                // player u32, is ready u8, wish
    PINGS,      // for each PC: its first player u32, ping in ms var
    CHAT,       // a line: number u32, player u32, name, text
    WHOLE,      // forget the World; here is all of it, as it was after step u32: number of parts var, then the input that each
                // slot had in that step (see writeInputChanges). The parts follow as CHANGES of nothing
    CHANGES,    // parts of the World (see world_parts.hpp) that changed before step u32. For each: how many bytes follow var, then
                // PartKind u8, slot var or name, change
};
enum class ClientMessage : std::uint8_t {
    MOD_REQUEST,  // mod var
    ENTER,        // has every mod: checksum of the content u32, then the wishes
    WISHES,       // other ones, for the next race
    ASK_WHOLE,    // something went wrong here: send a WHOLE
    READY,        // for the next race: which of the players at that PC u8, yes or no u8
    SAY,          // a line for the chat: which of the players at that PC u8, text
};
enum PcFlags : std::uint8_t { PC_IS_HOST = 1, PC_IS_AWAY = 2 };

// What a player wants to ride.
struct RiderWish {
    std::string name;
    TextId bike = {};  // the race's first bike, if it has no such one
    RiderFigure figure = {};
    Weapon weapon = Weapon::NONE;  // to begin with; NONE: what the level and the mode give everybody
    bool operator==(const RiderWish&) const = default;
};

using MakeScripts = std::function<std::unique_ptr<RaceScripts>()>;

ByteWriter beginMessage(HostMessage kind);
ByteWriter beginMessage(ClientMessage kind);

// Whatever isn't a letter in proper UTF-8 is taken out, also letters that nobody sees or that turn the others round, and
// spaces at both ends. What is too long is cut between two letters. For every text from another PC and every name from a
// script, before it is shown, logged or sent on.
std::string cleanText(std::string_view text, std::size_t most_bytes);
std::string cleanName(std::string_view name);  // never empty

void writeWishes(ByteWriter& writer, std::span<const RiderWish> wishes);
// Always as many as `count`. The caller checks the reader.
std::vector<RiderWish> readWishes(ByteReader& reader, std::size_t count);

// The mod's options that change the race, as they are set.
void writeOptions(ByteWriter& writer, const Mod& mod);
std::map<std::string, std::string> readOptions(ByteReader& reader);

void writePartKey(ByteWriter& writer, const PartKey& key);
std::optional<PartKey> readPartKey(ByteReader& reader);

// --- From a client, in every step: what its players do ---

struct InputPacket {
    std::uint32_t newest_step = 0;
    std::uint32_t confirmed = 0;  // the last step that it has heard of from the host, with all those before
    // steps[i] belongs to newest_step - i; each has one input for every player at that PC.
    std::vector<std::vector<RiderInput>> steps;
};

ByteWriter writeInputPacket(const InputPacket& packet);
// Whatever comes in is a possible input. Behind the inputs come the mods' buttons, only if one of them is held in any step.
std::optional<InputPacket> readInputPacket(ByteReader& reader, std::size_t players);

// --- From the host, in every step: what everybody did. That is all that a client needs to do the step itself ---

struct StepNews {
    std::uint32_t changes = 0;               // how many CHANGEs come before this step
    std::optional<std::uint32_t> checksum;   // of the World before it, now and then
    std::vector<RiderInput> inputs;          // by slot, all of them. Those of the computer's riders aren't sent
};

// What of `news` differs from the inputs of the step before.
Bytes packStep(const StepNews& news, std::span<const RiderInput> inputs_before);
std::optional<StepNews> readStep(const Bytes& packed, std::span<const RiderInput> inputs_before);

void writeInputChanges(ByteWriter& writer, std::span<const RiderInput> inputs, std::span<const RiderInput> inputs_before);
// Changes `inputs`. False if it makes no sense.
bool readInputChanges(ByteReader& reader, std::vector<RiderInput>& inputs);

struct StepsStart {
    std::uint32_t newest_step = 0;   // that the host has done
    std::uint32_t newest_input = 0;  // that it had from this client by then
    float input_lead = 0;            // how many steps before it was needed that one came; below 0: too late
};

// A packed step, or a piece of a very long one. A packet holds several, the newest and some that may have got lost.
struct StepPiece {
    std::uint32_t step = 0;
    std::uint32_t piece = 0;
    std::uint32_t pieces = 1;
    std::span<const std::uint8_t> bytes;
};
constexpr std::size_t STEP_PIECE_BYTES = 1000;
constexpr std::uint32_t MAX_STEP_PIECES = 1000;

void writeStepsStart(ByteWriter& writer, const StepsStart& start);
StepsStart readStepsStart(ByteReader& reader);
void writeStepPiece(ByteWriter& writer, const StepPiece& piece);
StepPiece readStepPiece(ByteReader& reader);
