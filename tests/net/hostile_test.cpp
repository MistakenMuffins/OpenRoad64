// Whatever arrives, from strangers, from a player or from a host: nothing crashes, nothing fills the
// memory, and the others race on.
#include "session.hpp"

#include <cstring>
#include <limits>

#include <psapi.h>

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
float oddFloat() {
    constexpr float INF = std::numeric_limits<float>::infinity();
    constexpr float ODD[] = {0, -1, 1, 1e38f, -1e38f, 1e-40f, INF, -INF, std::numeric_limits<float>::quiet_NaN()};
    return below(2) != 0 ? static_cast<float>(below(2000)) - 1000 : ODD[below(std::size(ODD))];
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
    session.stop();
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
            message[0] %= 3;
        }
        packet.writeU32(below(4) == 0 ? randomNumber() : next_piece++);
        packet.writeU16(static_cast<std::uint16_t>(message.size() | (below(4) == 0 ? 0x8000 : 0)));
        packet.writeBytes(message);
    }
    packet.writeU8(static_cast<std::uint8_t>(BodyKind::INPUT));
    packet.writeU32(below(50) == 0 ? oddNumber() : session.host().step() + below(64) - 32);
    packet.writeU8(static_cast<std::uint8_t>(below(12)));
    packet.writeU8(static_cast<std::uint8_t>(below(8) == 0 ? below(256) : 1));
    for (std::uint32_t i = below(12); i > 0; i--) {
        packet.writeU8(static_cast<std::uint8_t>(randomNumber() >> 8));
        packet.writeU8(static_cast<std::uint8_t>(randomNumber() >> 8));
        const bool attacks = below(3) == 0;
        packet.writeU8(attacks);
        if (attacks) {
            packet.writeU16(static_cast<std::uint16_t>(below(2) == 0 ? 0xFFFF : below(300)));
            packet.writeVar(oddNumber());
            packet.writeVar(oddNumber());
        }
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
    const std::uint64_t attacks_before = session.host().stats().attacks;
    for (int i = 0; i < 100000; i++) {
        const Client& ann = session.client(0);
        session.hostNetwork().inject(ann.address(), damagedPacket(session, ann.link()->session(), next_piece));
        if (i % 50 == 0) {
            session.race(FRAME_SECONDS);
        }
    }
    session.race(5);
    check(session.host().stats().attacks > attacks_before + 100, "many of them were taken for input");
    check(isPlaying(session.client(1)) && isPlaying(session.client(2)), "after 100000 of them the others are still racing");
    session.clients().erase(session.clients().begin());
    session.stop();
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
        ClientSettings settings;
        settings.players = {{"Ann", {}}, {"Bob", {}}};
        settings.sent_mods_folder = "net_test_mods/hostile";
        // The content doesn't come from the hostile host.
        settings.make_scripts = [] {
            struct Scripts : RaceScripts {
                bool load(const std::vector<Mod>&, World& world, std::string&) override {
                    world.content.bikes.add(textId("base:bike"), {});
                    world.content.tracks.add(textId("base:track"), {});
                    return true;
                }
                void onRaceStart(World&) override {}
                void onStep(World&) override {}
                void onHit(World&, RiderId, RiderId) override {}
                void onFinish(World&, RiderId) override {}
            };
            return std::make_unique<Scripts>();
        };
        client = std::make_unique<Client>(network.open(), host.address(), settings);
        run(5);
    }
    void run(int frames) {
        const RiderInput inputs[2] = {{50, 127, true, {}}, {-50, 127, true, {}}};
        for (int i = 0; i < frames; i++) {
            now += 1.0 / 60;
            host.update(now);
            client->update(now, inputs);
            client->shownRiders();
        }
    }
};

// What makes the client leave has to be rare, or most of it would never be tried.
bool isRare() {
    return below(150) == 0;
}

void writeOddStatus(ByteWriter& message) {
    message.writeU8(static_cast<std::uint8_t>(isRare() ? below(256) : below(2)));
    message.writeF32(isRare() ? oddFloat() : 50);
    message.writeU32(oddNumber());
    message.writeU32(oddNumber());
}

// Of the right form, mostly, with values from nowhere.
ByteWriter oddMessage() {
    // From EVERYTHING to HIT; that first one and unknown ones only now and then, as they end most of it.
    const auto kind = static_cast<HostMessage>(below(300) == 0 ? below(256) : 4 + below(10));
    ByteWriter message = beginMessage(kind);
    const std::uint32_t name = isRare() ? oddNumber() : below(3);
    switch (kind) {
        case HostMessage::EVERYTHING:
            break;
        case HostMessage::NAME:
            message.writeText(isRare() ? std::string(below(200), ':') : "test:name_" + std::to_string(below(100)));
            break;
        case HostMessage::RACE:
            message.writeU32(below(3));
            message.writeU32(oddNumber());
            message.writeU8(static_cast<std::uint8_t>(below(2)));
            message.writeVar(isRare() ? name : 0);
            break;
        case HostMessage::RIDER:
            message.writeVar(isRare() ? oddNumber() : below(12));
            message.writeVar(1 + below(3));
            message.writeVar(isRare() ? name : 1);
            message.writeText(std::string(below(isRare() ? 200 : 65), static_cast<char>(below(256))));
            writeOddStatus(message);
            break;
        case HostMessage::RIDER_STATUS:
            message.writeVar(oddNumber());
            message.writeVar(oddNumber());
            writeOddStatus(message);
            break;
        case HostMessage::YOUR_RIDERS:
            for (int i = 0; i < 4; i++) {
                message.writeVar(below(4));
            }
            break;
        case HostMessage::SKY:
            message.writeU8(static_cast<std::uint8_t>(below(isRare() ? 256 : WEATHER_COUNT)));
            message.writeF32(isRare() ? oddFloat() : 1e30f);
            break;
        case HostMessage::SHARED_VALUE:
            message.writeVar(name);
            message.writeU8(2);
            message.writeText(std::string(below(2000), 'x'));
            break;
        case HostMessage::SHARED_VALUE_GONE:
            message.writeVar(name);
            break;
        case HostMessage::HIT:
            message.writeU32(oddNumber());
            message.writeU32(oddNumber());
            message.writeVar(oddNumber());
            message.writeVar(oddNumber());
            message.writeVar(oddNumber());
            message.writeVar(oddNumber());
            break;
        case HostMessage::RIDER_REMOVED:
            message.writeVar(below(12));
            message.writeVar(1 + below(3));
            break;
        default:
            message.writeBytes(junk(60));
            break;
    }
    return message;
}

ByteWriter oddSnapshot(std::uint32_t step) {
    ByteWriter body;
    body.writeU8(static_cast<std::uint8_t>(BodyKind::SNAPSHOT));
    SnapshotStart start;
    start.step = below(30) == 0 ? oddNumber() : step + below(6);
    start.race = below(3);
    start.part = static_cast<std::uint8_t>(below(2));
    start.parts = static_cast<std::uint8_t>(below(4));
    start.newest_input = below(3) == 0 ? oddNumber() : step;
    start.input_lead = static_cast<std::int16_t>(below(10) == 0 ? randomNumber() : below(5));
    start.own.resize(below(20) == 0 ? below(17) : 2);
    for (auto& own : start.own) {
        own.motion.position = {static_cast<float>(below(16)) - 8, static_cast<float>(below(50)), 0};
        own.motion.speed = below(10) == 0 ? oddFloat() : 30;
        own.motion.attack_wait = static_cast<std::uint8_t>(below(3));
    }
    writeSnapshotStart(body, start);
    for (std::uint32_t i = below(12); i > 0; i--) {
        SnapshotRider rider;
        rider.id = {below(10) == 0 ? oddNumber() : below(12), 1 + below(3)};
        rider.motion.position = {static_cast<float>(below(16)) - 8, static_cast<float>(below(2) == 0 ? below(50) : randomNumber()), 0};
        rider.motion.speed = static_cast<float>(below(500)) - 250;
        writeSnapshotRider(body, rider);
    }
    body.writeBytes(junk(8));
    return body;
}

void testHostileRace() {
    std::printf("A host that sends nonsense during the race\n");
    std::uint64_t messages = 0;
    int played = 0, ended = 0;
    std::size_t most_riders = 0;
    for (int i = 0; i < 1000; i++) {
        HostileSession session;
        session.host.welcome(0);
        session.run(3);
        played += isPlaying(*session.client);
        Link& link = *session.host.link();
        for (const char* name : {"base:track", "base:bike", "test:value"}) {
            ByteWriter message = beginMessage(HostMessage::NAME);
            message.writeText(name);
            link.sendReliable(message);
        }
        for (std::uint32_t step = 2; step < 400 && session.client->state() != ClientState::ENDED; step++) {
            for (std::uint32_t more = below(3); more > 0; more--) {
                link.sendReliable(oddMessage());
                messages++;
            }
            link.sendBody(oddSnapshot(step), session.now);
            session.run(1);
            most_riders = std::max(most_riders, session.client->world().riders.size());
        }
        ended += session.client->state() == ClientState::ENDED;
    }
    check(played == 1000 && messages > 50000 && most_riders > 5,
          std::format("the client survived 1000 such hosts with {} messages", messages));
    check(ended > 500, std::format("and left {} of them by itself", ended));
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
    HostileSession session;
    session.host.welcome(0);
    session.run(3);
    Link& link = *session.host.link();
    ByteWriter track = beginMessage(HostMessage::NAME);
    track.writeText("base:bike");
    link.sendReliable(track);
    for (std::uint32_t i = 0; i < 3000; i++) {
        ByteWriter message = beginMessage(HostMessage::RIDER);
        message.writeVar(MAX_RIDER_SLOT - 1 - i);
        message.writeVar(UINT32_MAX);
        message.writeVar(0);
        message.writeText(std::string(MAX_RIDER_NAME, 'x'));
        message.writeU8(0);
        message.writeF32(1);
        message.writeU32(0);
        message.writeU32(0);
        link.sendReliable(message);
    }
    session.run(400);
    check(isPlaying(*session.client) && session.client->world().riders.size() == 3000, "3000 riders in the highest places are fine");
    ByteWriter message = beginMessage(HostMessage::RIDER);
    message.writeVar(MAX_RIDER_SLOT);
    message.writeVar(1);
    message.writeVar(0);
    message.writeText("x");
    message.writeU8(0);
    message.writeF32(1);
    message.writeU32(0);
    message.writeU32(0);
    link.sendReliable(message);
    session.run(5);
    check(session.client->endReason().key == END_BAD_HOST, "one place higher isn't");

    PROCESS_MEMORY_COUNTERS memory{};
    GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory));
    const std::size_t megabytes = memory.PeakWorkingSetSize / 1024 / 1024;
    check(megabytes < 1000, std::format("this program never took more than {} MB", megabytes));
}

}  // namespace

int main(int count, char** arguments) {
    startTests(count, arguments);
    g_random.seed = 77 + g_seed;
    testStrangers();
    testBadPlayer();
    testHostileRace();
    testHostileMods();
    testHostileMemory();
    return finishTest("hostile_test");
}
