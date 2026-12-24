#include "net/client.hpp"

#include <algorithm>
#include <cmath>
#include <random>

namespace {

constexpr double HELLO_SECONDS = 0.25;
constexpr double GIVE_UP_SECONDS = 10;
constexpr int MAX_PACKETS_PER_UPDATE = 10000;
constexpr std::uint64_t MAX_FETCHED_BYTES = 256 * 1024 * 1024;  // all of a host's mods together

bool readStatus(ByteReader& reader, Rider& rider) {
    const std::uint8_t control = reader.readU8();
    rider.control = static_cast<RiderControl>(control);
    rider.health = std::clamp(reader.readF32(), 0.0f, 100.0f);
    rider.score = reader.readU32();
    rider.finish_step = reader.readU32();
    return reader.isFinished() && control < RIDER_CONTROL_COUNT;
}

}  // namespace

Client::Client(std::unique_ptr<Transport> transport, Address host, ClientSettings settings)
    : m_transport(std::move(transport)),
      m_host(host),
      m_settings(std::move(settings)),
      m_rejoin_key(m_settings.rejoin_key),
      m_race(m_settings.players.size()) {
    CHECK(!m_settings.players.empty() && m_settings.players.size() <= MAX_LOCAL_PLAYERS, "wrong number of players",
          m_settings.players.size());
    std::random_device device;
    m_salt = static_cast<std::uint64_t>(device()) << 32 | device();
}

Client::~Client() {
    end(END_LEFT);
}

void Client::end(const char* key, std::string detail) {
    if (m_state == ClientState::ENDED) {
        return;
    }
    if (m_link) {
        m_link->sendBye(ByeReason::LEFT);
    }
    m_state = ClientState::ENDED;
    m_end_reason = {key, std::move(detail)};
    LOG_INFO("net", "client ended: {} {}", m_end_reason.key, m_end_reason.detail);
}

// --- Connecting ---

void Client::sendHello(double now) {
    m_last_hello = now;
    ByteWriter packet = beginPacket(PacketKind::HELLO);
    packet.writeU16(PROTOCOL_VERSION);
    packet.writeU64(m_salt);
    packet.writeU64(m_link ? m_link->session() : 0);
    packet.writeU64(m_rejoin_key);
    packet.writeU8(static_cast<std::uint8_t>(m_settings.players.size()));
    m_transport->send(m_host, packet.bytes());
}

void Client::receivePacket(Address from, std::span<const std::uint8_t> packet, double now) {
    ByteReader reader(packet);
    PacketKind kind;
    if (from != m_host || !readPacketStart(reader, kind)) {
        return;
    }
    const std::uint64_t number = reader.readU64();  // our salt until there is a session, then that
    if (!reader.isOk()) {
        return;
    }
    if (kind == PacketKind::CHALLENGE && number == m_salt && !m_link) {
        const std::uint64_t session = reader.readU64();
        if (reader.isFinished()) {
            m_link = std::make_unique<Link>(*m_transport, m_host, session);
            sendHello(now);
        }
        return;
    }
    if (kind == PacketKind::REFUSED && number == m_salt && !m_is_welcome) {
        const auto reason = static_cast<RefusedReason>(reader.readU8());
        if (reader.isFinished()) {
            end(reason == RefusedReason::FULL ? END_FULL : END_OTHER_VERSION);
        }
        return;
    }
    if (!m_link || number != m_link->session()) {
        return;
    }
    if (kind == PacketKind::BYE) {
        end(static_cast<ByeReason>(reader.readU8()) == ByeReason::DROPPED ? END_DROPPED : END_HOST_LEFT);
        return;
    }
    std::vector<Bytes> messages;
    std::span<const std::uint8_t> body;
    if (kind != PacketKind::DATA || !m_link->receive(reader, now, messages, body)) {
        return;
    }
    m_last_heard = now;
    for (const Bytes& message : messages) {
        if (!receiveMessage(message)) {
            end(END_BAD_HOST);
        }
        if (m_state == ClientState::ENDED) {
            return;
        }
    }
    ByteReader body_reader(body);
    if (m_state == ClientState::PLAYING && static_cast<BodyKind>(body_reader.readU8()) == BodyKind::SNAPSHOT) {
        if (const auto round_trip = m_race.receiveSnapshot(body_reader)) {
            m_link->noteRoundTrip(*round_trip);
        }
    }
}

// --- What the host tells ---

bool Client::readName(ByteReader& reader, TextId& name) const {
    const std::uint32_t number = reader.readVar();
    if (!reader.isOk() || number >= m_names.size()) {
        return false;
    }
    name = m_names[number];
    return true;
}

bool Client::receiveMessage(const Bytes& message) {
    ByteReader reader(message);
    const auto kind = static_cast<HostMessage>(reader.readU8());
    if (!reader.isOk()) {
        return false;
    }
    switch (kind) {
        case HostMessage::WELCOME: {
            const std::uint64_t key = reader.readU64();
            const std::uint32_t mods = reader.readVar();
            if (!reader.isFinished() || m_is_welcome || mods > MAX_SENT_MODS) {
                return false;
            }
            m_is_welcome = true;
            m_rejoin_key = key;
            m_mods_expected = mods;
            checkMods();
            return true;
        }
        case HostMessage::MOD_ENTRY:
            return receiveModEntry(reader);
        case HostMessage::MOD_DATA:
            return receiveModData(reader);
        default:
            break;
    }
    if (m_state != ClientState::PLAYING) {
        return false;  // the rest only comes after we said READY
    }

    World& world = m_race.world();
    switch (kind) {
        case HostMessage::EVERYTHING:
            m_names.clear();
            world.riders.clear();
            world.shared_values.clear();
            return reader.isFinished();
        case HostMessage::NAME: {
            const std::string text = reader.readText(2 * MAX_NAME_LENGTH + 1);
            const std::optional<TextId> name = text.empty() ? TextId() : TextId::parse(text);
            if (!reader.isFinished() || !name || m_names.size() >= MAX_SENT_NAMES) {
                return false;
            }
            m_names.push_back(*name);
            return true;
        }
        case HostMessage::RACE: {
            const std::uint32_t race = reader.readU32();
            const std::uint32_t began_at = reader.readU32();
            const bool is_running = reader.readU8() != 0;
            TextId track;
            if (!readName(reader, track) || !reader.isFinished()) {
                return false;
            }
            if (is_running && world.content.tracks.find(track) == nullptr) {
                end(END_CONTENT_DIFFERS, track.text());
                return true;
            }
            m_race.begin(race, began_at, is_running, track);
            return true;
        }
        case HostMessage::RIDER:
            return receiveRider(reader);
        case HostMessage::RIDER_STATUS: {
            const RiderId id = readRiderId(reader);
            Rider told;
            if (!readStatus(reader, told)) {
                return false;
            }
            if (Rider* rider = world.riders.find(id)) {
                rider->control = told.control;
                rider->health = told.health;
                rider->score = told.score;
                rider->finish_step = told.finish_step;
            }
            return true;
        }
        case HostMessage::RIDER_REMOVED: {
            const RiderId id = readRiderId(reader);
            m_race.removeRider(id);
            return reader.isFinished();
        }
        case HostMessage::YOUR_RIDERS: {
            std::vector<RiderId> riders(m_settings.players.size());
            for (RiderId& id : riders) {
                id = readRiderId(reader);
            }
            if (!reader.isFinished()) {
                return false;
            }
            m_race.setLocalRiders(riders);
            return true;
        }
        case HostMessage::SKY: {
            const std::uint8_t weather = reader.readU8();
            const float sun_height = reader.readF32();
            if (!reader.isFinished() || weather >= WEATHER_COUNT) {
                return false;
            }
            world.sky = {static_cast<Weather>(weather), sun_height};
            return true;
        }
        case HostMessage::SHARED_VALUE:
            return receiveSharedValue(reader);
        case HostMessage::SHARED_VALUE_GONE: {
            TextId name;
            if (!readName(reader, name) || !reader.isFinished()) {
                return false;
            }
            world.shared_values.erase(name);
            return true;
        }
        case HostMessage::HIT: {
            Hit hit;
            hit.number = reader.readU32();
            hit.step = reader.readU32();
            hit.attacker = readRiderId(reader);
            hit.victim = readRiderId(reader);
            m_hits.push_back(hit);
            return reader.isFinished();
        }
        default:
            return false;
    }
}

bool Client::receiveRider(ByteReader& reader) {
    const RiderId id = readRiderId(reader);
    Rider rider;
    if (!readName(reader, rider.bike)) {
        return false;
    }
    rider.name = cleanName(reader.readText(MAX_RIDER_NAME));
    if (!readStatus(reader, rider) || !id || id.index >= MAX_RIDER_SLOT) {
        return false;
    }
    if (m_race.world().content.bikes.find(rider.bike) == nullptr) {
        end(END_CONTENT_DIFFERS, rider.bike.text());
        return true;
    }
    m_race.putRider(id, std::move(rider));
    return true;
}

bool Client::receiveSharedValue(ByteReader& reader) {
    TextId name;
    if (!readName(reader, name)) {
        return false;
    }
    SharedValue value;
    switch (reader.readU8()) {
        case 0:
            value = reader.readU8() != 0;
            break;
        case 1:
            value = reader.readF64();
            break;
        case 2:
            value = reader.readText(MAX_SHARED_TEXT);
            break;
        default:
            return false;
    }
    if (!reader.isFinished()) {
        return false;
    }
    m_race.world().shared_values.insert_or_assign(name, std::move(value));
    return true;
}

// --- Mods ---

bool Client::receiveModEntry(ByteReader& reader) {
    WantedMod wanted;
    wanted.info.id = reader.readText(MAX_NAME_LENGTH);
    wanted.info.version = reader.readU32();
    wanted.info.size = reader.readU32();
    const auto hash = reader.readBytes(wanted.info.hash.size());
    const bool is_new = std::none_of(m_mods.begin(), m_mods.end(),
                                     [&](const WantedMod& other) { return other.info.id == wanted.info.id; });
    if (!reader.isFinished() || !isSafeName(wanted.info.id) || !is_new || m_state != ClientState::CONNECTING ||
        m_mods.size() >= m_mods_expected) {
        return false;
    }
    std::copy(hash.begin(), hash.end(), wanted.info.hash.begin());

    const auto isWanted = [&](const Mod& mod) {
        return mod.info.id == wanted.info.id && mod.info.version == wanted.info.version &&
               mod.info.hash == wanted.info.hash && mod.info.kind == ModKind::GAMEPLAY;
    };
    const auto own = std::find_if(m_settings.mods.begin(), m_settings.mods.end(), isWanted);
    if (own != m_settings.mods.end()) {
        wanted.mod = *own;
    } else if (auto sent = findSentMod(m_settings.sent_mods_folder, wanted.info.hash); sent && isWanted(*sent)) {
        wanted.mod = std::move(sent);
    }
    m_mods.push_back(std::move(wanted));
    checkMods();
    return true;
}

std::vector<ModInfo> Client::missingMods() const {
    std::vector<ModInfo> missing;
    for (const WantedMod& wanted : m_mods) {
        if (!wanted.mod) {
            missing.push_back(wanted.info);
        }
    }
    return missing;
}

ModProgress Client::modProgress() const {
    ModProgress progress;
    for (const WantedMod& wanted : m_mods) {
        progress.received += wanted.mod ? wanted.info.size : wanted.received.size();
        progress.total += wanted.info.size;
    }
    return progress;
}

// Once the whole list is here: is anything missing?
void Client::checkMods() {
    if (m_mods.size() != m_mods_expected) {
        return;
    }
    const std::vector<ModInfo> missing = missingMods();
    std::uint64_t bytes = 0;
    for (const ModInfo& info : missing) {
        bytes += info.size;
        if (info.size == 0 || info.size > MAX_SENT_MOD_BYTES || bytes > MAX_FETCHED_BYTES) {
            end(END_MOD_TOO_LARGE, info.id);
            return;
        }
    }
    if (missing.empty()) {
        startPlaying();
    } else {
        LOG_INFO("net", "{} of the host's {} mods are missing", missing.size(), m_mods.size());
        m_state = ClientState::ASKING_FOR_MODS;
    }
}

void Client::answerMods(bool get_them) {
    if (m_state != ClientState::ASKING_FOR_MODS) {
        return;
    }
    if (!get_them) {
        end(END_MODS_REFUSED);
        return;
    }
    m_state = ClientState::GETTING_MODS;
    for (std::uint32_t i = 0; i < m_mods.size(); i++) {
        if (!m_mods[i].mod) {
            ByteWriter message = beginMessage(ClientMessage::MOD_REQUEST);
            message.writeVar(i);
            m_link->sendReliable(message);
        }
    }
}

bool Client::receiveModData(ByteReader& reader) {
    const std::uint32_t index = reader.readVar();
    const auto piece = reader.readRest();
    if (!reader.isOk() || m_state != ClientState::GETTING_MODS || index >= m_mods.size() || m_mods[index].mod) {
        return false;
    }
    WantedMod& wanted = m_mods[index];
    if (piece.size() > wanted.info.size - wanted.received.size()) {
        return false;
    }
    wanted.received.append(piece.begin(), piece.end());
    if (wanted.received.size() < wanted.info.size) {
        return true;
    }

    std::optional<Mod> mod = unpackMod(wanted.received);
    if (!mod || mod->info != wanted.info) {
        end(END_BAD_MOD, wanted.info.id);  // not what the host announced
        return true;
    }
    if (!saveSentMod(m_settings.sent_mods_folder, *mod)) {
        LOG_WARNING("net", "can't save the mod {}; it will be needed again next time", wanted.info.id);
    }
    LOG_INFO("net", "got the mod {} version {}, {} bytes", wanted.info.id, wanted.info.version, wanted.info.size);
    wanted.mod = std::move(mod);
    wanted.received = {};
    if (missingMods().empty()) {
        startPlaying();
    }
    return true;
}

// Every mod is here, to the byte as the host has it.
void Client::startPlaying() {
    std::vector<Mod> mods;
    for (WantedMod& wanted : m_mods) {
        mods.push_back(*wanted.mod);
    }
    m_scripts = m_settings.make_scripts();
    std::string error;
    if (!m_scripts->load(mods, m_race.world(), error)) {
        end(END_MOD_FAILED, error);
        return;
    }
    m_state = ClientState::PLAYING;
    ByteWriter ready = beginMessage(ClientMessage::READY);
    ready.writeU8(static_cast<std::uint8_t>(m_settings.players.size()));
    for (const RiderWish& player : m_settings.players) {
        ready.writeText(cleanName(player.name));
        ready.writeText(player.bike.text());
    }
    m_link->sendReliable(ready);
}

// --- Every frame ---

void Client::update(double now, std::span<const RiderInput> inputs) {
    m_hits.clear();
    m_transport->update(now);
    if (m_state == ClientState::ENDED) {
        return;
    }
    if (m_last_heard < 0) {
        m_last_heard = now;
    }
    m_race.startUpdate(now);

    Address from;
    Bytes packet;
    for (int i = 0; i < MAX_PACKETS_PER_UPDATE && m_transport->receive(from, packet); i++) {
        receivePacket(from, packet, now);
        if (m_state == ClientState::ENDED) {
            return;
        }
    }
    if (now - m_last_heard > (m_is_welcome ? TIMEOUT_SECONDS : GIVE_UP_SECONDS)) {
        end(END_NO_ANSWER);
        return;
    }
    if (!m_is_welcome && (m_last_hello < 0 || now - m_last_hello >= HELLO_SECONDS)) {
        sendHello(now);
    }
    if (m_state == ClientState::PLAYING && m_race.advance(inputs, m_link->roundTrip())) {
        m_link->sendBody(m_race.inputBody(), now);
    }
    if (m_link) {
        m_link->flush(now);
    }
}
