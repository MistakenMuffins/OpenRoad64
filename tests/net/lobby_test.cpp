// The lobby: who is there, who is ready, the chat, and removing somebody. Before, during and after a race.
#include "session.hpp"

#include <algorithm>
#include <format>

#include "game/race/race_step.hpp"
#include "net/game_search.hpp"

namespace {

HostSettings lobbySettings() {
    HostSettings settings = raceSettings();
    settings.race = {};  // no race yet
    return settings;
}

const LobbyPlayer* findPlayer(const Client& client, const std::string& name) {
    const auto found = std::ranges::find(client.players(), name, &LobbyPlayer::name);
    return found != client.players().end() ? &*found : nullptr;
}

std::vector<std::string> textsOf(const Client& client) {
    std::vector<std::string> texts;
    for (const ChatLine& line : client.lobby().chat) {
        texts.push_back(line.name + ": " + line.text);
    }
    return texts;
}

bool hasEnded(const Client& client, const char* key) { return client.state() == ClientState::ENDED && client.endReason().key == key; }

void testLobby(const char* title, BadNetworkSettings network) {
    std::printf("Two players in the lobby, %s\n", title);
    Session session(lobbySettings(), network);
    session.joinAll({"Ann", "Bob"});
    Client& ann = session.client(0);
    Client& bob = session.client(1);
    RaceSetup next;
    next.track = SHORT_TRACK;
    next.rules.steps_per_second = 40;
    session.host().showNextRace(next);
    ann.setWishes({{"Ann", CRUISER, {true, 9}}});
    bob.setReady(0, true);
    session.idle(3);
    const LobbyPlayer* const seen = findPlayer(bob, "Ann");
    check(seen != nullptr && seen->bike == CRUISER && seen->figure.is_woman && seen->figure.skin == 9 && !seen->is_own && !seen->is_ready && !seen->is_host, "Bob sees Ann's bike and rider");
    const LobbyPlayer* const own = findPlayer(bob, "Bob");
    check(own != nullptr && own->is_own && own->is_ready && findPlayer(ann, "Bob")->is_ready, "both see that Bob is ready");
    check(ann.lobby().race.track == SHORT_TRACK && ann.lobby().race.rules.steps_per_second == 40 && !ann.lobby().is_race_on, "and what the host has chosen");
    session.idle(5);
    const int ping = findPlayer(ann, "Bob")->ping_ms;
    const double least = 2 * (network.delay_ms - network.jitter_ms);
    check(ping >= least && ping <= 2 * (network.delay_ms + network.jitter_ms) + 80 && findPlayer(bob, "Bob")->ping_ms == ping, std::format("Bob's ping is {} ms for both", ping));

    check(ann.say(0, "  Hi\n Bob ") && ann.say(0, "How are you?") && ann.say(0, "Gr\xC3\xBC\xC3\x9F" "e"), "Ann writes three lines");
    check(!ann.say(0, " \n ") && !ann.say(1, "Who am I?"), "but nothing empty, and not for a player who isn't there");
    session.idle(3);
    const std::vector<std::string> expected = {"Ann: Hi Bob", "Ann: How are you?", "Ann: Gr\xC3\xBC\xC3\x9F" "e"};
    check(textsOf(ann) == expected && textsOf(bob) == expected, "both see them in order");
    bob.setReady(0, false);
    session.idle(2);
    check(!findPlayer(ann, "Bob")->is_ready, "Bob isn't ready any more");

    bob.setReady(0, true);
    session.idle(2);
    session.host().startRace(next);
    session.race(3);
    check(!findPlayer(ann, "Bob")->is_ready && ann.lobby().is_race_on, "a race takes the marks away");
    check(bob.say(0, "Here I come"), "one can write during a race");
    session.race(2);
    check(textsOf(ann).back() == "Bob: Here I come", "and it is seen there");
    session.host().world().request = RaceRequest{};
    session.idle(2);
    check(!ann.lobby().is_race_on && ann.players().size() == 2 && textsOf(ann).size() == 4, "after the race everybody and everything is still there");
}

// Everyone talks and changes his mind, on a bad network, and in the end all have the same.
void testMany() {
    std::printf("Twenty PCs, 100 ms each way +-30 ms, 10%% lost\n");
    Session session(lobbySettings(), WORSE_NETWORK);
    std::vector<std::string> names;
    for (int i = 0; i < 20; i++) {
        names.push_back(std::to_string(i));
    }
    session.joinAll(names);
    std::vector<int> said(names.size());
    bool all_sent = true;
    for (int round = 0; round < 6; round++) {
        for (std::size_t i = 0; i < names.size(); i++) {
            all_sent &= session.client(i).say(0, std::to_string(said[i]++));
            session.client(i).setReady(0, (round + i) % 2 == 0);
        }
        session.idle(round == 2 ? 0.1 : 1.1);
    }
    session.idle(5);
    const std::vector<std::string> chat = textsOf(session.client(0));
    bool same_chat = chat.size() == CHAT_LINES_KEPT, same_players = true, right_marks = true;
    for (std::size_t i = 0; i < names.size(); i++) {
        const LobbyState& lobby = session.client(i).lobby();
        same_chat &= textsOf(session.client(i)) == chat;
        same_players &= lobby.players.size() == names.size();
        for (std::size_t k = 0; k < names.size(); k++) {
            const LobbyPlayer* const player = findPlayer(session.client(i), names[k]);
            same_players &= player != nullptr && player->number == session.client(0).players()[static_cast<std::size_t>(player - lobby.players.data())].number;
            right_marks &= player != nullptr && player->is_ready == ((5 + k) % 2 == 0) && player->is_own == (k == i);
        }
    }
    check(all_sent && same_chat && session.client(0).lobby().chat.back().number == 120, "120 lines, and all have the same last ones");
    check(same_players && right_marks, "all have the same list and marks");
    bool in_order = true;
    for (std::size_t i = 0; i < names.size(); i++) {
        int last = -1;
        for (const ChatLine& line : session.client(0).lobby().chat) {
            if (line.name == names[i]) {
                in_order &= std::stoi(line.text) > last;
                last = std::stoi(line.text);
            }
        }
        in_order &= last == 5;
    }
    check(in_order, "nobody's lines are out of order");
}

void testOnePc() {
    std::printf("Three players at one PC\n");
    Session session(lobbySettings(), FAR_NETWORK);
    session.joinAll({"Ann"});
    JoinSettings family;
    family.names = {"Bob", "Cy", "Dee"};
    family.network = FAR_NETWORK;
    Client& client = *session.join(family).client;
    session.idle(3);
    client.setReady(1, true);
    client.say(2, "It's me");
    session.idle(2);
    const Client& ann = session.client(0);
    check(!findPlayer(ann, "Bob")->is_ready && findPlayer(ann, "Cy")->is_ready && !findPlayer(ann, "Dee")->is_ready, "each has his own mark");
    check(textsOf(ann) == std::vector<std::string>{"Dee: It's me"} && ann.lobby().chat[0].player == findPlayer(ann, "Dee")->number, "each speaks for himself");
    const std::uint32_t pc = findPlayer(ann, "Bob")->number;
    check(std::ranges::count(ann.players(), pc, &LobbyPlayer::pc) == 3 && findPlayer(ann, "Ann")->pc != pc, "the others see that they are at one PC");
    session.host().removePlayer(findPlayer(ann, "Cy")->number);
    session.idle(1);
    check(ann.players().size() == 1 && hasEnded(client, END_REMOVED), "removing one removes all of them");
}

void testLateJoiners() {
    std::printf("Coming later, being away and coming back\n");
    Session session(lobbySettings(), FAR_NETWORK);
    session.joinAll({"Ann", "Bob"});
    session.client(1).setReady(0, true);
    for (int i = 0; i < 60; i++) {
        session.client(0).say(0, std::to_string(i));
        session.idle(1.1);
    }
    session.idle(1);
    session.joinAll({"Cy"});
    const std::vector<std::string> chat = textsOf(session.client(2));
    check(chat.size() == CHAT_LINES_KEPT && chat == textsOf(session.client(0)) && chat.back() == "Ann: 59", "who comes later gets the last lines");
    check(session.client(2).players().size() == 3 && findPlayer(session.client(2), "Bob")->is_ready, "and sees who is ready");

    session.clients()[1]->is_stalled = true;
    session.idle(7);
    check(findPlayer(session.client(0), "Bob")->is_away && !findPlayer(session.client(0), "Cy")->is_away, "the others see that Bob's PC is silent");
    session.client(0).say(0, "Bob?");
    session.client(2).setWishes({{"Cynthia", CRUISER}});
    session.idle(2);
    session.clients()[1]->is_stalled = false;
    session.idle(2);
    check(textsOf(session.client(1)) == textsOf(session.client(0)) && textsOf(session.client(1)).back() == "Ann: Bob?", "once he is back he gets what he has missed");
    check(!findPlayer(session.client(0), "Bob")->is_away && findPlayer(session.client(1), "Cynthia") != nullptr, "also what the others have changed");

    const std::uint32_t number = findPlayer(session.client(0), "Bob")->number;
    session.clients()[1]->network->setCut(true);
    session.idle(1);
    JoinSettings again;
    again.names = {"Bob"};
    again.rejoin_key = session.client(1).rejoinKey();
    again.network = FAR_NETWORK;
    const Client& bob = *session.join(again).client;
    session.idle(3);
    const LobbyPlayer* const seen = findPlayer(session.client(0), "Bob");
    check(session.client(0).players().size() == 3 && seen != nullptr && seen->number == number && !seen->is_ready, "with his key he is the same player again, but has to say that he is ready");
    check(textsOf(bob) == textsOf(session.client(0)), "and has the chat");
}

void testRemoval() {
    std::printf("Removing somebody during a race\n");
    constexpr std::uint32_t HOME = 0x51000001;
    Session session(raceSettings(), FAR_NETWORK);
    session.joinAll({"Ann"});
    const auto joinFromHome = [&](const std::string& name, std::uint64_t key = 0) -> TestClient& {
        JoinSettings join;
        join.names = {name};
        join.network = FAR_NETWORK;
        join.rejoin_key = key;
        TestClient& joined = session.join(join);
        session.hostNetwork().setIp(joined.client->address().port, HOME);
        session.race(3);
        return joined;
    };
    TestClient& bob = joinFromHome("Bob");
    TestClient& cy = joinFromHome("Cy");
    check(session.host().players().size() == 3, "Bob and Cy are behind the same router");
    const RiderId bobs_rider = bob.client->localRiders()[0];
    const std::uint64_t bobs_key = bob.client->rejoinKey();
    const std::uint32_t bobs_number = findPlayer(*bob.client, "Bob")->number;

    // The news itself gets lost, but he goes on sending.
    session.hostNetwork().setCut(true);
    session.host().removePlayer(bobs_number);
    session.race(0.2);
    session.hostNetwork().setCut(false);
    session.race(2);
    check(hasEnded(*bob.client, END_REMOVED), "Bob is told, also if the first news is lost");
    check(session.host().world().riders.find(bobs_rider) == nullptr && findPlayer(session.client(0), "Bob") == nullptr, "he and his rider are gone");
    check(cy.client->state() == ClientState::PLAYING, "Cy may stay");
    check(hasEnded(*joinFromHome("Bob").client, END_REMOVED), "Bob can't come back");
    check(hasEnded(*joinFromHome("Robert", bobs_key).client, END_REMOVED), "nor with his key and another name");
    session.host().startRace({SHORT_TRACK, {}});
    session.race(1);
    check(hasEnded(*joinFromHome("Bob").client, END_REMOVED), "nor in the next race");

    const std::uint64_t cys_key = cy.client->rejoinKey();
    cy.network->setCut(true);
    session.race(1);
    check(joinFromHome("Cy", cys_key).client->state() == ClientState::PLAYING, "Cy loses the connection and may come back");
    session.host().removePlayer(12345);
    session.joinAll({"Dee"});
    check(session.host().players().size() == 3 && session.client(session.clients().size() - 1).state() == ClientState::PLAYING, "others can still join");
    std::erase_if(session.clients(), [](const auto& test_client) { return test_client->client->state() == ClientState::ENDED || test_client->rider() == nullptr || test_client->client->link()->backlog() > 20; });
    session.checkAgreement();
}

// A host and his friend, as OnlineGame has them.
void testHostsOwn() {
    std::printf("The host's own players\n");
    MemoryNetwork network;
    BadNetworkSettings good;
    HostSettings settings = lobbySettings();
    EndReason why;
    auto host_transport = std::make_unique<BadNetwork>(network.open(), good, 1);
    auto own_transport = std::make_unique<BadNetwork>(network.open(), good, 2);
    settings.own_client = own_transport->address();
    const HostSettings copy = settings;
    const auto host = Host::start(std::move(host_transport), std::move(settings), why);
    Client ann(std::move(own_transport), host->address(), clientSettings({"Ann"}, copy));
    Client bob(std::make_unique<BadNetwork>(network.open(), good, 3), host->address(), clientSettings({"Bob"}, copy));
    double now = 0;
    const auto run = [&] {
        for (int i = 0; i < 300; i++, now += FRAME_SECONDS) {
            host->update(now);
            ann.update(now, {});
            bob.update(now, {});
        }
    };
    run();
    const LobbyPlayer* const host_player = findPlayer(bob, "Ann");
    check(host_player != nullptr && host_player->is_host && !findPlayer(bob, "Bob")->is_host, "Bob sees who the host is");
    host->removePlayer(host_player->number);
    run();
    check(ann.state() == ClientState::PLAYING && ann.players().size() == 2, "the host can't remove himself");
}

// The same race twice, once with a lot of talk. Nothing is lost here, as that would change when the input arrives.
void testSameRace() {
    std::printf("A race with chat is the same as one without, 100 ms\n");
    const auto ride = [](bool has_talk) {
        Session session(raceSettings(), {50});
        session.joinAll({"Ann", "Bob", "Cy"});
        std::vector<std::uint32_t> checksums;
        int lines = 0;
        for (int i = 0; i < 40 * 144; i++) {
            if (has_talk && i % 150 == 0) {
                for (std::size_t player = 0; player < 3; player++) {
                    lines += session.client(player).say(0, "Look out! " + std::string(200, '!'));
                    session.client(player).setReady(0, i % 300 == 0);
                }
            }
            session.race(FRAME_SECONDS);
            checksums.push_back(checksumOf(partsOf(session.host().world())));
        }
        session.checkAgreement();
        return std::pair(std::move(checksums), lines);
    };
    const auto [silent, no_lines] = ride(false);
    const auto [talkative, lines] = ride(true);
    check(lines > 100 && no_lines == 0 && silent == talkative, std::format("with {} lines, bit for bit in every step", lines));
    check(std::ranges::adjacent_find(silent, std::not_equal_to{}) != silent.end(), "and it isn't standing still");
}

void testLimits() {
    std::printf("Too many lines, and texts\n");
    Session session(lobbySettings(), GOOD_NETWORK);
    session.joinAll({"Ann", "Bob"});
    int sent = 0;
    for (int i = 0; i < 100; i++) {
        sent += session.client(0).say(0, std::to_string(i));
    }
    session.idle(1);
    check(sent == CLIENT_LINES_AT_ONCE && textsOf(session.client(1)).size() == static_cast<std::size_t>(sent), std::format("{} of 100 lines at once are sent, and arrive", sent));
    session.idle(3);
    check(session.client(0).say(0, "Now?"), "after a while one can write again");

    const std::string umlaut = "\xC3\xBC";
    std::string umlauts;
    for (int i = 0; i < 200; i++) {
        umlauts += umlaut;
    }
    check(cleanText(umlauts, 15) == umlauts.substr(0, 14), "a text is cut between two letters");
    check(cleanText("A\xE2\x80\x8B" "nn\xE2\x80\xAE \xEF\xBB\xBF", 64) == "Ann", "letters that nobody sees are taken out");
    check(cleanName("   ") == "?" && cleanName("  Ann  Lee ") == "Ann  Lee" && cleanText("", 5).empty(), "and spaces at both ends");
    session.joinAll({"Ann\xE2\x80\x8B "});
    check(findPlayer(session.client(0), "Ann (2)") != nullptr, "so nobody can look like somebody else that way");
}

// The host has chosen the race, and it begins once everybody is ready with his bike.
void testPicking() {
    std::printf("Picking bikes before a race, 100 ms each way +-30 ms, 10%% lost\n");
    HostSettings settings = lobbySettings();
    settings.late_players_ride = false;
    Session session(settings, WORSE_NETWORK);
    session.joinAll({"Ann", "Bob"});
    Client& ann = session.client(0);
    Client& bob = session.client(1);
    RaceSetup next;
    next.track = SHORT_TRACK;
    bob.setReady(0, true);
    session.idle(3);
    check(session.host().letPick(next), "the host has chosen");
    session.idle(3);
    check(ann.lobby().is_picking && bob.lobby().is_picking && !findPlayer(ann, "Bob")->is_ready, "all pick a bike, and nobody is ready yet");
    ann.setReady(0, true);
    session.idle(3);
    check(findPlayer(bob, "Ann")->is_ready && !bob.lobby().is_race_on, "the race waits for Bob");
    session.host().stopPicking();
    session.idle(3);
    check(!ann.lobby().is_picking && !bob.lobby().is_picking && !ann.lobby().is_race_on, "the host can go back to choosing");
    session.host().letPick(next);
    session.idle(3);
    ann.setReady(0, true);
    bob.setReady(0, true);
    session.idle(3);
    check(ann.lobby().is_race_on && bob.lobby().is_race_on && !ann.lobby().is_picking, "the race begins once both are ready");
    session.joinAll({"Cy"});
    session.idle(3);
    const Client& cy = session.client(2);
    check(cy.state() == ClientState::PLAYING && cy.world().is_running && cy.world().riders.find(cy.localRiders()[0]) == nullptr, "who comes too late watches");
    session.host().world().request = RaceRequest{};
    session.idle(3);
    session.host().startRace(next);
    session.idle(3);
    check(cy.world().riders.find(cy.localRiders()[0]) != nullptr, "and rides in the next one");
}

void testSearch() {
    std::printf("Looking for games nearby\n");
    Session session(lobbySettings(), GOOD_NETWORK);
    session.joinAll({"Ann", "Bob"});
    session.idle(1);
    GameSearch search(session.open(GOOD_NETWORK, 77), {session.address()});
    const auto look = [&](double seconds) {
        for (double passed = 0; passed < seconds; passed += 0.1) {
            search.update(session.now());
            session.idle(0.1);
        }
        search.update(session.now());
    };
    look(2);
    check(search.games().size() == 1 && search.games()[0].players == 2 && !search.games()[0].is_race_on && !search.games()[0].is_other_version, "one is found, with two players");
    RaceSetup next;
    next.track = SHORT_TRACK;
    session.host().startRace(next);
    look(2);
    check(search.games().size() == 1 && search.games()[0].is_race_on && search.games()[0].track == SHORT_TRACK, "and what they ride");
    search.update(session.now() + 60);
    check(search.games().empty(), "one that doesn't answer any more is gone");
}

}  // namespace

int main(int count, char** arguments) {
    startTests(count, arguments);
    testLobby("no lag", GOOD_NETWORK);
    testLobby("50 ms each way +-10 ms, 5% lost", FAR_NETWORK);
    testLobby("100 ms each way +-30 ms, 10% lost", WORSE_NETWORK);
    testMany();
    testOnePc();
    testLateJoiners();
    testRemoval();
    testHostsOwn();
    testSameRace();
    testLimits();
    testPicking();
    testSearch();
    return finishTest("lobby_test");
}
