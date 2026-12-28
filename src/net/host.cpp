#include "net/host.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

#include "game/race/police.hpp"
#include "game/race/race_step.hpp"
#include "game/race/track_path.hpp"
#include "game/riders/pick.hpp"
#include "net/game_search.hpp"

namespace {

constexpr double KEEP_RIDER_SECONDS = 30;        // for players who lost the connection
constexpr double LONGEST_CATCH_UP_SECONDS = 0.25;  // after a long stall the race loses time instead of racing to catch up
constexpr int MAX_PACKETS_PER_UPDATE = 10000;    // so a flood can't stop the race
constexpr std::size_t MAX_BACKLOG = 20000;       // pieces of messages that one client may leave unanswered
constexpr std::size_t MOD_BACKLOG = 128;         // pieces of mods under way to one client
constexpr double MOD_BURST_SECONDS = 0.05;       // how much unused budget is saved up
constexpr int TIMES_SENT = 3;                    // each step goes out in so many packets, in case some get lost
constexpr double CHECK_SECONDS = 1;              // from one checksum to the next
constexpr double PLAYERS_SECONDS = 0.1;          // from one list of players to the next, however often they change something
constexpr double PINGS_SECONDS = 2;
constexpr std::uint32_t MOST_STEPS_BEHIND = INPUT_HISTORY - 2;  // who lacks more gets the whole World again
constexpr std::size_t FIND_START_BYTES = 4 + 1 + 2 + 8;  // of a FIND, before its padding: mark, kind, protocol, number

// SipHash-2-4 of two numbers: short, and nobody without the key can work out a result.
std::uint64_t keyedHash(const std::uint64_t (&key)[2], std::uint64_t first, std::uint64_t second) {
    std::uint64_t a = key[0] ^ 0x736F6D6570736575, b = key[1] ^ 0x646F72616E646F6D;
    std::uint64_t c = key[0] ^ 0x6C7967656E657261, d = key[1] ^ 0x7465646279746573;
    const auto mix = [&](int rounds) {
        for (int i = 0; i < rounds; i++) {
            a += b, b = std::rotl(b, 13) ^ a, a = std::rotl(a, 32);
            c += d, d = std::rotl(d, 16) ^ c;
            a += d, d = std::rotl(d, 21) ^ a;
            c += b, b = std::rotl(b, 17) ^ c, c = std::rotl(c, 32);
        }
    };
    for (const std::uint64_t word : {first, second, std::uint64_t{16} << 56}) {
        d ^= word;
        mix(2);
        a ^= word;
    }
    c ^= 0xFF;
    mix(4);
    return a ^ b ^ c ^ d;
}

std::uint32_t pingOf(const Link& link) { return static_cast<std::uint32_t>(std::lround(link.roundTrip() * 1000)); }

}  // namespace

std::unique_ptr<Host> Host::start(std::unique_ptr<Transport> transport, HostSettings settings, EndReason& why) {
    std::unique_ptr<Host> host(new Host(std::move(transport), std::move(settings)));
    const auto fail = [&](const char* key, std::string detail) {
        why = {key, std::move(detail)};
        LOG_WARNING("net", "the host doesn't start: {} {}", why.key, why.detail);
        return nullptr;
    };

    std::vector<Mod> mods = std::move(host->m_settings.mods);
    std::erase_if(mods, [](const Mod& mod) { return mod.info.kind != ModKind::GAMEPLAY; });
    std::vector<std::string> problems;
    mods = orderMods(std::move(mods), problems);
    if (!problems.empty() || mods.size() > MAX_SENT_MODS) {
        return fail(END_MODS_DONT_FIT, problems.empty() ? std::to_string(mods.size()) : problems[0]);
    }
    for (const Mod& mod : mods) {
        host->m_mods.push_back(mod.info);
        host->m_packed_mods.push_back(packMod(mod));
        CHECK(host->m_packed_mods.back().size() == mod.info.size, "a mod's size is wrong", mod.info.id, mod.info.size);
    }
    std::string error;
    CHECK(host->m_settings.map != nullptr, "a host without a world map");
    host->m_world.content = std::move(host->m_settings.content);
    host->m_scripts = host->m_settings.make_scripts();
    if (!host->m_scripts->load(mods, host->m_world, error)) {
        return fail(END_MOD_FAILED, error);
    }
    if (host->m_world.content.bikes.size() == 0) {
        return fail(END_MODS_DONT_FIT, "no bikes");
    }
    host->showNextRace(host->m_settings.race);
    if (!host->m_settings.race.track.empty() && !host->startRace(host->m_settings.race)) {
        return fail(END_NO_TRACK, host->m_settings.race.track.text());
    }
    host->m_told = partsOf(host->m_world);
    LOG_INFO("net", "hosting at {} with {} gameplay mods", addressText(host->address()), host->m_mods.size());
    return host;
}

Host::Host(std::unique_ptr<Transport> transport, HostSettings settings)
    : m_transport(std::move(transport)), m_settings(std::move(settings)) {
    m_world.random.seed = m_settings.seed;
    m_secret[0] = randomU64();
    m_secret[1] = randomU64();
    m_game_number = randomU64();
}

Host::~Host() {
    for (const auto& client : m_clients) {
        client->link.sendBye(ByeReason::LEFT);
    }
}

std::vector<ConnectedPlayer> Host::players() const {
    std::vector<ConnectedPlayer> result;
    for (const auto& client : m_clients) {
        for (const Player& player : client->players) {
            result.push_back({player.wish.name, player.rider, client->link.roundTrip(), client->is_silent, client->is_in_game});
        }
    }
    return result;
}

std::vector<TrafficCount> Host::traffic() const {
    std::vector<TrafficCount> result;
    for (const auto& client : m_clients) {
        result.push_back(client->link.sent());
    }
    return result;
}

// --- Connections ---

void Host::sendToAll(const ByteWriter& message) {
    for (const auto& client : m_clients) {
        if (client->is_in_game && !client->is_silent) {
            client->link.sendReliable(message);
        }
    }
}

// Only who can receive at the address it claims learns its session, and the host needn't remember
// anything about strangers until then.
std::uint64_t Host::sessionFor(Address from, std::uint64_t salt) const {
    return keyedHash(m_secret, static_cast<std::uint64_t>(from.ip) << 16 | from.port, salt);
}

Host::Client* Host::findClient(Address from, std::uint64_t session) {
    for (const auto& client : m_clients) {
        if (client->link.session() == session && client->link.address() == from) {
            return client.get();
        }
    }
    return nullptr;
}

bool Host::isRemoved(Address address) const { return !isOwn(address) && std::ranges::any_of(m_removed, [&](const Removed& removed) { return removed.address.ip == address.ip; }); }

void Host::receivePacket(Address from, std::span<const std::uint8_t> packet, double now) {
    ByteReader reader(packet);
    PacketKind kind;
    if (!readPacketStart(reader, kind)) {
        return;
    }
    if (kind == PacketKind::HELLO) {
        receiveHello(from, reader, now);
        return;
    }
    if (kind == PacketKind::FIND) {
        answerSearch(from, reader);
        return;
    }
    const std::uint64_t session = reader.readU64();
    Client* client = findClient(from, session);
    if (kind == PacketKind::DATA && std::ranges::any_of(m_removed, [&](const Removed& removed) { return removed.address == from && removed.session == session; })) {
        // It hasn't heard of it: the first news got lost.
        ByteWriter bye = beginPacket(PacketKind::BYE);
        bye.writeU64(session);
        bye.writeU8(static_cast<std::uint8_t>(ByeReason::REMOVED));
        m_transport->send(from, bye.bytes());
    }
    if (client == nullptr || !reader.isOk()) {
        return;
    }
    if (kind == PacketKind::BYE) {
        LOG_INFO("net", "{} left", addressText(from));
        dropClient(*client);
        return;
    }
    std::vector<Bytes> messages;
    std::span<const std::uint8_t> body;
    if (kind != PacketKind::DATA || !client->link.receive(reader, now, messages, body)) {
        return;
    }
    client->last_heard = now;
    if (client->is_silent) {
        LOG_INFO("net", "{} is back", addressText(from));
        client->is_silent = false;
        client->needs_whole = client->is_in_game;
        returnRiders(*client);
        m_is_list_stale = true;
    }
    for (const Bytes& message : messages) {
        receiveMessage(*client, message);
        if (findClient(from, session) == nullptr) {
            return;  // it was refused
        }
    }
    ByteReader body_reader(body);
    if (client->is_in_game && static_cast<BodyKind>(body_reader.readU8()) == BodyKind::INPUT) {
        receiveInput(*client, body_reader);
    }
}

void Host::refuse(Address from, std::uint64_t salt, RefusedReason reason) {
    ByteWriter packet = beginPacket(PacketKind::REFUSED);
    packet.writeU64(salt);
    packet.writeU8(static_cast<std::uint8_t>(reason));
    m_transport->send(from, packet.bytes());
}

// Only for those nearby, and never with more bytes than were asked with: so nobody can use this against others.
void Host::answerSearch(Address from, ByteReader& reader) {
    reader.readU16();  // its version: it sees from ours whether they fit
    const std::uint64_t number = reader.readU64();
    if (!reader.isOk() || reader.left() < FIND_BYTES - FIND_START_BYTES || !isNearby(from) || isRemoved(from)) {
        return;
    }
    std::uint32_t players = 0;
    std::string name;
    for (const auto& client : m_clients) {
        if (client->is_in_game) {
            players += static_cast<std::uint32_t>(client->players.size());
            name = name.empty() && isOwn(client->link.address()) ? client->players[0].wish.name : name;
        }
    }
    ByteWriter answer = beginPacket(PacketKind::GAME);
    answer.writeU16(PROTOCOL_VERSION);
    answer.writeU64(number);
    answer.writeU64(m_game_number);
    answer.writeText(name);
    answer.writeVar(players);
    answer.writeU8(m_world.is_running ? GAME_HAS_RACE : 0);
    answer.writeText(m_world.track.text());
    if (answer.size() <= FIND_BYTES) {
        m_transport->send(from, answer.bytes());
    }
}

// Nothing is kept of a stranger until an answered challenge has shown that the address is theirs.
void Host::receiveHello(Address from, ByteReader& reader, double now) {
    const std::uint16_t version = reader.readU16();
    const std::uint64_t salt = reader.readU64();
    const std::uint64_t claimed_session = reader.readU64();
    const std::uint64_t rejoin_key = reader.readU64();
    if (!reader.isOk()) {
        return;
    }
    if (version != PROTOCOL_VERSION) {
        // Only for developers: a stranger could fill the player's log with these.
        LOG_DEBUG("net", "refused {}: it has version {}", addressText(from), version);
        refuse(from, salt, RefusedReason::OTHER_VERSION);  // what follows may look different there
        return;
    }
    const std::size_t player_count = reader.readU8();
    if (!reader.isFinished() || player_count == 0 || player_count > MAX_PLAYERS_PER_CLIENT) {
        return;
    }
    const std::uint64_t session = sessionFor(from, salt);
    if (claimed_session != session) {
        ByteWriter packet = beginPacket(PacketKind::CHALLENGE);
        packet.writeU64(salt);
        packet.writeU64(session);
        m_transport->send(from, packet.bytes());
        return;
    }
    if (findClient(from, session) != nullptr) {
        return;  // a repeated hello; the welcome is on its way
    }

    auto client = std::make_unique<Client>(Link(*m_transport, from, session, MAX_CLIENT_MESSAGE));
    const auto old = std::find_if(m_clients.begin(), m_clients.end(), [&](const auto& other) {
        return rejoin_key != 0 && other->rejoin_key == rejoin_key;
    });
    // Who has a key is one of those who are still here, perhaps behind the same router.
    if (old == m_clients.end() && isRemoved(from)) {
        refuse(from, salt, RefusedReason::REMOVED);
        return;
    }
    std::size_t others = 0;
    for (const auto& other : m_clients) {
        others += old != m_clients.end() && other == *old ? 0 : other->players.size();
    }
    if (others + player_count > m_settings.max_players) {
        LOG_INFO("net", "refused {}: full", addressText(from));
        refuse(from, salt, RefusedReason::FULL);
        return;
    }
    if (old != m_clients.end()) {
        takeOver(*client, player_count, old);
    }
    client->players.resize(player_count);
    for (Player& player : client->players) {
        player.number = player.number != 0 ? player.number : m_next_player++;
        player.is_ready = false;
    }
    client->last_heard = now;
    client->rejoin_key = randomU64() | 1;  // 0 means "never been here"
    client->mods_requested.resize(m_mods.size());
    sendWelcome(*client);
    m_clients.push_back(std::move(client));
    LOG_INFO("net", "{} connected with {} players", addressText(from), player_count);
}

// The same players again, perhaps before we noticed that the old connection was dead.
void Host::takeOver(Client& client, std::size_t player_count, std::vector<std::unique_ptr<Client>>::iterator old) {
    goSilent(**old);
    client.players = std::move((*old)->players);
    m_clients.erase(old);
    m_is_list_stale = true;
    for (std::size_t i = player_count; i < client.players.size(); i++) {
        m_world.riders.remove(client.players[i].rider);
    }
}

// Who they are here, and which mods they need.
void Host::sendWelcome(Client& client) {
    ByteWriter welcome = beginMessage(HostMessage::WELCOME);
    welcome.writeU64(client.rejoin_key);
    for (const Player& player : client.players) {
        welcome.writeU32(player.number);
    }
    welcome.writeVar(static_cast<std::uint32_t>(m_mods.size()));
    client.link.sendReliable(welcome);
    for (const ModInfo& info : m_mods) {
        ByteWriter entry = beginMessage(HostMessage::MOD_ENTRY);
        entry.writeText(info.id);
        entry.writeU32(info.version);
        entry.writeU32(info.size);
        entry.writeBytes(info.hash);
        client.link.sendReliable(entry);
    }
}

void Host::receiveMessage(Client& client, const Bytes& message) {
    ByteReader reader(message);
    switch (static_cast<ClientMessage>(reader.readU8())) {
        case ClientMessage::MOD_REQUEST: {
            const std::uint32_t index = reader.readVar();
            // Once each, or a small request repeated could make us send without end.
            if (reader.isFinished() && index < m_mods.size() && !client.mods_requested[index]) {
                client.mods_requested[index] = true;
                client.mods_to_send.push_back(index);
                LOG_INFO("net", "sending the mod {} to {}", m_mods[index].id, addressText(client.link.address()));
            }
            break;
        }
        case ClientMessage::ENTER:
            if (!client.is_in_game) {
                admitClient(client, reader);
            }
            break;
        case ClientMessage::WISHES:
            if (client.is_in_game) {
                takeWishes(client, reader);
            }
            break;
        case ClientMessage::ASK_WHOLE:
            if (client.is_in_game && !client.needs_whole) {
                LOG_WARNING("net", "{} lost the race and gets it again", addressText(client.link.address()));
                client.needs_whole = true;
            }
            break;
        case ClientMessage::READY:
            if (client.is_in_game) {
                takeReady(client, reader);
            }
            break;
        case ClientMessage::SAY:
            if (client.is_in_game) {
                takeChat(client, reader);
            }
            break;
    }
}

// Mods go out in small pieces, a few at a time, and never faster than the budget allows, so that
// there is room left for the race.
void Host::sendModPieces(double now) {
    const double elapsed = m_last_update < 0 ? 0 : now - m_last_update;
    const double most = m_settings.mod_bytes_per_second * MOD_BURST_SECONDS;
    m_mod_budget = std::min(m_mod_budget + elapsed * m_settings.mod_bytes_per_second, most);
    for (const auto& client : m_clients) {
        // What was sent again counts too. Else a full line, which delays the answers, would be
        // filled even more by everything going out twice.
        if (!client->is_in_game) {
            const std::uint64_t resent = client->link.sent().resent_bytes;
            m_mod_budget -= static_cast<double>(resent - client->resent_bytes_charged);
            client->resent_bytes_charged = resent;
        }
    }
    std::size_t idle = 0;  // clients in a row that needed nothing
    while (m_mod_budget > 0 && idle < m_clients.size()) {
        Client& client = *m_clients[m_next_mod_client++ % m_clients.size()];
        if (client.mods_to_send.empty() || client.is_silent || client.link.backlog() >= MOD_BACKLOG) {
            idle++;
            continue;
        }
        idle = 0;
        constexpr std::size_t MOD_PIECE = MAX_PIECE - 6;  // after the message's kind and the mod's number
        const std::uint32_t index = client.mods_to_send.front();
        const std::string_view packed = m_packed_mods[index];
        const std::string_view piece = packed.substr(client.mod_bytes_sent, MOD_PIECE);
        ByteWriter message = beginMessage(HostMessage::MOD_DATA);
        message.writeVar(index);
        message.writeBytes({reinterpret_cast<const std::uint8_t*>(piece.data()), piece.size()});
        client.link.sendReliable(message);
        m_mod_budget -= static_cast<double>(message.size() + PACKET_OVERHEAD);
        client.mod_bytes_sent += piece.size();
        if (client.mod_bytes_sent >= packed.size()) {
            client.mods_to_send.pop_front();
            client.mod_bytes_sent = 0;
        }
    }
}

void Host::goSilent(Client& client) {
    client.is_silent = true;
    m_is_list_stale = true;
    for (const Player& player : client.players) {
        if (Rider* rider = m_world.riders.find(player.rider)) {
            rider->control = RiderControl::COMPUTER;
        }
    }
}

void Host::watchSilence(double now) {
    for (std::size_t i = m_clients.size(); i-- > 0;) {
        Client& client = *m_clients[i];
        const double silence = now - client.last_heard;
        if (!client.is_silent && silence > TIMEOUT_SECONDS) {
            LOG_INFO("net", "nothing heard from {}", addressText(client.link.address()));
            goSilent(client);
        }
        // Players in this program can't get lost. Perhaps their window is only being dragged.
        const bool is_lost = silence > TIMEOUT_SECONDS + KEEP_RIDER_SECONDS && client.link.address().ip != 0;
        if (is_lost || client.link.backlog() > MAX_BACKLOG) {
            LOG_WARNING("net", "dropped {}", addressText(client.link.address()));
            client.link.sendBye(ByeReason::DROPPED);
            dropClient(client);
        }
    }
}

void Host::dropClient(Client& client) {
    removeRiders(client);
    std::erase_if(m_clients, [&](const auto& other) { return other.get() == &client; });
    m_is_list_stale = true;
}

// --- Players ---

// Of two with the same name, the second one gets a number.
bool Host::isNameTaken(const Player& player) const {
    return std::ranges::any_of(m_clients, [&](const auto& client) {
        return std::ranges::any_of(client->players, [&](const Player& other) { return other.number != player.number && other.wish.name == player.wish.name; });
    });
}

void Host::takeWishes(Client& client, ByteReader& reader) {
    const std::vector<RiderWish> wishes = readWishes(reader, client.players.size());
    if (!reader.isFinished()) {
        return;
    }
    for (std::size_t i = 0; i < wishes.size(); i++) {
        Player& player = client.players[i];
        player.wish = wishes[i];
        if (m_world.content.bikes.find(player.wish.bike) == nullptr) {
            player.wish.bike = m_world.content.bikes[0].id;
        }
        for (int n = 2; isNameTaken(player); n++) {
            player.wish.name = std::format("{} ({})", cleanText(wishes[i].name, MAX_RIDER_NAME - 8), n);
        }
    }
    m_is_list_stale = true;
}

void Host::admitClient(Client& client, ByteReader& reader) {
    const std::uint32_t content = reader.readU32();
    if (reader.isOk() && content != checksumOf(m_world.content)) {
        LOG_WARNING("net", "refused {}: its bikes or tracks are others", addressText(client.link.address()));
        client.link.sendBye(ByeReason::OTHER_CONTENT);
        dropClient(client);
        return;
    }
    takeWishes(client, reader);
    if (!reader.isFinished()) {
        return;
    }
    client.newest_input = m_step;
    client.is_in_game = true;
    client.needs_whole = true;
    returnRiders(client);
    for (Player& player : client.players) {
        LOG_INFO("net", "{} joined", player.wish.name);
        // In a race that is over nobody can join any more.
        if (m_settings.late_players_ride && m_world.riders.find(player.rider) == nullptr && m_world.is_running && m_world.race.phase != RacePhase::OVER) {
            placeRider(player, RiderControl::PLAYER);
        }
    }
}

// The step after this puts him on the grid, or beside the last one who rides.
void Host::placeRider(Player& player, RiderControl control) {
    player.rider = addRider(m_world, player.wish.name, player.wish.bike, control);
    Rider& rider = *m_world.riders.find(player.rider);
    rider.figure = player.wish.figure;
    rider.player = player.number;
    dressPolice(m_world, rider);
}

void Host::removeRiders(Client& client) {
    for (const Player& player : client.players) {
        m_world.riders.remove(player.rider);
    }
}

// The computer rode while they were away.
void Host::returnRiders(Client& client) {
    for (const Player& player : client.players) {
        if (Rider* const rider = m_world.riders.find(player.rider)) {
            rider->control = RiderControl::PLAYER;
        }
    }
}

// --- The lobby ---

void Host::removePlayer(std::uint32_t number) {
    const auto found = std::ranges::find_if(m_clients, [&](const auto& client) { return std::ranges::find(client->players, number, &Player::number) != client->players.end(); });
    if (found == m_clients.end() || isOwn((*found)->link.address())) {
        return;
    }
    // Also whoever has connected from there without having come in yet: nobody sees him, so he could be a way back.
    std::vector<Client*> leaving = {found->get()};
    for (const auto& client : m_clients) {
        const Address address = client->link.address();
        if (client != *found && !client->is_in_game && address.ip == leaving[0]->link.address().ip && !isOwn(address)) {
            leaving.push_back(client.get());
        }
    }
    for (Client* const client : leaving) {
        LOG_INFO("net", "{} was removed", addressText(client->link.address()));
        m_removed.push_back({client->link.address(), client->link.session()});
        client->link.sendBye(ByeReason::REMOVED);
        dropClient(*client);
    }
}

void Host::takeReady(Client& client, ByteReader& reader) {
    const std::size_t player = reader.readU8();
    const bool is_ready = reader.readU8() != 0;
    if (reader.isFinished() && player < client.players.size() && client.players[player].is_ready != is_ready) {
        client.players[player].is_ready = is_ready;
        m_is_list_stale = true;
    }
}

void Host::clearReady() {
    for (const auto& client : m_clients) {
        for (Player& player : client->players) {
            player.is_ready = false;
        }
    }
    m_is_list_stale = true;
}

bool Host::letPick(const RaceSetup& setup) {
    const TrackKind* const track = m_world.content.tracks.find(setup.track);
    if (track == nullptr || !track->path) {
        return false;
    }
    if (m_world.is_running) {  // somebody may still look at the results
        m_world.request = RaceRequest{};
        applyRaceRequest(m_world);
        beginRace();
    }
    showNextRace(setup);
    m_is_picking = true;
    clearReady();
    return true;
}

void Host::stopPicking() {
    if (m_is_picking) {
        m_is_picking = false;
        clearReady();
    }
}

// Nobody waits for a PC that is silent, or that still gets its mods: who comes later than the start watches.
void Host::startIfAllAreReady() {
    if (!m_is_picking) {
        return;
    }
    std::size_t here = 0;
    for (const auto& client : m_clients) {
        if (client->is_in_game && !client->is_silent) {
            here++;
            if (!std::ranges::all_of(client->players, &Player::is_ready)) {
                return;
            }
        }
    }
    if (here > 0) {
        startRace({m_world.track, m_world.rules, m_world.bugs});
    }
}

// Who speaks follows from the connection, so nobody can speak for somebody at another PC.
void Host::takeChat(Client& client, ByteReader& reader) {
    const std::size_t player = reader.readU8();
    std::string text = cleanText(reader.readText(MAX_CLIENT_MESSAGE), MAX_CHAT_BYTES);
    if (!reader.isFinished() || player >= client.players.size() || text.empty() || !client.chat_limit.take(m_now)) {
        return;
    }
    m_chat.push_back({m_next_line++, client.players[player].number, client.players[player].wish.name, std::move(text)});
    if (m_chat.size() > CHAT_LINES_KEPT) {
        m_chat.pop_front();
    }
}

void Host::tellLobby(double now) {
    if (m_is_list_stale && now - m_players_told_at >= PLAYERS_SECONDS) {
        tellPlayers();
        m_is_list_stale = false;
        m_players_told_at = now;
    }
    if (now - m_pings_told_at >= PINGS_SECONDS) {
        tellPings();
        m_pings_told_at = now;
    }
    for (const auto& client : m_clients) {
        if (client->is_in_game && !client->is_silent) {
            tellChat(*client);
        }
    }
}

void Host::tellPlayers() {
    ByteWriter message = beginMessage(HostMessage::PLAYERS);
    message.writeU8(m_is_picking);
    for (const auto& client : m_clients) {
        if (!client->is_in_game) {
            continue;
        }
        message.writeU8(static_cast<std::uint8_t>((isOwn(client->link.address()) ? PC_IS_HOST : 0) | (client->is_silent ? PC_IS_AWAY : 0)));
        message.writeVar(pingOf(client->link));
        message.writeU8(static_cast<std::uint8_t>(client->players.size()));
        for (const Player& player : client->players) {
            message.writeU32(player.number);
            message.writeU8(player.is_ready);
            writeWishes(message, {&player.wish, 1});
        }
    }
    sendToAll(message);
}

void Host::tellPings() {
    ByteWriter message = beginMessage(HostMessage::PINGS);
    for (const auto& client : m_clients) {
        if (client->is_in_game) {
            message.writeU32(client->players[0].number);
            message.writeVar(pingOf(client->link));
        }
    }
    sendToAll(message);
}

// All lines that it hasn't got: the new ones, or those from before it came or while it was silent.
void Host::tellChat(Client& client) {
    for (const ChatLine& line : m_chat) {
        if (line.number > client.chat_told) {
            ByteWriter message = beginMessage(HostMessage::CHAT);
            message.writeU32(line.number);
            message.writeU32(line.player);
            message.writeText(line.name);
            message.writeText(line.text);
            client.link.sendReliable(message);
        }
    }
    client.chat_told = m_next_line - 1;
}

void Host::receiveInput(Client& client, ByteReader& reader) {
    const std::optional<InputPacket> packet = readInputPacket(reader, client.players.size());
    if (!packet || packet->confirmed > m_step) {
        return;
    }
    client.confirmed = std::max(client.confirmed, packet->confirmed);
    if (packet->confirmed < m_rate_step) {
        return;  // it hasn't heard yet that the steps have another length now, and its numbers mean other moments
    }
    // This also counts if the input itself is far too early. The client's clock learns from nothing else, so without it a
    // clock that is wrong would stay wrong. A client who lies here only deceives himself.
    if (packet->newest_step > client.newest_input) {
        client.newest_input = packet->newest_step;
        const auto steps_until = static_cast<float>(static_cast<std::int64_t>(packet->newest_step) - m_step - 1);
        client.input_lead = steps_until + static_cast<float>((m_next_step - m_now) / stepSeconds());
    }
    for (std::uint32_t i = 0; i < packet->steps.size() && i < packet->newest_step; i++) {
        const std::uint32_t step = packet->newest_step - i;
        if (step > m_step + mostStepsAhead(stepSeconds())) {
            continue;
        }
        StepInput& stored = client.inputs[step % INPUT_HISTORY];
        if (stored.step >= step) {
            continue;
        }
        const std::vector<RiderInput>& given = packet->steps[i];
        // Steering that comes too late is useless, but not a button that was just tapped.
        for (std::size_t p = 0; p < given.size() && step <= m_step; p++) {
            Player& player = client.players[p];
            for (int button = 0; button < RIDE_BUTTON_COUNT; button++) {
                const auto which = static_cast<RideButton>(button);
                player.late_buttons.set(which, player.late_buttons.has(which) || (given[p].buttons.has(which) && !player.input.buttons.has(which)));
            }
        }
        stored = {step, given};
    }
}

// --- The race ---

void Host::showNextRace(const RaceSetup& setup) {
    if (m_world.is_running) {
        return;
    }
    m_world.track = setup.track;
    m_world.rules = setup.rules;
    m_world.rules.has_own_randoms = true;
    m_world.bugs = setup.bugs.only(BugScope::IN_RACE);
}

bool Host::startRace(const RaceSetup& setup) {
    const TrackKind* const track = m_world.content.tracks.find(setup.track);
    if (track == nullptr || !track->path) {
        return false;
    }
    m_world.is_running = false;
    showNextRace(setup);
    ::startRace(m_world, setup.track);
    beginRace();
    return true;
}

// After startRace() or the end of a race: the old riders are gone, and everyone here gets a new one.
void Host::beginRace() {
    m_next_step = -1;  // perhaps there are more steps a second now
    m_is_picking = false;
    if (!m_world.is_running) {
        LOG_INFO("net", "no race");
        return;
    }
    for (const auto& client : m_clients) {
        for (Player& player : client->players) {
            player.late_buttons = {};
            player.is_ready = false;  // that was for this race
            if (client->is_in_game) {
                placeRider(player, client->is_silent ? RiderControl::COMPUTER : RiderControl::PLAYER);
            }
        }
    }
    addComputerRiders(m_world);
    m_is_list_stale = true;
    m_is_new_race = true;
    LOG_INFO("net", "a race on {} with {} riders, {} steps a second", m_world.track.text(), m_world.riders.size(), m_world.rules.steps_per_second);
}

// The steps have another length from this one on, so what the clients did ahead of it belongs to other moments.
void Host::forgetInputs() {
    m_rate_step = m_step;
    for (const auto& client : m_clients) {
        client->inputs.assign(INPUT_HISTORY, {});
        client->newest_input = 0;
    }
}

// Finds what the players of this client do in the step that is about to run.
void Host::takeInput(Client& client) {
    const StepInput& given = client.inputs[m_step % INPUT_HISTORY];
    const bool is_here = given.step == m_step;
    m_stats.inputs_missing += !is_here;
    for (std::size_t i = 0; i < client.players.size(); i++) {
        Player& player = client.players[i];
        if (is_here) {
            player.input = given.players[i];
        }  // else he goes on as before
        RiderInput input = player.input;
        for (int button = 0; button < RIDE_BUTTON_COUNT; button++) {
            const auto which = static_cast<RideButton>(button);
            input.buttons.set(which, input.buttons.has(which) || player.late_buttons.has(which));
        }
        player.late_buttons = {};
        if (m_world.riders.find(player.rider) != nullptr) {
            m_inputs[player.rider.index] = input;
        }
    }
}

void Host::collectInputs() {
    m_inputs.assign(m_world.riders.slotCount(), {});
    for (const auto& client : m_clients) {
        if (client->is_in_game && !client->is_silent) {
            takeInput(*client);
        }
    }
    for (const auto [id, rider] : m_world.riders) {
        if (rider.control == RiderControl::COMPUTER) {
            m_inputs[id.index] = {};  // every PC works that out itself
        }
    }
}

void Host::runScripts(std::size_t first_event) {
    if (m_is_new_race) {
        m_is_new_race = false;
        m_zones.startRace();
        m_scripts->onRaceStart(m_world);
    }
    for (std::size_t i = first_event; i < m_events.size(); i++) {
        const RideEvent event = m_events[i];
        // A script may have removed one.
        if (m_world.riders.find(event.rider) == nullptr) {
            continue;
        }
        if (event.kind == RideEventKind::FINISH) {
            m_scripts->onFinish(m_world, event.rider);
        } else if (event.kind == RideEventKind::CRASH && !(event.other == event.rider) && m_world.riders.find(event.other) != nullptr) {
            m_scripts->onHit(m_world, event.other, event.rider);
        } else if (event.kind == RideEventKind::BLOW || event.kind == RideEventKind::BIKE_KICKED || event.kind == RideEventKind::WHEEL_JAMMED) {
            m_scripts->onBlow(m_world, event);
        } else if (event.kind == RideEventKind::PICKED_UP) {
            m_scripts->onPickup(m_world, event);
        }
    }
    for (const ZoneEvent& event : m_zones.step(m_world, m_settings.map->zones)) {
        if (m_world.riders.find(event.rider) != nullptr) {
            m_scripts->onZone(m_world, m_settings.map->zones[event.zone], event);
        }
    }
    m_scripts->onStep(m_world);
}

// Scripts and the console can write anything into the World. What the players' PCs would refuse is
// put right here.
void Host::tidyWorld() {
    const auto is_finite = [](const Vec3f& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
    for (auto [id, rider] : m_world.riders) {
        const Bike& bike = rider.machine;
        if (m_world.content.bikes.find(rider.bike) == nullptr) {
            LOG_WARNING("net", "{} had an unknown bike", rider.name);
            rider.bike = m_world.content.bikes[0].id;
        }
        std::vector<TextId> worn = std::exchange(rider.attachments, {});
        for (const TextId& kind : worn) {
            if (m_world.content.attachments.kinds.find(kind) != nullptr) {
                attach(rider, kind);  // each once, and no more than fit
            }
        }
        rider.name = cleanName(rider.name);
        if (!is_finite(bike.body.pos) || !is_finite(bike.body.vel) || !is_finite(rider.body.body.pos) || !std::isfinite(bike.health)) {
            LOG_WARNING("net", "{} had an endless position, speed or health and joins anew", rider.name);
            Rider fresh;
            fresh.name = rider.name;
            fresh.bike = rider.bike;
            fresh.figure = rider.figure;
            fresh.attachments = rider.attachments;
            fresh.control = rider.control;
            fresh.player = rider.player;
            fresh.info.is_cop = rider.info.is_cop;
            fresh.gang = rider.gang;
            fresh.character = rider.character;
            fresh.first_weapon = rider.first_weapon;
            fresh.first_weapons = rider.first_weapons;
            fresh.machine.racer = id;
            fresh.body.racer = id;
            rider = std::move(fresh);
            std::erase_if(m_world.race.order, [&](const TrackPos& place) { return place.rider == id; });
            for (std::size_t i = 0; i < m_world.race.order.size(); i++) {
                if (Rider* const other = m_world.riders.find(m_world.race.order[i].rider)) {
                    other->order = static_cast<int>(i);
                }
            }
        }
    }
    if (!std::isfinite(m_world.sky.sun_height)) {
        LOG_WARNING("net", "the sun had an endless height");
        m_world.sky.sun_height = Sky{}.sun_height;
    }
    if (!(m_world.sky.day_minutes >= 0 && m_world.sky.day_minutes <= LONGEST_DAY)) {
        LOG_WARNING("net", "a day of {} minutes", m_world.sky.day_minutes);
        m_world.sky.day_minutes = 0;
    }
    if (!(m_world.time_speed >= SLOWEST_TIME && m_world.time_speed <= FASTEST_TIME)) {
        LOG_WARNING("net", "time went by {} times as fast", m_world.time_speed);
        m_world.time_speed = 1;
    }
    for (const auto& [name, member] : WEATHER_PARTS) {
        float& part = m_world.sky.weather.*member;
        if (!(part >= 0 && part <= 1)) {
            LOG_WARNING("net", "the weather's {} was {}, not from 0 to 1", name, part);
            part = part > 1 ? 1.0f : 0.0f;
        }
    }
    for (auto value = m_world.shared_values.begin(); value != m_world.shared_values.end();) {
        const std::string* const text = std::get_if<std::string>(&value->second);
        if (text != nullptr && text->size() > MAX_SHARED_TEXT) {
            LOG_WARNING("net", "{} is too long for a shared value", value->first.text());
            value = m_world.shared_values.erase(value);
        } else {
            ++value;
        }
    }
}

// Sends what is different from the World after the last step. Tells how many parts that are.
std::uint32_t Host::tellChanges() {
    WorldParts now = partsOf(m_world);
    std::uint32_t count = 0;
    const auto tell = [&](const PartKey& key, const Bytes& before, const Bytes& after) {
        ByteWriter message = beginMessage(HostMessage::CHANGE);
        message.writeU32(m_step);
        writePartKey(message, key);
        message.writeBytes(packChange(before, after));
        for (const auto& client : m_clients) {
            if (client->is_in_game && !client->is_silent && !client->needs_whole) {
                client->link.sendReliable(message);
            }
        }
        count++;
    };
    for (const auto& [key, part] : m_told) {
        if (!now.contains(key)) {
            tell(key, part, {});
        }
    }
    for (const auto& [key, part] : now) {
        const auto told = m_told.find(key);
        if (told == m_told.end() || told->second != part) {
            tell(key, told != m_told.end() ? told->second : Bytes{}, part);
        }
    }
    m_told = std::move(now);
    return count;
}

// m_told, right before the step m_step.
void Host::sendWhole(Client& client) {
    client.needs_whole = false;
    client.confirmed = m_step - 1;
    m_stats.whole_worlds++;
    ByteWriter message = beginMessage(HostMessage::WHOLE);
    message.writeU32(m_step - 1);
    message.writeVar(static_cast<std::uint32_t>(m_told.size()));
    writeInputChanges(message, m_inputs, {});
    client.link.sendReliable(message);
    for (const auto& [key, part] : m_told) {
        ByteWriter change = beginMessage(HostMessage::CHANGE);
        change.writeU32(m_step);
        writePartKey(change, key);
        change.writeBytes(packChange({}, part));
        client.link.sendReliable(change);
    }
}

void Host::step(double now) {
    m_step++;
    if (m_world.request) {
        const std::string track = m_world.request->change_to ? m_world.request->change_to->text() : "";
        const TrackKind* const kind = m_world.request->change_to ? m_world.content.tracks.find(*m_world.request->change_to) : nullptr;
        if (m_world.request->change_to && (kind == nullptr || !kind->path)) {
            LOG_WARNING("net", "there is no track {}", track);
            m_world.request.reset();
        } else {
            applyRaceRequest(m_world);
            const double next_step = m_next_step;
            beginRace();
            m_next_step = next_step;
        }
    }
    tidyWorld();
    if (stepSeconds() != m_step_seconds) {
        m_step_seconds = stepSeconds();
        forgetInputs();
    }

    // 1. What has changed since the last step, whoever did it.
    StepNews news;
    news.changes = tellChanges();
    for (const auto& client : m_clients) {
        const bool is_here = client->is_in_game && !client->is_silent;
        if (is_here && (client->needs_whole || m_step - client->confirmed > MOST_STEPS_BEHIND)) {
            sendWhole(*client);
        }
    }
    if (m_step % static_cast<std::uint32_t>(std::lround(CHECK_SECONDS / m_world.rules.stepSeconds())) == 0) {
        news.checksum = checksumOf(m_told);
    }

    // 2. The step itself. The clients do exactly the same: see ClientRace::confirmStep().
    const std::vector<RiderInput> inputs_before = m_inputs;
    collectInputs();
    news.inputs = m_inputs;
    m_packed_steps[m_step % INPUT_HISTORY] = packStep(news, inputs_before);
    if (m_world.is_running) {
        const std::size_t first_event = m_events.size();
        stepRace(m_world, *m_settings.map, m_inputs, m_events);
        m_told = partsOf(m_world);

        // 3. What comes now is told before the next step.
        runScripts(first_event);
    }
    for (const auto& client : m_clients) {
        if (client->is_in_game && !client->is_silent) {
            sendSteps(*client, now);
        }
    }
}

// The newest step, and older ones that may have got lost. Also without a race, to keep the clocks right.
void Host::sendSteps(Client& client, double now) {
    constexpr std::size_t PACKET_ROOM = MAX_PACKET - 40;  // after the packet's own start
    const double resend_after = 0.02 + client.link.roundTrip() * 1.25;
    ByteWriter start;
    start.writeU8(static_cast<std::uint8_t>(BodyKind::STEPS));
    writeStepsStart(start, {m_step, client.newest_input, client.input_lead});
    ByteWriter body = start;
    const auto add = [&](const StepPiece& piece) {
        ByteWriter entry;
        writeStepPiece(entry, piece);
        if (body.size() + entry.size() > PACKET_ROOM) {
            client.link.sendBody(body, now);
            body = start;
        }
        body.writeBytes(entry.bytes());
    };
    for (std::uint32_t step = m_step; step > client.confirmed; step--) {
        SentStep& sent = client.sent[step % INPUT_HISTORY];
        if (sent.step != step) {
            sent = {step, 0, 0};
        }
        if (sent.times >= TIMES_SENT && now - sent.at < resend_after) {
            continue;
        }
        const std::span<const std::uint8_t> packed = m_packed_steps[step % INPUT_HISTORY];
        const auto pieces = static_cast<std::uint32_t>((packed.size() + STEP_PIECE_BYTES - 1) / STEP_PIECE_BYTES);
        if (step != m_step && body.size() + packed.size() + 16 > PACKET_ROOM) {
            break;  // only what fits beside the newest one; the next packet goes on
        }
        for (std::uint32_t i = 0; i < pieces; i++) {
            const std::size_t from = i * STEP_PIECE_BYTES;
            add({step, i, pieces, packed.subspan(from, std::min(STEP_PIECE_BYTES, packed.size() - from))});
        }
        sent.at = now;
        sent.times++;
    }
    client.link.sendBody(body, now);
}

void Host::update(double now) {
    m_events.clear();
    m_now = now;
    // Before the packets are read: how early their input is counts from the next step. If that were still the one from
    // before a stall, or none at all as after startRace(), the clients would believe that they are seconds late, and ride
    // on far ahead of everybody.
    if (m_next_step < 0) {
        m_next_step = now;
    }
    m_next_step = std::max(m_next_step, now - LONGEST_CATCH_UP_SECONDS);
    m_transport->update(now);
    Address from;
    Bytes packet;
    for (int i = 0; i < MAX_PACKETS_PER_UPDATE && m_transport->receive(from, packet); i++) {
        receivePacket(from, packet, now);
    }
    startIfAllAreReady();
    if (m_next_step < 0) {
        m_next_step = now;
    }
    while (m_next_step <= now) {
        m_next_step += stepSeconds();
        step(now);
    }
    sendModPieces(now);
    tellLobby(now);
    for (const auto& client : m_clients) {
        if (!client->is_silent) {
            client->link.flush(now);
        }
    }
    watchSilence(now);
    m_last_update = now;
}
