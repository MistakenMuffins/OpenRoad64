// Whatever arrives, from strangers, from a player or from a host: nothing crashes, nothing fills the
// memory, and the others race on.
#include "session.hpp"

#include <cstring>

#include <psapi.h>

#include "game/race/race_step.hpp"
#include "net/host.hpp"

namespace {

// With one change.
ByteWriter changeMessage(std::uint32_t before_step, const PartKey& key, const Bytes& change) {
    ByteWriter one;
    writePartKey(one, key);
    one.writeBytes(change);
    ByteWriter message = beginMessage(HostMessage::CHANGES);
    message.writeU32(before_step);
    message.writeVar(static_cast<std::uint32_t>(one.size()));
    message.writeBytes(one.bytes());
    return message;
}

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
            message[0] %= 7;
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
        packet.writeU32(randomNumber());  // one player's input, whatever it is: 5 bytes
        packet.writeU8(static_cast<std::uint8_t>(below(256)));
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
    std::uint32_t next_piece = 1;  // Ann's ENTER was the first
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

// Somebody who gets in as every player does, and then writes his messages himself.
class HostileClient {
public:
    HostileClient(Session& session, std::uint32_t seed, std::uint32_t ip = 0) : m_session(session), m_transport(session.open(GOOD_NETWORK, seed)) {
        if (ip != 0) {
            session.hostNetwork().setIp(address().port, ip);
        }
        for (int i = 0; i < 100 && !m_link; i++) {
            sendHello(0);
            session.idle(FRAME_SECONDS);
            update();
        }
    }

    void update() {
        m_transport->update(m_session.now());
        Address from;
        Bytes packet;
        while (m_transport->receive(from, packet)) {
            ByteReader reader(packet);
            PacketKind kind;
            if (!readPacketStart(reader, kind)) {
                continue;
            }
            reader.readU64();
            if (kind == PacketKind::CHALLENGE && !m_link) {
                const std::uint64_t session = reader.readU64();
                m_link = std::make_unique<Link>(*m_transport, m_session.address(), session);
                sendHello(session);
            } else if (kind == PacketKind::BYE) {
                m_is_out = true;
            } else if (kind == PacketKind::DATA && m_link) {
                std::vector<Bytes> messages;
                std::span<const std::uint8_t> body;
                m_link->receive(reader, m_session.now(), messages, body);
                ByteReader body_reader(body);
                if (static_cast<BodyKind>(body_reader.readU8()) == BodyKind::STEPS) {
                    m_echo = readStepsStart(body_reader);
                }
            }
        }
        if (m_link) {
            m_link->flush(m_session.now());
        }
    }
    void run(double seconds) {
        for (const double end = m_session.now() + seconds; m_session.now() < end;) {
            m_session.race(FRAME_SECONDS);
            update();
        }
    }
    void enter(std::uint32_t checksum) {
        ByteWriter message = beginMessage(ClientMessage::ENTER);
        message.writeU32(checksum);
        writeWishes(message, std::vector<RiderWish>{{"Mallory", SPORT_BIKE}});
        m_link->sendReliable(message);
    }
    void say(std::uint8_t player, std::string_view text) {
        ByteWriter message = beginMessage(ClientMessage::SAY);
        message.writeU8(player);
        message.writeText(text);
        m_link->sendReliable(message);
    }
    void setReady(std::uint8_t player, std::uint8_t is_ready) {
        ByteWriter message = beginMessage(ClientMessage::READY);
        message.writeU8(player);
        message.writeU8(is_ready);
        m_link->sendReliable(message);
    }
    // One button in each of the last steps up to `newest`.
    void press(std::uint32_t newest, RideButton button) {
        RiderInput input;
        input.buttons.set(button, true);
        const InputPacket packet = {newest, m_session.host().step(), std::vector<std::vector<RiderInput>>(5, {input})};
        m_link->sendBody(writeInputPacket(packet), m_session.now());
    }
    Link& link() { return *m_link; }
    Address address() const { return m_transport->address(); }
    const StepsStart& echo() const { return m_echo; }  // what the host says of the input it had
    bool isOut() const { return m_is_out; }

private:
    void sendHello(std::uint64_t session) {
        ByteWriter hello = beginPacket(PacketKind::HELLO);
        hello.writeU16(PROTOCOL_VERSION);
        hello.writeU64(5);
        hello.writeU64(session);
        hello.writeU64(0);
        hello.writeU8(1);
        m_transport->send(m_session.address(), hello.bytes());
    }

    Session& m_session;
    std::unique_ptr<BadNetwork> m_transport;
    std::unique_ptr<Link> m_link;
    StepsStart m_echo;
    bool m_is_out = false;
};

// The host hears of it, so that an honest client's clock could learn from it, but keeps nothing for so late.
void testEarlyInput() {
    std::printf("A player who sends input for much later\n");
    Session session(raceSettings(), GOOD_NETWORK);
    session.joinAll({"Ann", "Bob"});
    HostileClient mallory(session, 5);
    mallory.enter(checksumOf(session.host().world().content));
    mallory.run(1);
    const auto wasPressed = [&](RideButton button, std::uint32_t steps) {
        bool was_pressed = false;
        for (const std::uint32_t end = session.host().step() + steps; session.host().step() < end;) {
            mallory.run(FRAME_SECONDS);
            for (const auto [id, rider] : session.host().world().riders) {
                was_pressed = was_pressed || (rider.name == "Mallory" && rider.buttons_before.has(button));
            }
        }
        return was_pressed;
    };
    const std::uint32_t most_ahead = mostStepsAhead(session.host().world().rules.stepSeconds());
    mallory.press(session.host().step() + most_ahead, RideButton::KICK);
    check(wasPressed(RideButton::KICK, most_ahead + 2), std::format("what he presses {} steps ahead is done when it is time", most_ahead));
    mallory.press(session.host().step() + 1, RideButton::PUNCH);
    mallory.run(0.2);

    const std::uint32_t late = session.host().step() + INPUT_HISTORY - 10;
    mallory.press(late, RideButton::KICK);
    mallory.run(0.2);
    check(mallory.echo().newest_input == late, "the host has heard of what he sends for much later");
    check(!wasPressed(RideButton::KICK, INPUT_HISTORY), "but it is never done");
    const std::uint32_t latest = session.host().step() + (3u << 30);  // too far away for a signed number
    mallory.press(latest, RideButton::KICK);
    mallory.run(0.2);
    check(mallory.echo().newest_input == latest && mallory.echo().input_lead > 100, "and years away still counts as early, not as late");
    for (int i = 0; i < 20000; i++) {
        mallory.press(randomNumber(), RideButton::KICK);
        mallory.press(oddNumber(), RideButton::KICK);
        if (i % 50 == 0) {
            mallory.run(FRAME_SECONDS);
        }
    }
    mallory.run(1);
    check(isPlaying(session.client(0)) && isPlaying(session.client(1)) && !mallory.isOut(), "whatever steps he names, the others race on");
    session.checkAgreement();
}

void testHostileLobby() {
    std::printf("A player who sends nonsense to the lobby\n");
    Session session(raceSettings(), GOOD_NETWORK);
    session.joinAll({"Ann", "Bob"});
    const Client& ann = session.client(0);
    HostileClient mallory(session, 5);
    mallory.say(0, "too early");
    mallory.setReady(0, 1);
    mallory.enter(checksumOf(session.host().world().content));
    mallory.run(1);
    check(ann.players().size() == 3 && ann.lobby().chat.empty(), "nobody writes before he is in the game");

    mallory.say(1, "as a second player");
    mallory.say(255, "as somebody else");
    mallory.setReady(1, 1);
    mallory.setReady(255, 1);
    mallory.say(0, "\n\x1B\xFF \xE2\x80\xAE ");
    mallory.run(0.5);
    const auto isNobodyReady = [&] { return std::ranges::none_of(ann.players(), &LobbyPlayer::is_ready); };
    check(ann.lobby().chat.empty() && isNobodyReady(), "nobody speaks or gets ready for others, and nothing unreadable is said");

    mallory.say(0, "a\nAnn: b\x1B[2J\xE2\x80\xAE" + std::string(5000, 'x'));
    mallory.run(0.5);
    const auto& chat = ann.lobby().chat;
    check(chat.size() == 1 && chat[0].name == "Mallory" && chat[0].text.starts_with("aAnn: b[2Jxxx") && chat[0].text.size() == MAX_CHAT_BYTES, "a line is cleaned and cut");

    // Every message that there could be, and none that removes somebody.
    for (int i = 0; i < 20000; i++) {
        ByteWriter message;
        message.writeU8(static_cast<std::uint8_t>(i));
        message.writeBytes(junk(40));
        mallory.link().sendReliable(message);
        if (i % 50 == 0) {
            mallory.run(FRAME_SECONDS);
        }
    }
    mallory.run(3);
    check(ann.players().size() == 3 && isPlaying(ann) && isPlaying(session.client(1)), "no message removes anybody");

    const std::uint32_t lines_before = chat.back().number;
    const std::uint64_t bytes_before = session.host().traffic()[0].bytes;
    const double start = session.now();
    for (int i = 0; i < 50000; i++) {
        mallory.say(0, std::string(200, 'x'));
        mallory.setReady(0, i % 2 == 0);
        if (i % 50 == 0) {
            mallory.run(FRAME_SECONDS);
        }
    }
    const double seconds = session.now() - start;
    const std::uint32_t lines = chat.back().number - lines_before;
    const double rate = static_cast<double>(session.host().traffic()[0].bytes - bytes_before) / seconds;
    check(lines <= HOST_LINES_AT_ONCE + seconds + 1 && chat.size() <= CHAT_LINES_KEPT, std::format("of 50000 lines in {:.0f} s {} get through", seconds, lines));
    check(rate < 16000, std::format("and the others get {:.1f} kB/s meanwhile", rate / 1000));
    session.checkAgreement();

    // It is refused by its first message, and more follow in the same packet.
    HostileClient other(session, 6);
    other.enter(1);
    for (int i = 0; i < 5; i++) {
        other.say(0, "still here?");
    }
    other.run(0.5);
    check(other.isOut() && session.host().players().size() == 3, "who is refused can't say anything more");

    // A second connection that waits unseen until the first one is removed.
    HostileClient spare(session, 7, mallory.address().ip);
    spare.run(0.5);
    session.host().removePlayer(ann.players().back().number);
    spare.run(0.1);
    mallory.update();
    spare.enter(checksumOf(session.host().world().content));
    spare.run(1);
    check(mallory.isOut() && spare.isOut() && ann.players().size() == 2, "who is removed has no way back that he prepared");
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
        message.writeU8(1);  // and he would send them
        m_link->sendReliable(message);
    }
    void sendMod(const ModInfo& info) {
        ByteWriter message = beginMessage(HostMessage::MOD_ENTRY);
        message.writeText(info.id);
        message.writeText(info.id);  // its name
        message.writeU32(info.version);
        message.writeU32(info.size);
        message.writeBytes(info.hash);
        writeOptions(message, Mod());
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
            stepRace(m_world, madeUpMap(), {}, events);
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
        stepRace(m_world, madeUpMap(), m_inputs, events);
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
        Bytes change = packChange(before, part);
        if (isRare() && !change.empty()) {
            change[below(static_cast<std::uint32_t>(change.size()))] ^= 0x55;
        }
        link.sendReliable(changeMessage(before_step + (key.kind != PartKind::RACE && below(100) == 0 ? below(400) : 0), key, change));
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
                constexpr HostMessage LOBBY[] = {HostMessage::PLAYERS, HostMessage::PINGS, HostMessage::CHAT};
                ByteWriter message = beginMessage(LOBBY[below(3)]);
                message.writeBytes(junk(200));
                link.sendReliable(message);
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

void testHostileChat() {
    std::printf("A host that sends nonsense to the lobby\n");
    const auto line = [](std::uint32_t number, std::string_view name, std::string_view text) {
        ByteWriter message = beginMessage(HostMessage::CHAT);
        message.writeU32(number);
        message.writeU32(oddNumber());
        message.writeText(name);
        message.writeText(text);
        return message;
    };
    HostileSession session;
    session.host.welcome(0);
    session.run(3);
    Link& link = *session.host.link();
    ByteWriter players = beginMessage(HostMessage::PLAYERS);
    players.writeU8(255);
    players.writeVar(UINT32_MAX);
    players.writeU8(1);
    players.writeU32(7);
    players.writeU8(9);
    players.writeText("Eve\x1B\xE2\x80\x8B");
    players.writeText("no such: bike");
    players.writeU8(3);
    players.writeU8(255);
    players.writeU8(255);  // a weapon that there isn't
    link.sendReliable(players);
    for (std::uint32_t i = 1; i <= 20000; i++) {
        link.sendReliable(line(i, "\n", "\x1B[2J " + std::string(200, 'y')));
        if (i % 100 == 0) {
            session.run(1);
        }
    }
    session.run(300);
    const LobbyState& lobby = session.client->lobby();
    check(isPlaying(*session.client) && lobby.players.size() == 1 && lobby.players[0].name == "Eve" && lobby.players[0].bike.empty() && lobby.players[0].ping_ms < 10000,
          "names, bikes and times are made harmless");
    check(lobby.chat.size() == CHAT_LINES_KEPT && lobby.chat.back().number == 20000 && lobby.chat.back().name == "?" && lobby.chat.back().text.starts_with("[2J"), "of 20000 lines the last ones are kept");
    link.sendReliable(line(20000, "Eve", "again"));
    session.run(5);
    check(session.client->endReason().key == END_BAD_HOST, "the same line twice ends it");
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
            link.sendReliable(changeMessage(2, key, packChange({}, part)));
        }
        session.run(30);
        check(isPlaying(*session.client) && session.client->world().riders.size() == 1, "a rider in the highest place is fine");
        ByteWriter change = beginMessage(HostMessage::CHANGES);
        change.writeU32(3);
        change.writeVar(3);  // bytes: one for the kind, two for the slot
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
    const ByteWriter change = changeMessage(1000000, {PartKind::OBJECTS}, Bytes(1000, 1));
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
    testEarlyInput();
    testHostileLobby();
    testHostileRace();
    testHostileMods();
    testHostileChat();
    testHostileMemory();
    return finishTest("hostile_test");
}
