#include "net/messages.hpp"

#include <algorithm>
#include <cmath>

#include "net/link.hpp"

namespace {

constexpr float PLACE_UNITS = 256;  // per metre
constexpr float SPEED_UNITS = 128;  // per metre a second
constexpr std::uint8_t ATTACK_BIT = 0x80;  // beside the RideButtons

std::int32_t toUnits(float value, float units, float most) {
    return static_cast<std::int32_t>(std::lround(std::clamp(value * units, -most, most)));
}

void writeSpeed(ByteWriter& writer, float speed) {
    writer.writeU16(static_cast<std::uint16_t>(toUnits(speed, SPEED_UNITS, INT16_MAX)));
}
float readSpeed(ByteReader& reader) {
    return static_cast<float>(static_cast<std::int16_t>(reader.readU16())) / SPEED_UNITS;
}

// How many bytes the letter at the front takes in proper UTF-8; 0 if it isn't one, or is a control
// character.
std::size_t letterLength(std::string_view text) {
    const auto at = [&](std::size_t i) { return i < text.size() ? static_cast<std::uint8_t>(text[i]) : 0; };
    const std::uint32_t first = at(0);
    if (first < 0x80) {
        return first >= 0x20 && first != 0x7F ? 1 : 0;
    }
    const std::size_t length = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : first >= 0xC2 ? 2 : 0;
    if (length == 0) {
        return 0;
    }
    std::uint32_t letter = first & (0x7Fu >> length);
    for (std::size_t i = 1; i < length; i++) {
        if ((at(i) & 0xC0) != 0x80) {
            return 0;
        }
        letter = letter << 6 | (at(i) & 0x3F);
    }
    constexpr std::uint32_t SMALLEST[] = {0, 0, 0xA0, 0x800, 0x10000};  // 0x80 to 0x9F control screens
    const bool is_half = letter >= 0xD800 && letter <= 0xDFFF;
    return letter >= SMALLEST[length] && letter <= 0x10FFFF && !is_half ? length : 0;
}

}  // namespace

ByteWriter beginMessage(HostMessage kind) {
    ByteWriter message;
    message.writeU8(static_cast<std::uint8_t>(kind));
    return message;
}

ByteWriter beginMessage(ClientMessage kind) {
    ByteWriter message;
    message.writeU8(static_cast<std::uint8_t>(kind));
    return message;
}

void writeRiderId(ByteWriter& writer, RiderId id) {
    writer.writeVar(id.index);
    writer.writeVar(id.generation);
}

RiderId readRiderId(ByteReader& reader) {
    const std::uint32_t index = reader.readVar();
    const std::uint32_t generation = reader.readVar();
    return {index, generation};
}

std::string cleanName(std::string_view name) {
    std::string clean;
    while (!name.empty()) {
        const std::size_t length = letterLength(name);
        if (clean.size() + length > MAX_RIDER_NAME) {
            break;
        }
        clean += name.substr(0, length);
        name.remove_prefix(std::max<std::size_t>(length, 1));
    }
    return clean.empty() ? "?" : clean;
}

void writeInput(ByteWriter& writer, const SeenInput& seen) {
    const RiderInput& input = seen.input;
    writer.writeU8(static_cast<std::uint8_t>(input.steer));
    writer.writeU8(static_cast<std::uint8_t>(input.pitch));
    writer.writeU8(static_cast<std::uint8_t>(input.drive));
    writer.writeU8(input.throttle);
    writer.writeU8(input.buttons.bits() | (input.attack ? ATTACK_BIT : 0));
    if (input.attack) {
        writer.writeU16(static_cast<std::uint16_t>(seen.looked_back * VIEW_UNITS));
        writeRiderId(writer, input.target);
    }
}

SeenInput readInput(ByteReader& reader) {
    SeenInput seen;
    RiderInput& input = seen.input;
    input.steer = static_cast<std::int8_t>(reader.readU8());
    input.pitch = static_cast<std::int8_t>(reader.readU8());
    input.drive = static_cast<std::int8_t>(reader.readU8());
    input.throttle = reader.readU8();
    const std::uint8_t bits = reader.readU8();
    input.buttons = RideButtons::fromBits(bits);
    input.attack = (bits & ATTACK_BIT) != 0;
    if (input.attack) {
        seen.looked_back = std::min(static_cast<float>(reader.readU16()) / VIEW_UNITS, static_cast<float>(MAX_REWIND));
        input.target = readRiderId(reader);
    }
    return seen;
}

ByteWriter writeInputs(std::uint32_t newest_step, std::span<const std::vector<SeenInput>* const> steps) {
    constexpr std::size_t ROOM = MAX_PACKET - 40;  // after the packet's own start
    ByteWriter all;
    std::uint8_t count = 0;
    for (const std::vector<SeenInput>* step : steps) {
        ByteWriter inputs;
        for (const SeenInput& seen : *step) {
            writeInput(inputs, seen);
        }
        if (all.size() + inputs.size() > ROOM) {
            break;
        }
        all.writeBytes(inputs.bytes());
        count++;
    }
    ByteWriter body;
    body.writeU8(static_cast<std::uint8_t>(BodyKind::INPUT));
    body.writeU32(newest_step);
    body.writeU8(count);
    body.writeU8(static_cast<std::uint8_t>(steps.empty() ? 0 : steps[0]->size()));
    body.writeBytes(all.bytes());
    return body;
}

void writeSnapshotStart(ByteWriter& writer, const SnapshotStart& start) {
    writer.writeU32(start.step);
    writer.writeVar(start.race);
    writer.writeU8(start.part);
    writer.writeU8(start.parts);
    writer.writeU32(start.newest_input);
    writer.writeU16(static_cast<std::uint16_t>(start.input_lead));
    writer.writeU8(static_cast<std::uint8_t>(start.own.size()));
    for (const auto& [motion, place] : start.own) {
        writer.writeF32(motion.position.x);
        writer.writeF32(motion.position.y);
        writer.writeF32(motion.position.z);
        writer.writeF32(motion.speed);
        writer.writeF32(motion.side_speed);
        writer.writeU8(motion.attack_wait);
        writer.writeU8(motion.stun);
        writer.writeVar(place);
    }
}

bool readSnapshotStart(ByteReader& reader, SnapshotStart& start) {
    start.step = reader.readU32();
    start.race = reader.readVar();
    start.part = reader.readU8();
    start.parts = reader.readU8();
    start.newest_input = reader.readU32();
    start.input_lead = static_cast<std::int16_t>(reader.readU16());
    const std::size_t count = reader.readU8();
    if (!reader.isOk() || count > MAX_LOCAL_PLAYERS) {
        return false;
    }
    start.own.resize(count);
    for (auto& [motion, place] : start.own) {
        motion.position.x = reader.readF32();
        motion.position.y = reader.readF32();
        motion.position.z = reader.readF32();
        motion.speed = reader.readF32();
        motion.side_speed = reader.readF32();
        motion.attack_wait = reader.readU8();
        motion.stun = reader.readU8();
        place = reader.readVar();
    }
    return reader.isOk() && start.part < start.parts;
}

void writeSnapshotRider(ByteWriter& writer, const SnapshotRider& rider) {
    constexpr float MOST = 2.0e9f;
    writeRiderId(writer, rider.id);
    writer.writeSignedVar(toUnits(rider.motion.position.x, PLACE_UNITS, MOST));
    writer.writeSignedVar(toUnits(rider.motion.position.y, PLACE_UNITS, MOST));
    writer.writeSignedVar(toUnits(rider.motion.position.z, PLACE_UNITS, MOST));
    writeSpeed(writer, rider.motion.speed);
    writeSpeed(writer, rider.motion.side_speed);
    writer.writeU8(rider.motion.attack_wait);
    writer.writeU8(rider.motion.stun);
    writer.writeVar(rider.place);
}

bool readSnapshotRider(ByteReader& reader, SnapshotRider& rider) {
    rider.id = readRiderId(reader);
    rider.motion.position.x = static_cast<float>(reader.readSignedVar()) / PLACE_UNITS;
    rider.motion.position.y = static_cast<float>(reader.readSignedVar()) / PLACE_UNITS;
    rider.motion.position.z = static_cast<float>(reader.readSignedVar()) / PLACE_UNITS;
    rider.motion.speed = readSpeed(reader);
    rider.motion.side_speed = readSpeed(reader);
    rider.motion.attack_wait = reader.readU8();
    rider.motion.stun = reader.readU8();
    rider.place = reader.readVar();
    return reader.isOk();
}

bool isSameMotion(const RiderMotion& a, const RiderMotion& b) {
    return a.position.x == b.position.x && a.position.y == b.position.y && a.position.z == b.position.z &&
           a.speed == b.speed && a.side_speed == b.side_speed && a.attack_wait == b.attack_wait && a.stun == b.stun;
}

bool isFiniteMotion(const RiderMotion& motion) {
    return std::isfinite(motion.position.x) && std::isfinite(motion.position.y) && std::isfinite(motion.position.z) &&
           std::isfinite(motion.speed) && std::isfinite(motion.side_speed);
}

RiderMotion blendMotion(const RiderMotion& first, const RiderMotion& second, float part) {
    RiderMotion motion = second;
    motion.position.x = std::lerp(first.position.x, second.position.x, part);
    motion.position.y = std::lerp(first.position.y, second.position.y, part);
    motion.position.z = std::lerp(first.position.z, second.position.z, part);
    motion.speed = std::lerp(first.speed, second.speed, part);
    motion.side_speed = std::lerp(first.side_speed, second.side_speed, part);
    return motion;
}
