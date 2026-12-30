#include "net/messages.hpp"

#include <algorithm>
#include <cmath>

#include "net/link.hpp"

namespace {

constexpr float LEAD_UNITS = 256;  // per step
constexpr std::size_t INPUT_BYTES = 5;  // writeInputChanges has one bit for each, and one for the mods' buttons
constexpr std::uint8_t MOD_BUTTONS_BIT = 1 << INPUT_BYTES;

std::array<std::uint8_t, INPUT_BYTES> toBytes(const RiderInput& input) {
    return {static_cast<std::uint8_t>(input.steer), static_cast<std::uint8_t>(input.pitch), input.throttle,
            static_cast<std::uint8_t>(input.buttons.bits()), static_cast<std::uint8_t>(input.buttons.bits() >> 8)};
}
RiderInput fromBytes(const std::array<std::uint8_t, INPUT_BYTES>& bytes) {
    return {static_cast<std::int8_t>(bytes[0]), static_cast<std::int8_t>(bytes[1]), bytes[2],
            RideButtons::fromBits(static_cast<RideButtons::Bits>(bytes[3] | bytes[4] << 8))};
}

void writeModButtons(ByteWriter& writer, const ModButtons& buttons) {
    writer.writeVar(static_cast<std::uint32_t>(buttons.bytes().size()));
    writer.writeBytes(buttons.bytes());
}
ModButtons readModButtons(ByteReader& reader) { return ModButtons::fromBytes(reader.readBytes(reader.readVar())); }

// With these two names could look the same, or a line like somebody else's.
bool isInvisible(std::uint32_t letter) {
    constexpr std::uint32_t RANGES[][2] = {{0xAD, 0xAD}, {0x61C, 0x61C}, {0x200B, 0x200F}, {0x2028, 0x202E}, {0x2060, 0x206F}, {0xFEFF, 0xFEFF}, {0xE0000, 0xE0FFF}};
    return std::ranges::any_of(RANGES, [&](const auto& range) { return letter >= range[0] && letter <= range[1]; });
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
    return letter >= SMALLEST[length] && letter <= 0x10FFFF && !is_half && !isInvisible(letter) ? length : 0;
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

std::string cleanName(std::string_view name) {
    const std::string clean = cleanText(name, MAX_RIDER_NAME);
    return clean.empty() ? "?" : clean;
}

std::string cleanText(std::string_view text, std::size_t most_bytes) {
    std::string clean;
    while (!text.empty()) {
        const std::size_t length = letterLength(text);
        const bool is_space_in_front = clean.empty() && text.front() == ' ';
        if (clean.size() + length > most_bytes) {
            break;
        }
        clean += text.substr(0, is_space_in_front ? 0 : length);
        text.remove_prefix(std::max<std::size_t>(length, 1));
    }
    clean.resize(clean.find_last_not_of(' ') + 1);  // to nothing if there is no other letter
    return clean;
}

void writeWishes(ByteWriter& writer, std::span<const RiderWish> wishes) {
    for (const RiderWish& wish : wishes) {
        writer.writeText(cleanName(wish.name));
        writer.writeText(wish.bike.text());
        writer.writeU8(wish.figure.is_woman);
        writer.writeU8(static_cast<std::uint8_t>(wish.figure.skin));
        writer.writeU8(static_cast<std::uint8_t>(wish.weapon));
    }
}

std::vector<RiderWish> readWishes(ByteReader& reader, std::size_t count) {
    constexpr int SKINS = 68;
    std::vector<RiderWish> wishes(count);
    for (RiderWish& wish : wishes) {
        wish.name = cleanName(reader.readText(MAX_RIDER_NAME));
        wish.bike = TextId::parse(reader.readText(2 * MAX_NAME_LENGTH + 1)).value_or(TextId());
        wish.figure.is_woman = reader.readU8() != 0;
        wish.figure.skin = reader.readU8() % SKINS;
        wish.weapon = static_cast<Weapon>(reader.readU8() % WEAPON_COUNT);
    }
    return wishes;
}

void writeOptions(ByteWriter& writer, const Mod& mod) {
    ByteWriter options;
    std::uint32_t count = 0;
    for (const ModOption& option : mod.options) {
        if (!isPersonal(mod, option)) {
            options.writeText(option.id);
            options.writeText(optionToText(valueOf(mod, option)));
            count++;
        }
    }
    writer.writeVar(count);
    writer.writeBytes(options.bytes());
}

std::map<std::string, std::string> readOptions(ByteReader& reader) {
    std::map<std::string, std::string> options;
    for (std::uint32_t left = reader.readVar(); left > 0 && reader.isOk(); left--) {
        std::string id = reader.readText(MAX_NAME_LENGTH);
        options[std::move(id)] = reader.readText(MAX_OPTION_TEXT);
    }
    return options;
}

bool hasSlot(PartKind kind) { return kind == PartKind::RIDER || kind == PartKind::VEHICLE || kind == PartKind::PERSON || kind == PartKind::OBJECT; }

void writePartKey(ByteWriter& writer, const PartKey& key) {
    writer.writeU8(static_cast<std::uint8_t>(key.kind));
    if (hasSlot(key.kind)) {
        writer.writeVar(key.slot);
    } else if (key.kind == PartKind::VALUE) {
        writer.writeText(key.name.text());
    }
}

std::optional<PartKey> readPartKey(ByteReader& reader) {
    PartKey key;
    const std::uint8_t kind = reader.readU8();
    key.kind = static_cast<PartKind>(kind);
    if (hasSlot(key.kind)) {
        key.slot = reader.readVar();
    } else if (key.kind == PartKind::VALUE) {
        const std::optional<TextId> name = TextId::parse(reader.readText(2 * MAX_NAME_LENGTH + 1));
        if (!name) {
            return std::nullopt;
        }
        key.name = *name;
    }
    const bool is_right = reader.isOk() && kind <= static_cast<std::uint8_t>(PartKind::TAKEN_THINGS) && key.slot < MAX_RIDER_SLOT;
    return is_right ? std::optional(key) : std::nullopt;
}

// --- Input ---

// For each player, from the newest step back: 0 if they are the same as in the step after it, else how many bytes there are plus
// one, and those. Mostly nobody presses one, and then there is nothing at all.
void writeModButtonsOf(ByteWriter& body, const InputPacket& packet) {
    const auto isHeld = [](const RiderInput& input) { return !input.mod_buttons.isEmpty(); };
    if (std::ranges::none_of(packet.steps, [&](const std::vector<RiderInput>& step) { return std::ranges::any_of(step, isHeld); })) {
        return;
    }
    for (std::size_t i = 0; i < packet.steps.size(); i++) {
        for (std::size_t player = 0; player < packet.steps[i].size(); player++) {
            const ModButtons& now = packet.steps[i][player].mod_buttons;
            if (now == (i > 0 ? packet.steps[i - 1][player].mod_buttons : ModButtons())) {
                body.writeVar(0);
            } else {
                body.writeVar(static_cast<std::uint32_t>(now.bytes().size()) + 1);
                body.writeBytes(now.bytes());
            }
        }
    }
}

void readModButtonsOf(ByteReader& reader, InputPacket& packet) {
    for (std::size_t i = 0; i < packet.steps.size() && reader.left() > 0; i++) {
        for (std::size_t player = 0; player < packet.steps[i].size(); player++) {
            const std::uint32_t size = reader.readVar();
            packet.steps[i][player].mod_buttons = size > 0 ? ModButtons::fromBytes(reader.readBytes(size - 1)) : i > 0 ? packet.steps[i - 1][player].mod_buttons : ModButtons();
        }
    }
}

ByteWriter writeInputPacket(const InputPacket& packet) {
    ByteWriter body;
    body.writeU8(static_cast<std::uint8_t>(BodyKind::INPUT));
    body.writeU32(packet.newest_step);
    body.writeU32(packet.confirmed);
    body.writeU8(static_cast<std::uint8_t>(packet.steps.size()));
    for (const std::vector<RiderInput>& step : packet.steps) {
        for (const RiderInput& input : step) {
            body.writeBytes(toBytes(input));
        }
    }
    writeModButtonsOf(body, packet);
    return body;
}

std::optional<InputPacket> readInputPacket(ByteReader& reader, std::size_t players) {
    InputPacket packet;
    packet.newest_step = reader.readU32();
    packet.confirmed = reader.readU32();
    const std::size_t count = reader.readU8();
    if (!reader.isOk() || reader.left() < count * players * INPUT_BYTES) {
        return std::nullopt;
    }
    packet.steps.assign(count, std::vector<RiderInput>(players));
    for (std::vector<RiderInput>& step : packet.steps) {
        for (RiderInput& input : step) {
            input = fromBytes({reader.readU8(), reader.readU8(), reader.readU8(), reader.readU8(), reader.readU8()});
        }
    }
    readModButtonsOf(reader, packet);
    if (!reader.isFinished()) {
        return std::nullopt;
    }
    return packet;
}

// How many changed, then for each: how many slots were skipped, one bit for each byte that differs, those bytes, and the mods'
// buttons if they differ.
void writeInputChanges(ByteWriter& writer, std::span<const RiderInput> inputs, std::span<const RiderInput> inputs_before) {
    ByteWriter changes;
    std::uint32_t count = 0;
    std::size_t next = 0;  // behind the last one that changed
    for (std::size_t slot = 0; slot < inputs.size(); slot++) {
        const auto now = toBytes(inputs[slot]);
        const RiderInput nothing;
        const RiderInput& last = slot < inputs_before.size() ? inputs_before[slot] : nothing;
        const auto before = toBytes(last);
        const bool has_new_buttons = inputs[slot].mod_buttons != last.mod_buttons;
        if (now == before && !has_new_buttons) {
            continue;
        }
        changes.writeVar(static_cast<std::uint32_t>(slot - next));
        next = slot + 1;
        count++;
        std::uint8_t which = has_new_buttons ? MOD_BUTTONS_BIT : 0;
        for (std::size_t i = 0; i < INPUT_BYTES; i++) {
            which |= static_cast<std::uint8_t>((now[i] != before[i]) << i);
        }
        changes.writeU8(which);
        for (std::size_t i = 0; i < INPUT_BYTES; i++) {
            if (now[i] != before[i]) {
                changes.writeU8(now[i]);
            }
        }
        if (has_new_buttons) {
            writeModButtons(changes, inputs[slot].mod_buttons);
        }
    }
    writer.writeVar(count);
    writer.writeBytes(changes.bytes());
}

bool readInputChanges(ByteReader& reader, std::vector<RiderInput>& inputs) {
    const std::uint32_t count = reader.readVar();
    std::uint32_t next = 0;
    for (std::uint32_t i = 0; i < count && reader.isOk(); i++) {
        const std::uint32_t skipped = reader.readVar();
        const std::uint8_t which = reader.readU8();
        if (!reader.isOk() || skipped >= MAX_RIDER_SLOT || next + skipped >= MAX_RIDER_SLOT) {
            return false;
        }
        const std::uint32_t slot = next + skipped;
        next = slot + 1;
        if (inputs.size() <= slot) {
            inputs.resize(slot + 1);
        }
        auto bytes = toBytes(inputs[slot]);
        for (std::size_t byte = 0; byte < INPUT_BYTES; byte++) {
            bytes[byte] = (which >> byte & 1) != 0 ? reader.readU8() : bytes[byte];
        }
        ModButtons mod_buttons = (which & MOD_BUTTONS_BIT) != 0 ? readModButtons(reader) : std::move(inputs[slot].mod_buttons);
        inputs[slot] = fromBytes(bytes);
        inputs[slot].mod_buttons = std::move(mod_buttons);
    }
    return reader.isOk();
}

// --- Steps ---

Bytes packStep(const StepNews& news, std::span<const RiderInput> inputs_before) {
    ByteWriter packed;
    packed.writeVar(news.changes * 2 + (news.checksum ? 1 : 0));
    if (news.checksum) {
        packed.writeU32(*news.checksum);
    }
    writeInputChanges(packed, news.inputs, inputs_before);
    return packed.bytes();
}

std::optional<StepNews> readStep(const Bytes& packed, std::span<const RiderInput> inputs_before) {
    ByteReader reader(packed);
    StepNews news;
    const std::uint32_t head = reader.readVar();
    news.changes = head / 2;
    if (head % 2 != 0) {
        news.checksum = reader.readU32();
    }
    news.inputs.assign(inputs_before.begin(), inputs_before.end());
    if (!readInputChanges(reader, news.inputs) || !reader.isFinished()) {
        return std::nullopt;
    }
    return news;
}

void writeStepsStart(ByteWriter& writer, const StepsStart& start) {
    writer.writeU32(start.newest_step);
    writer.writeU32(start.newest_input);
    const float lead = std::clamp(start.input_lead * LEAD_UNITS, -32000.0f, 32000.0f);
    writer.writeU16(static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(lead))));
}

StepsStart readStepsStart(ByteReader& reader) {
    StepsStart start;
    start.newest_step = reader.readU32();
    start.newest_input = reader.readU32();
    start.input_lead = static_cast<float>(static_cast<std::int16_t>(reader.readU16())) / LEAD_UNITS;
    return start;
}

void writeStepPiece(ByteWriter& writer, const StepPiece& piece) {
    writer.writeU32(piece.step);
    writer.writeVar(piece.piece);
    writer.writeVar(piece.pieces);
    writer.writeVar(static_cast<std::uint32_t>(piece.bytes.size()));
    writer.writeBytes(piece.bytes);
}

StepPiece readStepPiece(ByteReader& reader) {
    StepPiece piece;
    piece.step = reader.readU32();
    piece.piece = reader.readVar();
    piece.pieces = reader.readVar();
    piece.bytes = reader.readBytes(reader.readVar());
    return piece;
}
