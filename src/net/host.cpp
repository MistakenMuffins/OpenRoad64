#include "net/host.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <random>

#include "game/stand_in_ride.hpp"

namespace {

constexpr float ATTACK_SLACK = 0.4f;             // metres of doubt that go the attacker's way
constexpr double KEEP_RIDER_SECONDS = 30;        // for players who lost the connection
constexpr int MAX_STEPS_PER_UPDATE = 15;         // after a long stall the race loses time instead of racing to catch up
constexpr int MAX_PACKETS_PER_UPDATE = 10000;    // so a flood can't stop the race
constexpr std::size_t MAX_BACKLOG = 20000;       // pieces of messages that one client may leave unanswered
constexpr std::size_t MOD_BACKLOG = 128;         // pieces of mods under way to one client
constexpr double MOD_BURST_SECONDS = 0.05;       // how much unused budget is saved up
constexpr std::uint32_t LATE_ARRIVAL_STEPS = 5 * STEPS_PER_SECOND;
constexpr float NEAR_DISTANCE = 40;              // metres; riders this close are sent every time

std::uint64_t randomU64() {
    std::random_device device;
    return static_cast<std::uint64_t>(device()) << 32 | device();
}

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
    host->m_scripts = host->m_settings.make_scripts();
    if (!host->m_scripts->load(mods, host->m_world, error)) {
        return fail(END_MOD_FAILED, error);
    }
    if (host->m_world.content.bikes.size() == 0) {
        return fail(END_MODS_DONT_FIT, "no bikes");
    }
    if (!host->m_settings.track.empty() && !startRace(host->m_world, host->m_settings.track)) {
        return fail(END_NO_TRACK, host->m_settings.track.text());
    }
    host->beginRace();
    LOG_INFO("net", "hosting at {} with {} gameplay mods", addressText(host->address()), host->m_mods.size());
    return host;
}

Host::Host(std::unique_ptr<Transport> transport, HostSettings settings)
    : m_transport(std::move(transport)), m_settings(std::move(settings)) {
    m_world.random.seed = m_settings.seed;
    m_secret[0] = randomU64();
    m_secret[1] = randomU64();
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
            result.push_back({player.name, player.rider, client->link.roundTrip(), client->is_silent});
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
        if (client->is_ready && !client->is_silent) {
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
    const std::uint64_t session = reader.readU64();
    Client* client = findClient(from, session);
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
        sendWholeRace(*client);
    }
    for (const Bytes& message : messages) {
        receiveMessage(*client, message);
    }
    ByteReader body_reader(body);
    if (client->is_ready && static_cast<BodyKind>(body_reader.readU8()) == BodyKind::INPUT) {
        receiveInput(*client, body_reader);
    }
}

void Host::receiveHello(Address from, ByteReader& reader, double now) {
    const std::uint16_t version = reader.readU16();
    const std::uint64_t salt = reader.readU64();
    const std::uint64_t claimed_session = reader.readU64();
    const std::uint64_t rejoin_key = reader.readU64();
    if (!reader.isOk()) {
        return;
    }
    const auto refuse = [&](RefusedReason reason) {
        ByteWriter packet = beginPacket(PacketKind::REFUSED);
        packet.writeU64(salt);
        packet.writeU8(static_cast<std::uint8_t>(reason));
        m_transport->send(from, packet.bytes());
    };
    if (version != PROTOCOL_VERSION) {
        // Only for developers: a stranger could fill the player's log with these.
        LOG_DEBUG("net", "refused {}: it has version {}", addressText(from), version);
        refuse(RefusedReason::OTHER_VERSION);  // what follows may look different there
        return;
    }
    const std::size_t player_count = reader.readU8();
    if (!reader.isFinished() || player_count == 0 || player_count > MAX_LOCAL_PLAYERS) {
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

    auto client = std::make_unique<Client>(Link(*m_transport, from, session));
    const auto old = std::find_if(m_clients.begin(), m_clients.end(), [&](const auto& other) {
        return rejoin_key != 0 && other->rejoin_key == rejoin_key;
    });
    std::size_t others = 0;
    for (const auto& other : m_clients) {
        others += old != m_clients.end() && other == *old ? 0 : other->players.size();
    }
    if (others + player_count > m_settings.max_players) {
        LOG_INFO("net", "refused {}: full", addressText(from));
        refuse(RefusedReason::FULL);
        return;
    }
    if (old != m_clients.end()) {
        // The same players again, perhaps before we noticed that the old connection was dead.
        goSilent(**old);
        client->players = std::move((*old)->players);
        m_clients.erase(old);
        for (std::size_t i = player_count; i < client->players.size(); i++) {
            m_world.riders.remove(client->players[i].rider);
        }
    }
    client->players.resize(player_count);
    client->last_heard = now;
    client->rejoin_key = randomU64() | 1;  // 0 means "never been here"
    client->mods_requested.resize(m_mods.size());

    ByteWriter welcome = beginMessage(HostMessage::WELCOME);
    welcome.writeU64(client->rejoin_key);
    welcome.writeVar(static_cast<std::uint32_t>(m_mods.size()));
    client->link.sendReliable(welcome);
    for (const ModInfo& info : m_mods) {
        ByteWriter entry = beginMessage(HostMessage::MOD_ENTRY);
        entry.writeText(info.id);
        entry.writeU32(info.version);
        entry.writeU32(info.size);
        entry.writeBytes(info.hash);
        client->link.sendReliable(entry);
    }
    m_clients.push_back(std::move(client));
    LOG_INFO("net", "{} connected with {} players", addressText(from), player_count);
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
        case ClientMessage::READY:
            if (!client.is_ready) {
                readyClient(client, reader);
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
        if (!client->is_ready) {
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
}

// --- Players ---

void Host::readyClient(Client& client, ByteReader& reader) {
    const std::size_t count = reader.readU8();
    if (count != client.players.size()) {
        return;
    }
    std::vector<RiderWish> wishes(count);
    for (RiderWish& wish : wishes) {
        wish.name = cleanName(reader.readText(MAX_RIDER_NAME));
        wish.bike = TextId::parse(reader.readText(2 * MAX_NAME_LENGTH + 1)).value_or(TextId());
    }
    if (!reader.isFinished()) {
        return;
    }
    for (std::size_t i = 0; i < count; i++) {
        Player& player = client.players[i];
        player.name = wishes[i].name;
        player.bike = wishes[i].bike;
        if (Rider* rider = m_world.riders.find(player.rider)) {
            rider->control = RiderControl::PLAYER;  // the computer rode while the player was away
        } else if (m_world.is_running) {
            placeRider(player, RiderControl::PLAYER);
            if (m_world.step > LATE_ARRIVAL_STEPS) {
                placeLateRider(m_world, player.rider);
            }
        }
        LOG_INFO("net", "{} joined", player.name);
    }
    client.newest_input = m_step;
    client.is_ready = true;
    sendWholeRace(client);
}

void Host::placeRider(Player& player, RiderControl control) {
    if (m_world.content.bikes.find(player.bike) == nullptr) {
        player.bike = m_world.content.bikes[0].id;
    }
    player.rider = addRider(m_world, player.name, player.bike, control);
}

void Host::removeRiders(Client& client) {
    for (const Player& player : client.players) {
        m_world.riders.remove(player.rider);
    }
}

void Host::sendYourRiders(Client& client) {
    ByteWriter message = beginMessage(HostMessage::YOUR_RIDERS);
    for (const Player& player : client.players) {
        writeRiderId(message, player.rider);
    }
    client.link.sendReliable(message);
}

// For somebody new, and for somebody who has missed a part.
void Host::sendWholeRace(Client& client) {
    if (!client.is_ready) {
        return;
    }
    for (const Player& player : client.players) {
        if (Rider* rider = m_world.riders.find(player.rider)) {
            rider->control = RiderControl::PLAYER;
        }
    }
    m_teller.tellEverything([&](const ByteWriter& message) { client.link.sendReliable(message); });
    // What changed just now, such as the new riders, goes to everyone.
    m_teller.tellChanges(m_world, m_step, [this](const ByteWriter& message) { sendToAll(message); });
    sendYourRiders(client);
}

// Newest step first; see writeInputs().
void Host::receiveInput(Client& client, ByteReader& reader) {
    const std::uint32_t newest = reader.readU32();
    const std::uint32_t count = reader.readU8();
    const std::size_t players = reader.readU8();
    // No honest client is a second off.
    if (!reader.isOk() || players != client.players.size() || newest > m_step + STEP_HISTORY / 2 ||
        newest + STEP_HISTORY / 2 < m_step) {
        return;
    }
    if (newest > client.newest_input) {
        client.newest_input = newest;
        client.input_lead = static_cast<std::int16_t>(static_cast<std::int32_t>(newest - m_step));
    }
    for (std::uint32_t i = 0; i < count && i < newest; i++) {
        StepInput given;
        given.step = newest - i;
        given.players.resize(players);
        for (SeenInput& seen : given.players) {
            seen.input.steer = static_cast<std::int8_t>(reader.readU8());
            seen.input.drive = static_cast<std::int8_t>(reader.readU8());
            seen.input.attack = (reader.readU8() & 1) != 0;
            if (seen.input.attack) {
                seen.looked_back = std::min(static_cast<float>(reader.readU16()) / VIEW_UNITS,
                                            static_cast<float>(MAX_REWIND));
                seen.input.target = readRiderId(reader);
            }
        }
        if (!reader.isOk() || given.step + STEP_HISTORY / 2 < m_step) {
            return;
        }
        StepInput& stored = client.inputs[given.step % STEP_HISTORY];
        if (stored.step == given.step) {
            continue;
        }
        // Steering that comes too late is useless, but a lost attack is a button that didn't work.
        for (std::size_t p = 0; p < players && given.step <= m_step; p++) {
            if (given.players[p].input.attack) {
                client.players[p].late_attack = given.players[p];
                client.players[p].late_step = given.step;
            }
        }
        stored = std::move(given);
    }
}

// --- The race ---

// After startRace() or the end of a race: the old riders are gone, and everyone here gets a new one.
void Host::beginRace() {
    const auto to_all = [this](const ByteWriter& message) { sendToAll(message); };
    m_teller.tellRace(m_world, m_step, to_all);
    if (m_world.is_running) {
        for (const auto& client : m_clients) {
            for (Player& player : client->players) {
                player.late_attack.reset();
                if (client->is_ready) {
                    placeRider(player, client->is_silent ? RiderControl::COMPUTER : RiderControl::PLAYER);
                }
            }
        }
        for (const RiderWish& wish : m_settings.computer_riders) {
            const bool is_known = m_world.content.bikes.find(wish.bike) != nullptr;
            addRider(m_world, wish.name, is_known ? wish.bike : m_world.content.bikes[0].id, RiderControl::COMPUTER);
        }
        LOG_INFO("net", "race {} on {} with {} riders", m_teller.race(), m_world.track.text(), m_world.riders.size());
        m_scripts->onRaceStart(m_world);
    } else {
        LOG_INFO("net", "no race");
    }
    tidyWorld();
    rememberStep();
    m_teller.tellChanges(m_world, m_step, to_all);
    for (const auto& client : m_clients) {
        if (client->is_ready && !client->is_silent) {
            sendYourRiders(*client);
        }
    }
}

Host::Player* Host::playerOf(RiderId rider) {
    for (const auto& client : m_clients) {
        for (Player& player : client->players) {
            if (rider && player.rider == rider) {
                return &player;
            }
        }
    }
    return nullptr;
}

// Two players on one connection, who see each other without any delay.
bool Host::isAtSamePc(RiderId a, RiderId b) const {
    return std::any_of(m_clients.begin(), m_clients.end(), [&](const auto& client) {
        const auto has = [&](RiderId id) {
            const Rider* rider = m_world.riders.find(id);
            return rider != nullptr && rider->control == RiderControl::PLAYER &&
                   std::any_of(client->players.begin(), client->players.end(),
                               [&](const Player& player) { return player.rider == id; });
        };
        return has(a) && has(b);
    });
}

// Finds what the players of this client do in the step that is about to run.
void Host::takeInput(Client& client) {
    const StepInput& given = client.inputs[m_step % STEP_HISTORY];
    const bool is_here = given.step == m_step;
    m_stats.inputs_missing += !is_here;
    for (std::size_t i = 0; i < client.players.size(); i++) {
        Player& player = client.players[i];
        player.input_step = m_step;
        if (is_here) {
            player.input = given.players[i];
        } else {
            player.input.input.attack = false;  // steers on as before
        }
        if (player.late_attack && !player.input.input.attack) {
            player.input.input.attack = true;
            player.input.input.target = player.late_attack->input.target;
            player.input.looked_back = player.late_attack->looked_back;
            player.input_step = player.late_step;  // judged as of when it was begun
            player.late_attack.reset();
        }
        m_stats.attacks += player.input.input.attack;
    }
}

void Host::runRace() {
    std::vector<RiderInput> inputs(m_world.riders.slotCount());
    for (const auto& client : m_clients) {
        if (!client->is_ready || client->is_silent) {
            continue;
        }
        takeInput(*client);
        for (const Player& player : client->players) {
            if (m_world.riders.find(player.rider) != nullptr) {
                inputs[player.rider.index] = player.input.input;
            }
        }
    }
    for (auto [id, rider] : m_world.riders) {
        if (rider.control == RiderControl::COMPUTER) {
            inputs[id.index] = computerInput(m_world, id);
        }
    }

    std::vector<RiderId> attackers = stepRiders(m_world, inputs);
    allowTrades(attackers, inputs);
    if (!attackers.empty()) {
        rememberStep();  // attacks are judged by the past, and this step is part of it now
        for (const RiderId attacker : attackers) {
            const Rider* rider = m_world.riders.find(attacker);
            const bool is_player = rider != nullptr && rider->control == RiderControl::PLAYER;
            judgeAttack(attacker, inputs[attacker.index], is_player ? playerOf(attacker) : nullptr);
        }
    }

    std::vector<RiderId> finished;
    for (auto [id, rider] : m_world.riders) {
        if (rider.finish_step == m_world.step) {
            finished.push_back(id);
        }
    }
    for (const RiderId id : finished) {
        if (m_world.riders.find(id) != nullptr) {  // the script may have removed one
            m_scripts->onFinish(m_world, id);
        }
    }
    m_scripts->onStep(m_world);
}

// A hit stops the victim's attacks, but the victim learns of it late. An attack begun before that
// counts: both land, instead of a swing on the screen that never happened.
void Host::allowTrades(std::vector<RiderId>& attackers, std::span<const RiderInput> inputs) {
    for (const auto& client : m_clients) {
        for (const Player& player : client->players) {
            Rider* rider = m_world.riders.find(player.rider);
            if (!client->is_ready || client->is_silent || rider == nullptr ||
                rider->control != RiderControl::PLAYER || !inputs[player.rider.index].attack ||
                std::find(attackers.begin(), attackers.end(), player.rider) != attackers.end()) {
                continue;
            }
            const float seen_step = static_cast<float>(player.input_step) - player.input.looked_back;
            if (rider->motion.stun > 0 && static_cast<float>(player.last_hit_step) > seen_step) {
                startAttack(rider->motion);
                attackers.push_back(player.rider);
                m_stats.attacks_traded++;
            } else {
                m_stats.attacks_refused++;
            }
        }
    }
}

// Rebuilds what the attacker had on the screen when the button went down, and judges by that.
// `player` is null for computer riders, who see the present.
void Host::judgeAttack(RiderId attacker, const RiderInput& input, const Player* player) {
    const Rider* attacking = m_world.riders.find(attacker);
    const Rider* victim = m_world.riders.find(input.target);
    if (attacking == nullptr || victim == nullptr || input.target == attacker) {
        return;
    }
    std::optional<RiderMotion> from = attacking->motion;
    std::optional<RiderMotion> target = victim->motion;
    if (player != nullptr) {
        const auto then = static_cast<float>(player->input_step);
        const float looked_back = isAtSamePc(attacker, input.target) ? 0 : player->input.looked_back;
        from = pastMotion(attacker, then);
        target = pastMotion(input.target, then - looked_back);
        if (target) {
            target = moveAhead(*target, looked_back);
        }
    }
    if (!from || !target || !canReach(*from, *target, player != nullptr ? ATTACK_SLACK : 0)) {
        return;
    }

    landAttack(m_world, attacker, input.target);
    const Hit hit = {++m_hit_count, m_world.step, attacker, input.target};
    m_hits.push_back(hit);
    m_stats.attacks_landed += player != nullptr;
    if (Player* hit_player = playerOf(input.target)) {
        hit_player->last_hit_step = m_step;
    }
    ByteWriter message = beginMessage(HostMessage::HIT);
    message.writeU32(hit.number);
    message.writeU32(hit.step);
    writeRiderId(message, hit.attacker);
    writeRiderId(message, hit.victim);
    sendToAll(message);
    m_scripts->onHit(m_world, attacker, input.target);
}

// Scripts and the console can write anything into the World. What the players' PCs would refuse is
// put right here.
void Host::tidyWorld() {
    for (auto [id, rider] : m_world.riders) {
        if (!isFiniteMotion(rider.motion)) {
            LOG_WARNING("net", "{} had an endless position or speed", rider.name);
            rider.motion = pastMotion(id, static_cast<float>(m_step - 1)).value_or(RiderMotion{});
        }
        if (!std::isfinite(rider.health)) {
            LOG_WARNING("net", "{} had an endless health", rider.name);
            rider.health = 100;
        }
        if (m_world.content.bikes.find(rider.bike) == nullptr) {
            LOG_WARNING("net", "{} had an unknown bike", rider.name);
            rider.bike = m_world.content.bikes[0].id;
        }
        rider.name = cleanName(rider.name);
    }
    if (!std::isfinite(m_world.sky.sun_height)) {
        LOG_WARNING("net", "the sun had an endless height");
        m_world.sky.sun_height = Sky{}.sun_height;
    }
}

void Host::rememberStep() {
    PastStep& past = m_past[m_step % STEP_HISTORY];
    past.step = m_step;
    past.riders.assign(m_world.riders.slotCount(), {});
    for (auto [id, rider] : m_world.riders) {
        past.riders[id.index] = {id.generation, rider.motion};
    }
}

std::optional<RiderMotion> Host::pastMotion(RiderId id, float step) const {
    const float whole = std::max(0.0f, std::floor(step));
    const float part = std::max(0.0f, step - whole);
    const auto before = static_cast<std::uint32_t>(whole);
    const auto motionAt = [&](std::uint32_t wanted) -> const RiderMotion* {
        const PastStep& past = m_past[wanted % STEP_HISTORY];
        const bool is_known = id && past.step == wanted && id.index < past.riders.size() &&
                              past.riders[id.index].generation == id.generation;
        return is_known ? &past.riders[id.index].motion : nullptr;
    };
    const RiderMotion* first = motionAt(before);
    const RiderMotion* second = part > 0 ? motionAt(before + 1) : first;
    if (first == nullptr || second == nullptr) {
        return std::nullopt;
    }
    return blendMotion(*first, *second, part);
}

void Host::step(double now) {
    m_step++;
    if (m_world.is_running) {
        runRace();
    }
    if (m_world.request) {
        const std::string track = m_world.request->change_to ? m_world.request->change_to->text() : "";
        if (applyRaceRequest(m_world)) {
            beginRace();
        } else {
            LOG_WARNING("net", "there is no track {}", track);
        }
    }
    tidyWorld();
    rememberStep();
    m_teller.tellChanges(m_world, m_step, [this](const ByteWriter& message) { sendToAll(message); });

    if (m_step % SNAPSHOT_STEPS == 0) {
        for (const auto& client : m_clients) {
            if (client->is_ready && !client->is_silent) {
                sendSnapshot(*client, now);
            }
        }
    }
}

// Riders near this client's own go in every snapshot; the rest take turns in the room that is left.
// Also sent without a race, to keep the clocks right.
void Host::sendSnapshot(Client& client, double now) {
    constexpr std::size_t PACKET_ROOM = MAX_PACKET - 40;  // after the packet's own start
    SnapshotStart start{m_step, m_teller.race(), 0, 1, client.newest_input, client.input_lead, {}};
    std::vector<Vec3f> own_places;
    for (const Player& player : client.players) {
        const Rider* rider = m_world.riders.find(player.rider);
        start.own.push_back(rider != nullptr ? SnapshotStart::OwnRider{rider->motion, rider->place}
                                             : SnapshotStart::OwnRider{});
        if (rider != nullptr) {
            own_places.push_back(rider->motion.position);
        }
    }

    client.urgency.resize(m_world.riders.slotCount(), 0.0f);
    std::vector<RiderId> order;
    for (auto [id, rider] : m_world.riders) {
        const bool is_own = std::any_of(client.players.begin(), client.players.end(),
                                        [&](const Player& player) { return player.rider == id; });
        if (is_own && rider.control == RiderControl::PLAYER) {
            continue;
        }
        float distance = own_places.empty() ? NEAR_DISTANCE : INFINITY;
        for (const Vec3f& own : own_places) {
            const Vec3f& place = rider.motion.position;
            distance = std::min(distance, std::hypot(place.x - own.x, place.y - own.y, place.z - own.z));
        }
        client.urgency[id.index] += distance < NEAR_DISTANCE ? 10.0f : std::max(0.05f, NEAR_DISTANCE / distance);
        order.push_back(id);
    }
    std::stable_sort(order.begin(), order.end(), [&](RiderId a, RiderId b) {
        return client.urgency[a.index] > client.urgency[b.index];
    });

    ByteWriter start_size;
    writeSnapshotStart(start_size, start);
    const std::size_t room = PACKET_ROOM - start_size.size();
    std::vector<ByteWriter> parts(1);
    for (const RiderId id : order) {
        const Rider& rider = *m_world.riders.find(id);
        ByteWriter entry;
        writeSnapshotRider(entry, {id, rider.motion, rider.place});
        if (parts.back().size() + entry.size() > room) {
            if (parts.size() >= m_settings.snapshot_packets) {
                break;
            }
            parts.emplace_back();
        }
        parts.back().writeBytes(entry.bytes());
        client.urgency[id.index] = 0;
    }
    start.parts = static_cast<std::uint8_t>(parts.size());
    for (const ByteWriter& part : parts) {
        ByteWriter body;
        body.writeU8(static_cast<std::uint8_t>(BodyKind::SNAPSHOT));
        writeSnapshotStart(body, start);
        body.writeBytes(part.bytes());
        client.link.sendBody(body, now);
        start.part++;
    }
}

void Host::update(double now) {
    m_hits.clear();
    m_transport->update(now);
    Address from;
    Bytes packet;
    for (int i = 0; i < MAX_PACKETS_PER_UPDATE && m_transport->receive(from, packet); i++) {
        receivePacket(from, packet, now);
    }
    if (m_next_step < 0) {
        m_next_step = now;
    }
    for (int i = 0; i < MAX_STEPS_PER_UPDATE && m_next_step <= now; i++) {
        step(now);
        m_next_step += 1.0 / STEPS_PER_SECOND;
    }
    m_next_step = std::max(m_next_step, now);
    sendModPieces(now);
    for (const auto& client : m_clients) {
        if (!client->is_silent) {
            client->link.flush(now);
        }
    }
    watchSilence(now);
    m_last_update = now;
}
