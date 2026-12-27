#include "net/game_search.hpp"

#include <algorithm>
#include <random>
#include <utility>

#include "net/link.hpp"
#include "net/messages.hpp"

namespace {

constexpr double ASK_SECONDS = 1;
constexpr double FORGET_SECONDS = 3.5;  // some answers get lost
constexpr int MOST_PACKETS = 1000;      // in one update
constexpr std::size_t MOST_GAMES = 100;
constexpr std::uint32_t MOST_PLAYERS = 9999;  // that a list has to show

}  // namespace

GameSearch::GameSearch(std::unique_ptr<Transport> transport, std::vector<Address> where) : m_transport(std::move(transport)), m_where(std::move(where)) {
    std::random_device device;
    m_number = static_cast<std::uint64_t>(device()) << 32 | device();
}

void GameSearch::update(double now) {
    m_transport->update(now);
    if (m_asked_at < 0 || now - m_asked_at >= ASK_SECONDS) {
        m_asked_at = now;
        ByteWriter packet = beginPacket(PacketKind::FIND);
        packet.writeU16(PROTOCOL_VERSION);
        packet.writeU64(m_number);
        while (packet.size() < FIND_BYTES) {
            packet.writeU8(0);
        }
        for (const Address& address : m_where) {
            m_transport->send(address, packet.bytes());
        }
    }
    Address from;
    Bytes packet;
    for (int i = 0; i < MOST_PACKETS && m_transport->receive(from, packet); i++) {
        receive(from, packet, now);
    }
    std::erase_if(m_games, [now](const FoundGame& game) { return now - game.heard_at > FORGET_SECONDS; });
}

void GameSearch::receive(Address from, const Bytes& packet, double now) {
    ByteReader reader(packet);
    PacketKind kind;
    if (!readPacketStart(reader, kind) || kind != PacketKind::GAME) {
        return;
    }
    FoundGame game;
    game.address = from;
    game.heard_at = now;
    game.is_other_version = reader.readU16() != PROTOCOL_VERSION;
    const std::uint64_t number = reader.readU64();
    game.number = reader.readU64();
    if (!reader.isOk() || number != m_number) {
        return;
    }
    if (!game.is_other_version) {  // what follows may look different there
        game.name = cleanName(reader.readText(MAX_RIDER_NAME));
        game.players = static_cast<int>(std::min(reader.readVar(), MOST_PLAYERS));
        game.is_race_on = (reader.readU8() & GAME_HAS_RACE) != 0;
        game.track = TextId::parse(reader.readText(2 * MAX_NAME_LENGTH + 1)).value_or(TextId());
        if (!reader.isFinished()) {
            return;
        }
    }
    const auto known = std::ranges::find(m_games, game.number, &FoundGame::number);
    if (known != m_games.end()) {
        game.address = known->address;  // the way that it was found first
        *known = std::move(game);
    } else if (m_games.size() < MOST_GAMES) {
        m_games.push_back(std::move(game));
    }
}
