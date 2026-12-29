#include "replay_file.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <ranges>
#include <system_error>

#include "debug/log.hpp"
#include "mods/sha256.hpp"
#include "net/link.hpp"
#include "net/messages.hpp"

namespace fs = std::filesystem;

namespace {

constexpr std::string_view MAGIC = "OpenRoad64 replay";
constexpr std::uint32_t FILE_VERSION = 1;  // PROTOCOL_VERSION goes with the parts of the World
constexpr std::size_t INFO_BYTES = 256;    // enough for all that ReplayInfo needs
constexpr std::size_t LONGEST_ID = 2 * MAX_NAME_LENGTH + 1;
constexpr std::uintmax_t LARGEST = 512ull * 1024 * 1024;
constexpr std::size_t HASH_BYTES = std::tuple_size_v<ModHash>;

// --- The beginning, which a list reads alone ---

void writeInfo(ByteWriter& writer, const Replay& replay) {
    writer.writeText(MAGIC);
    writer.writeU32(FILE_VERSION);
    writer.writeU32(PROTOCOL_VERSION);
    writer.writeText(replay.track.text());
    writer.writeU8(static_cast<std::uint8_t>(replay.mode));
    writer.writeVar(static_cast<std::uint32_t>(replay.steps_per_second));
    writer.writeVar(static_cast<std::uint32_t>(replay.steps.size()));
    const auto riders = replay.steps.empty() ? 0 : std::ranges::count_if(replay.steps.front().changes, [](const auto& change) { return change.first.kind == PartKind::RIDER; });
    writer.writeVar(static_cast<std::uint32_t>(riders));
    writer.writeVar(static_cast<std::uint32_t>(replay.crashes.size()));
}

struct Beginning {
    ReplayInfo info;
    int steps_per_second = 0;
    std::uint32_t steps = 0, crashes = 0;
};

std::optional<Beginning> readInfo(ByteReader& reader) {
    Beginning start;
    if (reader.readText(MAGIC.size()) != MAGIC || reader.readU32() != FILE_VERSION || reader.readU32() != PROTOCOL_VERSION) {
        return std::nullopt;
    }
    const std::optional<TextId> track = TextId::parse(reader.readText(LONGEST_ID));
    const std::uint8_t mode = reader.readU8();
    start.steps_per_second = static_cast<int>(reader.readVar());
    start.steps = reader.readVar();
    start.info.riders = static_cast<int>(reader.readVar());
    start.crashes = reader.readVar();
    if (!reader.isOk() || !track || mode >= GAME_MODE_COUNT || start.steps_per_second <= 0 || start.steps == 0) {
        return std::nullopt;
    }
    start.info.is_readable = true;
    start.info.track = *track;
    start.info.mode = static_cast<GameMode>(mode);
    start.info.seconds = static_cast<float>(start.steps) / static_cast<float>(start.steps_per_second);
    start.info.has_crashes = start.crashes > 0;
    return start;
}

void writeRider(ByteWriter& writer, RiderId id) {
    writer.writeVar(id.index);
    writer.writeVar(id.generation);
}

RiderId readRider(ByteReader& reader) {
    RiderId id;
    id.index = static_cast<decltype(id.index)>(reader.readVar());
    id.generation = static_cast<decltype(id.generation)>(reader.readVar());
    return id;
}

fs::path pathOf(const fs::path& folder, const std::string& name) {
    const std::string file = name + REPLAY_ENDING;
    return folder / fs::path(std::u8string(file.begin(), file.end()));
}

// `most`: only so many bytes from its beginning.
std::optional<Bytes> readFile(const fs::path& path, std::uintmax_t most = LARGEST) {
    std::error_code error;
    const std::uintmax_t size = fs::file_size(path, error);
    if (error || size > LARGEST) {
        return std::nullopt;
    }
    Bytes bytes(static_cast<std::size_t>(std::min(size, most)));
    std::ifstream file(path, std::ios::binary);
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return file ? std::optional(std::move(bytes)) : std::nullopt;
}

ModHash hashOf(std::span<const std::uint8_t> bytes) { return sha256({reinterpret_cast<const char*>(bytes.data()), bytes.size()}); }

}  // namespace

// --- All of it. Each part of the World is told as what is different from the last time that it was ---

Bytes packReplay(const Replay& replay) {
    ByteWriter writer;
    writeInfo(writer, replay);
    writer.writeU32(replay.content);
    writer.writeVar(static_cast<std::uint32_t>(replay.mods.size()));
    for (const Mod& mod : replay.mods) {
        if (!mod.is_shared) {  // only which one it was
            writer.writeU32(0);
            writer.writeText(mod.info.id);
            writer.writeBytes(mod.info.hash);
            writeOptions(writer, mod);
            continue;
        }
        const std::string packed = packMod(mod);
        writer.writeU32(static_cast<std::uint32_t>(packed.size()));
        writer.writeBytes({reinterpret_cast<const std::uint8_t*>(packed.data()), packed.size()});
        writeOptions(writer, mod);
    }
    writer.writeVar(static_cast<std::uint32_t>(replay.own_riders.size()));
    for (const RiderId id : replay.own_riders) {
        writeRider(writer, id);
    }
    for (const Crash& crash : replay.crashes) {
        writer.writeVar(crash.step);
        writeRider(writer, crash.rider);
        writer.writeF32(crash.strength);
    }
    WorldParts told;
    std::vector<RiderInput> inputs;
    for (const ReplayStep& step : replay.steps) {
        writer.writeU8(step.is_whole ? 1 : 0);
        writer.writeVar(static_cast<std::uint32_t>(step.changes.size()));
        for (const auto& [key, part] : step.changes) {
            const Bytes change = packChange(told[key], part);
            writePartKey(writer, key);
            writer.writeVar(static_cast<std::uint32_t>(change.size()));
            writer.writeBytes(change);
            told[key] = part;
        }
        writer.writeVar(static_cast<std::uint32_t>(step.inputs.size()));
        inputs.resize(step.inputs.size());
        writeInputChanges(writer, step.inputs, inputs);
        inputs = step.inputs;
    }
    writer.writeBytes(hashOf(writer.bytes()));
    return writer.bytes();
}

std::optional<Replay> unpackReplay(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < HASH_BYTES || !std::ranges::equal(hashOf(bytes.first(bytes.size() - HASH_BYTES)), bytes.last(HASH_BYTES))) {
        return std::nullopt;
    }
    ByteReader reader(bytes.first(bytes.size() - HASH_BYTES));
    const std::optional<Beginning> start = readInfo(reader);
    if (!start) {
        return std::nullopt;
    }
    Replay replay;
    replay.track = start->info.track;
    replay.mode = start->info.mode;
    replay.steps_per_second = start->steps_per_second;
    replay.content = reader.readU32();
    const std::uint32_t mods = reader.readVar();
    for (std::uint32_t i = 0; i < mods && reader.isOk(); i++) {
        const std::uint32_t size = reader.readU32();
        if (size == 0) {
            Mod& mod = replay.mods.emplace_back();
            mod.is_shared = false;
            mod.info.id = reader.readText(LONGEST_ID);
            const std::span<const std::uint8_t> hash = reader.readBytes(mod.info.hash.size());
            std::ranges::copy(hash, mod.info.hash.begin());
            mod.chosen = readOptions(reader);
            continue;
        }
        const std::span<const std::uint8_t> packed = reader.readBytes(size);
        std::optional<Mod> mod = unpackMod({reinterpret_cast<const char*>(packed.data()), packed.size()});
        if (!reader.isOk() || !mod) {
            return std::nullopt;
        }
        mod->chosen = readOptions(reader);
        replay.mods.push_back(std::move(*mod));
    }
    const std::uint32_t riders = reader.readVar();
    for (std::uint32_t i = 0; i < riders && reader.isOk(); i++) {
        replay.own_riders.push_back(readRider(reader));
    }
    for (std::uint32_t i = 0; i < start->crashes && reader.isOk(); i++) {
        Crash crash;
        crash.step = reader.readVar();
        crash.rider = readRider(reader);
        crash.strength = reader.readF32();
        if (crash.step >= start->steps) {
            return std::nullopt;
        }
        replay.crashes.push_back(crash);
    }
    WorldParts told;
    std::vector<RiderInput> inputs;
    for (std::uint32_t i = 0; i < start->steps && reader.isOk(); i++) {
        ReplayStep& step = replay.steps.emplace_back();
        step.is_whole = reader.readU8() != 0;
        const std::uint32_t changes = reader.readVar();
        for (std::uint32_t c = 0; c < changes && reader.isOk(); c++) {
            const std::optional<PartKey> key = readPartKey(reader);
            const std::span<const std::uint8_t> change = reader.readBytes(reader.readVar());
            if (!key || !reader.isOk()) {
                return std::nullopt;
            }
            std::optional<Bytes> part = applyChange(told[*key], change);
            if (!part) {
                return std::nullopt;
            }
            told[*key] = *part;
            step.changes.emplace_back(*key, std::move(*part));
        }
        const std::uint32_t slots = reader.readVar();
        if (slots > MAX_RIDER_SLOT) {
            return std::nullopt;
        }
        inputs.resize(slots);
        if (!readInputChanges(reader, inputs) || inputs.size() != slots) {
            return std::nullopt;
        }
        step.inputs = inputs;
    }
    if (!reader.isFinished() || !replay.steps.front().is_whole) {
        return std::nullopt;
    }
    return replay;
}

// --- The folder ---

std::vector<ReplayInfo> listReplays(const fs::path& folder) {
    std::vector<std::pair<fs::file_time_type, ReplayInfo>> found;
    std::error_code error;
    for (fs::directory_iterator file(folder, error); !error && file != fs::directory_iterator(); file.increment(error)) {
        if (file->path().extension() != REPLAY_ENDING) {
            continue;
        }
        ReplayInfo info;
        if (const std::optional<Bytes> bytes = readFile(file->path(), INFO_BYTES)) {
            ByteReader reader(*bytes);
            if (const std::optional<Beginning> start = readInfo(reader)) {
                info = start->info;
            }
        }
        const std::u8string name = file->path().stem().u8string();
        info.name = std::string(name.begin(), name.end());
        std::error_code no_time;
        found.emplace_back(file->last_write_time(no_time), std::move(info));
    }
    std::ranges::stable_sort(found, std::greater(), &std::pair<fs::file_time_type, ReplayInfo>::first);
    std::vector<ReplayInfo> replays;
    std::ranges::move(std::views::values(found), std::back_inserter(replays));
    return replays;
}

std::optional<std::string> saveReplay(const fs::path& folder, const std::string& name, const Replay& replay) {
    std::error_code error;
    fs::create_directories(folder, error);
    std::string free_name = name;
    for (int number = 2; fs::exists(pathOf(folder, free_name), error); number++) {
        free_name = name + " (" + std::to_string(number) + ")";
    }
    // Under another name first, so that nobody ever reads half a file.
    const fs::path path = pathOf(folder, free_name);
    fs::path unfinished = path;
    unfinished += ".new";
    const Bytes bytes = packReplay(replay);
    std::ofstream file(unfinished, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    file.close();
    if (file) {
        fs::rename(unfinished, path, error);
    }
    if (!file || error) {
        LOG_WARNING("replay", "couldn't save {}", free_name);
        fs::remove(unfinished, error);
        return std::nullopt;
    }
    LOG_INFO("replay", "saved {}: {} steps, {} KB", free_name, replay.steps.size(), bytes.size() / 1024);
    return free_name;
}

std::optional<Replay> loadReplay(const fs::path& folder, const std::string& name) {
    const std::optional<Bytes> bytes = readFile(pathOf(folder, name));
    return bytes ? unpackReplay(*bytes) : std::nullopt;
}

bool removeReplay(const fs::path& folder, const std::string& name) {
    std::error_code error;
    return fs::remove(pathOf(folder, name), error) && !error;
}
