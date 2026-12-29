#include "net/client.hpp"

#include <algorithm>
#include <cmath>

namespace {

constexpr double HELLO_SECONDS = 0.25;
constexpr double GIVE_UP_SECONDS = 10;
constexpr int MAX_PACKETS_PER_UPDATE = 10000;
constexpr std::uint64_t MAX_FETCHED_BYTES = 256 * 1024 * 1024;  // all of a host's mods together

constexpr int MOST_PING_MS = 9999;  // that anybody has to show

constexpr double SECOND_COPY_SECONDS = 0.015;  // after the first: packets get lost
constexpr std::uint64_t MOST_DISAGREEMENTS = 5;  // then it makes no sense to go on

}  // namespace

Client::Client(std::unique_ptr<Transport> transport, Address host, ClientSettings settings)
    : m_transport(std::move(transport)),
      m_host(host),
      m_settings(std::move(settings)),
      m_rejoin_key(m_settings.rejoin_key),
      m_race(*m_settings.map, m_settings.players.size()),
      m_pressed(m_settings.players.size()),
      m_mod_pressed(m_settings.players.size()) {
    CHECK(!m_settings.players.empty() && m_settings.players.size() <= MAX_PLAYERS_PER_CLIENT, "wrong number of players",
          m_settings.players.size());
    m_race.startWorld().content = std::move(m_settings.content);
    m_salt = randomU64();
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
            end(reason == RefusedReason::FULL ? END_FULL : reason == RefusedReason::REMOVED ? END_REMOVED : END_OTHER_VERSION);
        }
        return;
    }
    if (!m_link || number != m_link->session()) {
        return;
    }
    if (kind == PacketKind::BYE) {
        switch (static_cast<ByeReason>(reader.readU8())) {
            case ByeReason::DROPPED: end(END_DROPPED); break;
            case ByeReason::OTHER_CONTENT: end(END_CONTENT_DIFFERS); break;
            case ByeReason::REMOVED: end(END_REMOVED); break;
            default: end(END_HOST_LEFT); break;
        }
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
    if (m_state == ClientState::PLAYING && static_cast<BodyKind>(body_reader.readU8()) == BodyKind::STEPS) {
        if (const auto round_trip = m_race.receiveSteps(body_reader, now)) {
            m_link->noteRoundTrip(*round_trip);
        }
    }
}

// --- What the host tells ---

bool Client::receiveMessage(const Bytes& message) {
    ByteReader reader(message);
    const auto kind = static_cast<HostMessage>(reader.readU8());
    if (!reader.isOk()) {
        return false;
    }
    switch (kind) {
        case HostMessage::WELCOME: {
            const std::uint64_t key = reader.readU64();
            std::vector<std::uint32_t> players(m_settings.players.size());
            for (std::uint32_t& player : players) {
                player = reader.readU32();
            }
            const std::uint32_t mods = reader.readVar();
            const bool gets_mods = reader.readU8() != 0;
            if (!reader.isFinished() || m_is_welcome || mods > MAX_SENT_MODS) {
                return false;
            }
            m_is_welcome = true;
            m_rejoin_key = key;
            m_own_players = players;
            m_race.setPlayers(std::move(players));
            m_mods_expected = mods;
            m_gets_mods = gets_mods;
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
        return false;  // the rest only comes after we said ENTER
    }

    switch (kind) {
        case HostMessage::PLAYERS: return receivePlayers(reader);
        case HostMessage::PINGS: return receivePings(reader);
        case HostMessage::CHAT: return receiveChat(reader);
        case HostMessage::WHOLE: return m_race.receiveWhole(reader);
        case HostMessage::CHANGES: return m_race.receiveChanges(reader);
        default: return false;
    }
}

bool Client::receivePlayers(ByteReader& reader) {
    m_lobby.is_picking = reader.readU8() != 0;
    m_lobby.players.clear();
    while (reader.isOk() && reader.left() > 0 && m_lobby.players.size() < MAX_LISTED_PLAYERS) {
        const std::uint8_t flags = reader.readU8();
        const int ping_ms = static_cast<int>(std::min<std::uint32_t>(reader.readVar(), MOST_PING_MS));
        const std::size_t first = m_lobby.players.size();
        for (int left = reader.readU8(); left > 0 && reader.isOk(); left--) {
            LobbyPlayer player;
            player.number = reader.readU32();
            player.is_ready = reader.readU8() != 0;
            const RiderWish wish = readWishes(reader, 1)[0];
            player.name = wish.name;
            player.bike = wish.bike;
            player.figure = wish.figure;
            player.pc = m_lobby.players.size() > first ? m_lobby.players[first].number : player.number;
            player.is_host = (flags & PC_IS_HOST) != 0;
            player.is_away = (flags & PC_IS_AWAY) != 0;
            player.is_own = std::ranges::find(m_own_players, player.number) != m_own_players.end();
            player.ping_ms = ping_ms;
            m_lobby.players.push_back(std::move(player));
        }
    }
    return reader.isFinished();
}

bool Client::receivePings(ByteReader& reader) {
    while (reader.isOk() && reader.left() > 0) {
        const std::uint32_t pc = reader.readU32();
        const int ping_ms = static_cast<int>(std::min<std::uint32_t>(reader.readVar(), MOST_PING_MS));
        for (LobbyPlayer& player : m_lobby.players) {
            player.ping_ms = player.pc == pc ? ping_ms : player.ping_ms;
        }
    }
    return reader.isFinished();
}

bool Client::receiveChat(ByteReader& reader) {
    ChatLine line;
    line.number = reader.readU32();
    line.player = reader.readU32();
    line.name = cleanName(reader.readText(MAX_RIDER_NAME));
    line.text = cleanText(reader.readText(MAX_CHAT_BYTES), MAX_CHAT_BYTES);
    if (!reader.isFinished() || (!m_lobby.chat.empty() && line.number <= m_lobby.chat.back().number)) {
        return false;
    }
    m_lobby.chat.push_back(std::move(line));
    if (m_lobby.chat.size() > CHAT_LINES_KEPT) {
        m_lobby.chat.pop_front();
    }
    return true;
}

// --- Mods ---

bool Client::receiveModEntry(ByteReader& reader) {
    WantedMod wanted;
    wanted.info.id = reader.readText(MAX_NAME_LENGTH);
    wanted.name = cleanText(reader.readText(MAX_SHOWN_MOD_NAME), MAX_SHOWN_MOD_NAME);
    wanted.info.version = reader.readU32();
    wanted.info.size = reader.readU32();
    const auto hash = reader.readBytes(wanted.info.hash.size());
    wanted.options = readOptions(reader);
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

std::vector<Mod> Client::mods() const {
    std::vector<Mod> mods;
    for (const WantedMod& wanted : m_mods) {
        if (wanted.mod) {
            mods.push_back(*wanted.mod);
            mods.back().chosen = wanted.options;
        }
    }
    return mods;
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

std::string Client::modName(const std::string& id) const {
    const auto found = std::ranges::find(m_mods, id, [](const WantedMod& wanted) { return wanted.info.id; });
    return found == m_mods.end() || found->name.empty() ? id : found->name;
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
    if (!missing.empty() && !m_gets_mods) {
        std::string list;
        for (const ModInfo& info : missing) {
            list += (list.empty() ? "" : ", ") + info.id + " " + std::to_string(info.version);
        }
        end(END_MODS_MISSING, list);
        return;
    }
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
    const std::vector<Mod> mods = this->mods();
    if (m_settings.change_world) {
        m_settings.change_world(mods, m_race.startWorld().content);
    }
    m_scripts = m_settings.make_scripts();
    std::string error;
    if (!m_scripts->load(mods, m_race.startWorld(), error)) {
        end(END_MOD_FAILED, error);
        return;
    }
    m_state = ClientState::PLAYING;
    ByteWriter enter = beginMessage(ClientMessage::ENTER);
    enter.writeU32(checksumOf(m_race.startWorld().content));
    writeWishes(enter, m_settings.players);
    m_link->sendReliable(enter);
}

// --- Every frame ---

void Client::setWishes(std::vector<RiderWish> wishes) {
    wishes.resize(m_settings.players.size());
    m_settings.players = std::move(wishes);
    if (m_state == ClientState::PLAYING) {
        ByteWriter message = beginMessage(ClientMessage::WISHES);
        writeWishes(message, m_settings.players);
        m_link->sendReliable(message);
    }
}

void Client::setReady(std::size_t player, bool is_ready) {
    if (m_state == ClientState::PLAYING && player < m_settings.players.size()) {
        ByteWriter message = beginMessage(ClientMessage::READY);
        message.writeU8(static_cast<std::uint8_t>(player));
        message.writeU8(is_ready);
        m_link->sendReliable(message);
    }
}

bool Client::say(std::size_t player, std::string_view text) {
    const std::string clean = cleanText(text, MAX_CHAT_BYTES);
    if (m_state != ClientState::PLAYING || player >= m_settings.players.size() || clean.empty() || !m_chat_limit.take(m_now)) {
        return false;
    }
    ByteWriter message = beginMessage(ClientMessage::SAY);
    message.writeU8(static_cast<std::uint8_t>(player));
    message.writeText(clean);
    m_link->sendReliable(message);
    return true;
}

void Client::receive(double now) {
    m_now = now;
    m_transport->update(now);
    if (m_state == ClientState::ENDED) {
        return;
    }
    if (m_last_heard < 0) {
        m_last_heard = now;
    }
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
    if (m_state != ClientState::PLAYING) {
        return;
    }
    m_race.catchUp(now);
    m_lobby.race = {world().track, world().rules, world().bugs};
    m_lobby.is_race_on = world().is_running;
    if (m_race.takeAskWhole()) {
        if (++m_disagreements > MOST_DISAGREEMENTS) {
            end(END_CONTENT_DIFFERS);
            return;
        }
        m_link->sendReliable(beginMessage(ClientMessage::ASK_WHOLE));
    }
}

void Client::step(double now, std::span<const RiderInput> inputs, std::vector<RideEvent>& events) {
    if (m_state == ClientState::PLAYING) {
        m_race.step(now, inputs, events);
    }
}

void Client::send(double now) {
    if (m_state == ClientState::ENDED) {
        return;
    }
    if (!m_is_welcome && (m_last_hello < 0 || now - m_last_hello >= HELLO_SECONDS)) {
        sendHello(now);
    }
    if (m_state == ClientState::PLAYING && m_race.step() != 0) {
        if (m_race.step() != m_step_sent) {
            m_step_sent = m_race.step();
            m_times_sent = 0;
        }
        if (m_times_sent == 0 || (m_times_sent == 1 && now - m_last_input >= SECOND_COPY_SECONDS)) {
            m_link->sendBody(writeInputPacket(m_race.inputPacket()), now);
            m_last_input = now;
            m_times_sent++;
        }
    }
    if (m_link) {
        m_link->flush(now);
    }
}

void Client::update(double now, std::span<const RiderInput> inputs) {
    constexpr int MOST_STEPS = 100;  // against a clock that can't be right
    m_events.clear();
    receive(now);
    for (std::size_t i = 0; i < m_pressed.size() && i < inputs.size(); i++) {
        for (int button = 0; button < RIDE_BUTTON_COUNT; button++) {
            const auto which = static_cast<RideButton>(button);
            m_pressed[i].set(which, m_pressed[i].has(which) || inputs[i].buttons.has(which));
        }
        m_mod_pressed[i].add(inputs[i].mod_buttons);
    }
    for (int i = 0; i < MOST_STEPS && nextStepTime() <= now; i++) {
        std::vector<RiderInput> given(inputs.begin(), inputs.end());
        given.resize(m_pressed.size());
        for (std::size_t player = 0; player < given.size(); player++) {
            given[player].buttons = m_pressed[player];
            m_pressed[player] = player < inputs.size() ? inputs[player].buttons : RideButtons{};
            given[player].mod_buttons = std::exchange(m_mod_pressed[player], player < inputs.size() ? inputs[player].mod_buttons : ModButtons());
        }
        const std::uint32_t before = m_race.step();
        step(now, given, m_events);
        if (m_race.step() == before) {
            break;  // it waits for the host
        }
    }
    send(now);
}
