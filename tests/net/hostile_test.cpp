// Whatever arrives, from strangers, from a player or from a host: nothing crashes, nothing fills the
// memory, and the others race on.
#include "session.hpp"

#include <cstring>

#include <psapi.h>

#include "game/race/race_step.hpp"
#include "net/host.hpp"

namespace {

Random g_random;

std::uint32_t randomNumber() {
    // The original's generator has poor low bits, so they come from a second number.
    const std::uint32_t high = RR_randNext(g_random);
    return (high & 0xFFFF0000) | RR_randNext(g_random) >> 16;
}
std::uint32_t below(std::uint32_t count) {
    return randomNumber() % count;
}
Bytes junk(std::uint32_t longest) {
    Bytes bytes(below(longest));
    for (std::uint8_t& byte : bytes) {
        byte = static_cast<std::uint8_t>(randomNumber() >> 16);
    }
    return bytes;
}
// Small ones name things that exist; the rest is as absurd as it gets.
std::uint32_t oddNumber() {
    constexpr std::uint32_t ODD[] = {0, 1, 0x7F, 0x80, 0xFFFF, 99999, 100000, 0x3FFFFFFF, 0x40000000, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF};
    return below(3) != 0 ? below(12) : ODD[below(std::size(ODD))];
}

bool isPlaying(const Client& client) {
    return client.state() == ClientState::PLAYING;
}

void testStrangers() {
    std::printf("Junk from strangers\n");
    Session session(raceSettings(), GOOD_NETWORK);
    session.joinAll({"Ann", "Bob", "Cy"});
    const auto stranger = session.open(GOOD_NETWORK, 1);
    for (int i = 0; i < 20000; i++) {
        Bytes bytes = junk(1500);
        if (bytes.size() > 5 && i % 2 == 1) {  // half of it begins like ours
            std::memcpy(bytes.data(), &PACKET_MARK, 4);
            bytes[4] = static_cast<std::uint8_t>(below(5));
        }
        stranger->send(session.address(), bytes);
        if (i % 4 == 0) {
            stranger->send(session.client(0).address(), bytes);
        }
        if (i % 20 == 0) {
            session.race(FRAME_SECONDS);
        }
    }
    session.race(5);
    check(session.host().players().size() == 3, "no stranger got in");

    // Asking to connect without ever proving the address must cost the host nothing.
    for (int i = 0; i < 5000; i++) {
        ByteWriter hello = beginPacket(PacketKind::HELLO);
        hello.writeU16(PROTOCOL_VERSION);
        hello.writeU64(randomNumber());
        hello.writeU64(randomNumber());
        hello.writeU64(0);
        hello.writeU8(1);
        stranger->send(session.address(), hello.bytes());
        if (i % 20 == 0) {
            session.race(FRAME_SECONDS);
        }
    }
    check(session.host().players().size() == 3, "nor by asking 5000 times");
    session.checkAgreement();
}

// Somebody who is in the race sends damaged packets, with the right session.
Bytes damagedPacket(Session& session, std::uint64_t link_session, std::uint32_t& next_piece) {
    ByteWriter packet = beginPacket(below(1000) == 0 ? PacketKind::HELLO : PacketKind::DATA);
    packet.writeU64(link_session);
    packet.writeU32(below(40));
    packet.writeVar(below(4));
    const std::uint32_t pieces = below(3);
    packet.writeU8(static_cast<std::uint8_t>(pieces));
    for (std::uint32_t i = 0; i < pieces; i++) {
        Bytes message = junk(24);  // often the right size for some message
        if (!message.empty()) {
            message[0] %= 5;
        }
        packet.writeU32(below(4) == 0 ? randomNumber() : next_piece++);
        packet.writeU16(static_cast<std::uint16_t>(message.size() | (below(4) == 0 ? 0x8000 : 0)));
        packet.writeBytes(message);
    }
    packet.writeU8(static_cast<std::uint8_t>(BodyKind::INPUT));
    packet.writeU32(below(50) == 0 ? oddNumber() : session.host().step() + below(64) - 32);
    packet.writeU32(below(50) == 0 ? oddNumber() : session.host().step() - below(30));
    const std::uint32_t steps = below(12);
    packet.writeU8(static_cast<std::uint8_t>(below(8) == 0 ? below(256) : steps));
    for (std::uint32_t i = steps; i > 0; i--) {
        packet.writeU32(randomNumber());  // one player's input, whatever it is
    }
    Bytes bytes = packet.bytes();
    if (below(4) == 0) {
        bytes.resize(below(static_cast<std::uint32_t>(bytes.size())));
    }
    return bytes;
}

void testBadPlayer() {
    std::printf("Damaged packets from a player\n");
    Session session(raceSettings(), GOOD_NETWORK);
    session.joinAll({"Ann", "Bob", "Cy"});
    session.race(3);
    std::uint32_t next_piece = 1;  // Ann's READY was the first
    int odd_inputs = 0;
    for (int i = 0; i < 100000; i++) {
        const Client& ann = session.client(0);
        session.hostNetwork().inject(ann.address(), damagedPacket(session, ann.link()->session(), next_piece));
        if (i % 50 == 0) {
            session.race(FRAME_SECONDS);
            const Rider* const rider = session.host().world().riders.find(session.client(0).localRiders()[0]);
            odd_inputs += rider != nullptr && rider->buttons_before.has(RideButton::KICK);
        }
    }
    session.race(5);
    check(odd_inputs > 100, "many of them were taken for input");
    check(isPlaying(session.client(1)) && isPlaying(session.client(2)), "after 100000 of them the others are still racing");
    session.clients().erase(session.clients().begin());
    session.checkAgreement();
}

// Somebody who gets in as every player does, has another game's bikes, and sends more in the packet that gets him refused.
void testRefusedPlayer() {
    std::printf("A player who is refused and goes on talking\n");
    Session session(raceSettings(), GOOD_NETWORK);
    session.joinAll({"Ann", "Bob"});
    const auto transport = session.open(GOOD_NETWORK, 6);
    std::unique_ptr<Link> link;
    bool is_out = false;
    const auto sendHello = [&](std::uint64_t answer) {
        ByteWriter hello = beginPacket(PacketKind::HELLO);
        hello.writeU16(PROTOCOL_VERSION);
        hello.writeU64(5);
        hello.writeU64(answer);
        hello.writeU64(0);
        hello.writeU8(1);
        transport->send(session.address(), hello.bytes());
    };
    const auto update = [&] {
        transport->update(session.now());
        Address from;
        Bytes packet;
        while (transport->receive(from, packet)) {
            ByteReader reader(packet);
            PacketKind kind;
            if (!readPacketStart(reader, kind)) {
                continue;
            }
            reader.readU64();
            if (kind == PacketKind::CHALLENGE && !link) {
                const std::uint64_t answer = reader.readU64();
                link = std::make_unique<Link>(*transport, session.address(), answer);
                sendHello(answer);
            }
            is_out |= kind == PacketKind::BYE;
        }
        if (link) {
            link->flush(session.now());
        }
    };
    for (int i = 0; i < 100 && !link; i++) {
        sendHello(0);
        session.race(FRAME_SECONDS);
        update();
    }
    check(link != nullptr, "he gets in");
    if (!link) {
        return;
    }
    for (int i = 0; i < 6; i++) {
        ByteWriter message = beginMessage(ClientMessage::READY);
        message.writeU32(1);  // no game's checksum
        link->sendReliable(message);
    }
    for (int i = 0; i < 30; i++) {
        update();
        session.race(FRAME_SECONDS);
    }
    check(is_out && session.host().players().size() == 2, "who is refused can't say anything more");
    session.checkAgreement();
}

// --- A host that means harm ---

// Answers as a host does until the client is in the race, then lets the test send what it likes.
class HostileHost {
public:
    explicit HostileHost(MemoryNetwork& network) : m_transport(network.open()) {}

    void update(double now) {
        Address from;
        Bytes packet;
        while (m_transport->receive(from, packet)) {
            ByteReader reader(packet);
            PacketKind kind;
            if (!readPacketStart(reader, kind)) {
                continue;
            }
            if (kind == PacketKind::HELLO && !m_link) {
                reader.readU16();
                const std::uint64_t salt = reader.readU64();
                if (reader.readU64() == SESSION) {
                    m_link = std::make_unique<Link>(*m_transport, from, SESSION);
                    continue;
                }
                ByteWriter challenge = beginPacket(PacketKind::CHALLENGE);
                challenge.writeU64(salt);
                challenge.writeU64(SESSION);
                m_transport->send(from, challenge.bytes());
            } else if (kind == PacketKind::DATA && m_link) {
                reader.readU64();
                std::vector<Bytes> messages;
                std::span<const std::uint8_t> body;
                m_link->receive(reader, now, messages, body);
            }
        }
        if (m_link) {
            m_link->flush(now);
        }
    }
    Link* link() { return m_link.get(); }
    Address address() const { return m_transport->address(); }

    void welcome(std::uint32_t mods) {
        ByteWriter message = beginMessage(HostMessage::WELCOME);
        message.writeU64(1);
        message.writeU32(1);  // Ann and Bob
        message.writeU32(2);
        message.writeVar(mods);
        m_link->sendReliable(message);
    }
    void sendMod(const ModInfo& info) {
        ByteWriter message = beginMessage(HostMessage::MOD_ENTRY);
        message.writeText(info.id);
        message.writeU32(info.version);
        message.writeU32(info.size);
        message.writeBytes(info.hash);
        m_link->sendReliable(message);
    }

private:
    static constexpr std::uint64_t SESSION = 77;
    std::unique_ptr<Transport> m_transport;
    std::unique_ptr<Link> m_link;
};

struct HostileSession {
    MemoryNetwork network;
    HostileHost host{network};
    std::unique_ptr<Client> client;
    double now = 0;

    HostileSession() {
        ClientSettings settings = clientSettings({"Ann", "Bob"}, raceSettings());
        settings.sent_mods_folder = "net_test_mods/hostile";
        settings.mods = {};
        client = std::make_unique<Client>(network.open(), host.address(), settings);
        run(5);
    }
    void run(int frames) {
        const RiderInput inputs[2] = {{50, 0, 255, {}}, {-50, 0, 255, {}}};
        for (int i = 0; i < frames; i++) {
            now += 1.0 / 60;
            host.update(now);
            client->update(now, inputs);
        }
    }
};

// Tells of a real race, but of one that no real host would have.
class HostileRace {
public:
    HostileRace() {
        m_world.content = madeUpContent();
        m_world.rules.has_own_randoms = true;
        startRace(m_world, LONG_TRACK);
        for (std::uint32_t i = 0; i < 6; i++) {
            const RiderId id = addRider(m_world, "Rider", SPORT_BIKE, i < 4 ? RiderControl::PLAYER : RiderControl::COMPUTER);
            m_world.riders.find(id)->player = i < 4 ? i + 1 : 0;
        }
        std::vector<RideEvent> events;
        for (std::uint32_t i = below(300); i > 0; i--) {
            stepOnline(m_world, madeUpMap(), {}, events);
        }
    }

    void sendWhole(Link& link) {
        const WorldParts parts = partsOf(m_world);
        ByteWriter message = beginMessage(HostMessage::WHOLE);
        message.writeU32(isRare() ? oddNumber() : m_step);
        message.writeVar(isRare() ? oddNumber() : static_cast<std::uint32_t>(parts.size()));
        writeInputChanges(message, m_inputs, {});
        link.sendReliable(message);
        for (const auto& [key, part] : parts) {
            sendChange(link, m_step + 1, key, {}, part);
        }
    }

    // The next step, and now and then a change before it.
    void step(Link& link, double now) {
        m_step++;
        StepNews news;
        for (const auto& [key, part] : partsOf(m_world)) {
            if (below(40) == 0) {
                sendChange(link, m_step, below(50) == 0 ? oddKey() : key, part, below(50) == 0 ? junk(300) : part);
                news.changes++;
            }
        }
        news.changes = isRare() ? oddNumber() / 2 : news.changes;
        const std::vector<RiderInput> before = m_inputs;
        m_inputs.resize(below(100) == 0 ? below(2000) : 6);
        for (RiderInput& input : m_inputs) {
            input = {static_cast<std::int8_t>(randomNumber()), 0, 255, RideButtons::fromBits(static_cast<std::uint8_t>(randomNumber()))};
        }
        news.inputs = m_inputs;
        // It does the steps itself, so that what it sends fits to what the client has.
        std::vector<RideEvent> events;
        stepOnline(m_world, madeUpMap(), m_inputs, events);
        const Bytes packed = below(200) == 0 ? junk(50) : packStep(news, before);
        ByteWriter body;
        body.writeU8(static_cast<std::uint8_t>(BodyKind::STEPS));
        writeStepsStart(body, {isRare() ? oddNumber() : m_step, below(3) == 0 ? oddNumber() : m_step, static_cast<float>(below(9)) - 4});
        m_sent.push_back({m_step, packed});
        for (std::size_t i = m_sent.size(); i-- > 0 && m_sent.size() - i < 12;) {
            const auto& [step, bytes] = m_sent[i];
            if (body.size() + bytes.size() > 600) {
                break;
            }
            writeStepPiece(body, {step, 0, 1, bytes});
            if (isRare()) {
                writeStepPiece(body, {step + below(4), oddNumber(), oddNumber(), bytes});
                break;
            }
        }
        body.writeBytes(junk(8));
        link.sendBody(body, now);
    }

private:
    static bool isRare() { return below(400) == 0; }
    static PartKey oddKey() {
        return {static_cast<PartKind>(below(4)), below(4) == 0 ? oddNumber() % MAX_RIDER_SLOT : below(12), SPORT_BIKE};
    }
    void sendChange(Link& link, std::uint32_t before_step, const PartKey& key, const Bytes& before, Bytes part) {
        // Bytes in the middle of a value that is right otherwise: many of those are taken.
        for (std::uint32_t i = below(8) == 0 ? 1 + below(3) : 0; i > 0 && !part.empty(); i--) {
            const std::uint32_t at = below(static_cast<std::uint32_t>(part.size()));
            part[at] = static_cast<std::uint8_t>(below(2) == 0 ? randomNumber() : 0xFF);
        }
        World damaged = m_world;
        if (setPart(damaged, key, part) && isWhole(damaged, madeUpMap()) && damaged.is_running) {
            m_world = std::move(damaged);
        }
        ByteWriter message = beginMessage(HostMessage::CHANGE);
        message.writeU32(before_step + (key.kind != PartKind::RACE && below(100) == 0 ? below(400) : 0));
        writePartKey(message, key);
        Bytes change = packChange(before, part);
        if (isRare() && !change.empty()) {
            change[below(static_cast<std::uint32_t>(change.size()))] ^= 0x55;
        }
        message.writeBytes(change);
        link.sendReliable(message);
    }

    World m_world;
    std::uint32_t m_step = 1000;
    std::vector<RiderInput> m_inputs;
    std::vector<std::pair<std::uint32_t, Bytes>> m_sent;
};

void testHostileRace() {
    std::printf("A host that sends nonsense during the race\n");
    constexpr int HOSTS = 500;
    int played = 0, ended = 0;
    std::uint64_t whole = 0, confirmed = 0, refused = 0;
    for (int i = 0; i < HOSTS; i++) {
        HostileSession session;
        session.host.welcome(0);
        session.run(3);
        played += isPlaying(*session.client);
        Link& link = *session.host.link();
        HostileRace race;
        for (int step = 0; step < 300 && isPlaying(*session.client); step++) {
            const ClientRace& seen = session.client->race();
            if (!seen.hasWorld() && step % 10 == 0) {
                race.sendWhole(link);
            }
            race.step(link, session.now);
            session.run(2);
            if (below(200) == 0) {
                link.sendReliable([] {
                    ByteWriter players = beginMessage(HostMessage::PLAYERS);
                    players.writeBytes(junk(200));
                    return players;
                }());
            }
        }
        const ClientStats& stats = session.client->race().stats();
        whole += stats.whole_worlds;
        confirmed += stats.steps_confirmed;
        refused += stats.disagreements;
        ended += session.client->state() == ClientState::ENDED;
    }
    check(played == HOSTS && confirmed > HOSTS * 10, std::format("the client survived {} such hosts: {} Worlds and {} steps taken, {} refused", HOSTS, whole, confirmed, refused));
    check(ended > HOSTS / 2, std::format("and left {} of them by itself", ended));
}

void testHostileMods() {
    std::printf("A host that sends nonsense about mods\n");
    ModInfo huge{"huge", 1, ModKind::GAMEPLAY, UINT32_MAX, {}};
    ModInfo large{"large", 1, ModKind::GAMEPLAY, MAX_SENT_MOD_BYTES, {}};
    ModInfo unsafe{"../evil", 1, ModKind::GAMEPLAY, 100, {}};
    ModInfo empty{"empty", 1, ModKind::GAMEPLAY, 0, {}};
    const auto endedWith = [](std::uint32_t count, const std::vector<ModInfo>& mods, const char* key) {
        HostileSession session;
        session.host.welcome(count);
        for (const ModInfo& info : mods) {
            session.host.sendMod(info);
        }
        session.run(20);
        return session.client->state() == ClientState::ENDED && session.client->endReason().key == key;
    };
    check(endedWith(UINT32_MAX, {}, END_BAD_HOST), "4 billion mods");
    check(endedWith(1, {huge}, END_MOD_TOO_LARGE) && endedWith(1, {empty}, END_MOD_TOO_LARGE), "a mod of 4 GB, and of nothing");
    check(endedWith(1, {unsafe}, END_BAD_HOST), "a name that is a path");
    check(endedWith(2, {large, large}, END_BAD_HOST), "the same mod twice");
    check(endedWith(1, {large, huge}, END_BAD_HOST), "more mods than announced");
    std::vector<ModInfo> many(20, large);
    for (std::size_t i = 0; i < many.size(); i++) {
        many[i].id += std::to_string(i);
    }
    check(endedWith(20, many, END_MOD_TOO_LARGE), "640 MB in all");

    HostileSession session;
    session.host.welcome(1);
    ModInfo tiny{"tiny", 1, ModKind::GAMEPLAY, 100, {}};
    session.host.sendMod(tiny);
    session.run(5);
    session.client->answerMods(true);
    ByteWriter data = beginMessage(HostMessage::MOD_DATA);
    data.writeVar(0);
    data.writeBytes(Bytes(101));
    session.host.link()->sendReliable(data);
    session.run(5);
    check(session.client->endReason().key == END_BAD_HOST, "more of a mod than announced");

    HostileSession pushy;
    pushy.host.welcome(1);
    pushy.host.sendMod(tiny);
    pushy.host.link()->sendReliable(data);
    pushy.run(5);
    check(pushy.client->endReason().key == END_BAD_HOST, "a mod that the player hasn't agreed to");
}

// The most that the limits let a host store in our memory.
void testHostileMemory() {
    std::printf("A host that wants all the memory\n");
    {
        HostileSession session;
        session.host.welcome(0);
        session.run(3);
        Link& link = *session.host.link();
        // One rider in the highest place, and a million changes that never belong to a step.
        World world;
        world.content = madeUpContent();
        startRace(world, LONG_TRACK);
        Rider rider;
        rider.bike = SPORT_BIKE;
        const RiderId id = {MAX_RIDER_SLOT - 1, 1};
        rider.machine.racer = rider.body.racer = id;
        world.riders.put(id, rider);
        const WorldParts parts = partsOf(world);
        ByteWriter message = beginMessage(HostMessage::WHOLE);
        message.writeU32(1);
        message.writeVar(static_cast<std::uint32_t>(parts.size()));
        message.writeVar(0);
        link.sendReliable(message);
        for (const auto& [key, part] : parts) {
            ByteWriter change = beginMessage(HostMessage::CHANGE);
            change.writeU32(2);
            writePartKey(change, key);
            change.writeBytes(packChange({}, part));
            link.sendReliable(change);
        }
        session.run(30);
        check(isPlaying(*session.client) && session.client->world().riders.size() == 1, "a rider in the highest place is fine");
        ByteWriter change = beginMessage(HostMessage::CHANGE);
        change.writeU32(3);
        change.writeU8(static_cast<std::uint8_t>(PartKind::RIDER));
        change.writeVar(MAX_RIDER_SLOT);
        link.sendReliable(change);
        session.run(5);
        check(session.client->endReason().key == END_BAD_HOST, "one place higher isn't");
    }
    HostileSession session;
    session.host.welcome(0);
    session.run(3);
    Link& link = *session.host.link();
    HostileRace race;
    race.sendWhole(link);
    ByteWriter change = beginMessage(HostMessage::CHANGE);
    change.writeU32(1000000);
    writePartKey(change, {PartKind::OBJECTS});
    change.writeBytes(Bytes(1000, 1));
    for (int i = 0; i < 20000; i++) {
        link.sendReliable(change);
        if (i % 100 == 0) {
            session.run(1);
        }
    }

    PROCESS_MEMORY_COUNTERS memory{};
    GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory));
    const std::size_t megabytes = memory.PeakWorkingSetSize / 1024 / 1024;
#if defined(__has_feature) && __has_feature(address_sanitizer)
    constexpr std::size_t MOST_MEGABYTES = 2000;  // the memory check keeps what was freed for a while
#else
    constexpr std::size_t MOST_MEGABYTES = 1000;
#endif
    check(megabytes < MOST_MEGABYTES, std::format("this program never took more than {} MB", megabytes));
}

}  // namespace

int main(int count, char** arguments) {
    startTests(count, arguments);
    g_random.seed = 77 + g_seed;
    testStrangers();
    testBadPlayer();
    testRefusedPlayer();
    testHostileRace();
    testHostileMods();
    testHostileMemory();
    return finishTest("hostile_test");
}
