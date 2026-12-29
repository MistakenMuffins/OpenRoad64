// Talks to a Discord of our own, on a pipe that only this test knows. The real one hears nothing.
#include <chrono>
#include <cstdint>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <thread>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "../check_test.hpp"
#include "core/json.hpp"
#include "discord/discord.hpp"

namespace {

using namespace std::chrono_literals;

enum Kind : std::uint32_t { HANDSHAKE, FRAME, CLOSE, PING, PONG };

struct Message {
    std::uint32_t kind = 0;
    std::string words;
};

class PretendDiscord {
public:
    explicit PretendDiscord(const std::string& name)
        : m_pipe(CreateNamedPipeA(("\\\\.\\pipe\\" + name).c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_NOWAIT, 1, 65536, 65536, 0, nullptr)) {}
    ~PretendDiscord() { CloseHandle(m_pipe); }
    PretendDiscord(const PretendDiscord&) = delete;
    PretendDiscord& operator=(const PretendDiscord&) = delete;

    bool isOpen() const { return m_pipe != INVALID_HANDLE_VALUE; }
    bool hasGuest() {
        SetLastError(ERROR_SUCCESS);
        ConnectNamedPipe(m_pipe, nullptr);
        return GetLastError() == ERROR_PIPE_CONNECTED;
    }

    void say(std::uint32_t kind, const std::string& words) {
        const std::uint32_t head[] = {kind, static_cast<std::uint32_t>(words.size())};
        write(std::string(reinterpret_cast<const char*>(head), sizeof(head)) + words);
    }
    void write(const std::string& bytes) {
        DWORD written = 0;
        WriteFile(m_pipe, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    }

    std::optional<Message> next(std::chrono::milliseconds longest = 3s) {
        const auto end = std::chrono::steady_clock::now() + longest;
        do {
            char part[4096];
            DWORD size = 0;
            if (ReadFile(m_pipe, part, sizeof(part), &size, nullptr)) {
                m_received.append(part, size);
            }
            std::uint32_t head[2] = {};
            if (m_received.size() >= sizeof(head)) {
                std::memcpy(head, m_received.data(), sizeof(head));
                if (m_received.size() >= sizeof(head) + head[1]) {
                    const Message message = {head[0], m_received.substr(sizeof(head), head[1])};
                    m_received.erase(0, sizeof(head) + head[1]);
                    return message;
                }
            }
            std::this_thread::sleep_for(10ms);
        } while (std::chrono::steady_clock::now() < end);
        return std::nullopt;
    }

private:
    HANDLE m_pipe;
    std::string m_received;
};

bool comesTrue(const std::function<bool()>& is_so, std::chrono::milliseconds longest = 3s) {
    const auto end = std::chrono::steady_clock::now() + longest;
    while (!is_so()) {
        if (std::chrono::steady_clock::now() >= end) {
            return false;
        }
        std::this_thread::sleep_for(10ms);
    }
    return true;
}

// "args.activity.details" of a message; null if it isn't there.
const Json* memberOf(const std::optional<Json>& json, std::initializer_list<const char*> path) {
    const Json* found = json ? &*json : nullptr;
    for (const char* const name : path) {
        found = found != nullptr ? found->find(name) : nullptr;
    }
    return found;
}
std::string textOf(const std::optional<Json>& json, std::initializer_list<const char*> path) {
    const Json* const found = memberOf(json, path);
    const std::string* const words = found != nullptr ? found->as<std::string>() : nullptr;
    return words != nullptr ? *words : "";
}
double numberOf(const std::optional<Json>& json, std::initializer_list<const char*> path) {
    const Json* const found = memberOf(json, path);
    const double* const number = found != nullptr ? found->as<double>() : nullptr;
    return number != nullptr ? *number : -1;
}

std::optional<Json> read(const std::optional<Message>& message) {
    std::string error;
    return message ? parseJson(message->words, error) : std::nullopt;
}

constexpr const char* READY = R"({"cmd":"DISPATCH","evt":"READY","data":{"v":1}})";

}  // namespace

int main() {
    const std::string name = "or64-discord-test-" + std::to_string(GetCurrentProcessId()) + "-";

    expect(!isDiscordDue(true), "nothing is due before it has started");
    startDiscord("", name);
    expect(!isDiscordDue(true), "nor without an app");
    stopDiscord();

    std::string long_text(127, 'a');
    long_text += "\xC3\xA4\xC3\xA4";  // the 128th byte is in the middle of a letter
    {
        PretendDiscord discord(name + "3");  // the first ones may be missing
        expect(discord.isOpen(), "the pretend Discord is there");
        startDiscord("12345", name);
        std::this_thread::sleep_for(400ms);
        expect(!discord.hasGuest(), "nobody comes before there is something to show");

        expect(isDiscordDue(true) && !isDiscordDue(true), "it is due at once, and then not again so soon");
        showOnDiscord({"Bayside", "3 laps"});
        expect(comesTrue([&] { return discord.hasGuest(); }), "then the game comes, whatever number the pipe has");
        const std::optional<Message> hello = discord.next();
        expect(hello && hello->kind == HANDSHAKE && textOf(read(hello), {"client_id"}) == "12345" && numberOf(read(hello), {"v"}) == 1, "it says which app it is");
        expect(!discord.next(500ms), "and waits until Discord is ready");

        const std::string ready = READY;
        const std::uint32_t head[] = {FRAME, static_cast<std::uint32_t>(ready.size())};
        discord.write(std::string(reinterpret_cast<const char*>(head), 5));  // in two parts
        std::this_thread::sleep_for(300ms);
        discord.write(std::string(reinterpret_cast<const char*>(head) + 5, 3) + ready);
        const std::optional<Message> first = discord.next();
        const std::optional<Json> shown = read(first);
        expect(first && first->kind == FRAME && textOf(shown, {"cmd"}) == "SET_ACTIVITY", "then it says what is played");
        expect(textOf(shown, {"args", "activity", "details"}) == "Bayside" && textOf(shown, {"args", "activity", "state"}) == "3 laps", "the track and the race");
        expect(numberOf(shown, {"args", "pid"}) == static_cast<double>(GetCurrentProcessId()), "by which program");
        const double since = numberOf(shown, {"args", "activity", "timestamps", "start"});
        const double now = static_cast<double>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
        expect(since > now - 10000 && since <= now, "and since when");

        discord.say(PING, R"({"a":1})");
        const std::optional<Message> pong = discord.next();
        expect(pong && pong->kind == PONG && pong->words == R"({"a":1})", "it answers a ping with the same words");

        showOnDiscord({"Bayside", "3 laps, place 4 of 11"});
        showOnDiscord({"Bayside", "3 laps, place 2 of 11"});
        const std::optional<Json> second = read(discord.next(6s));
        expect(textOf(second, {"args", "activity", "state"}) == "3 laps, place 2 of 11", "only the newest of several comes");
        expect(numberOf(second, {"args", "activity", "timestamps", "start"}) == since, "and the time goes on on the same track");
        showOnDiscord({"Bayside", "3 laps, place 2 of 11"});
        expect(!discord.next(5s), "what is shown already isn't sent again");

        showOnDiscord({long_text, "x"});
        const std::optional<Json> third = read(discord.next(6s));
        expect(textOf(third, {"args", "activity", "details"}) == std::string(127, 'a'), "a long text ends before a letter that doesn't fit");
        expect(memberOf(third, {"args", "activity"}) != nullptr && memberOf(third, {"args", "activity", "state"}) == nullptr, "one that is too short is left out");
        expect(numberOf(third, {"args", "activity", "timestamps", "start"}) > since, "another track has a time of its own");

        expect(!isDiscordDue(false), "nothing is due when it is switched off");
        expect(comesTrue([&] { return !discord.hasGuest(); }), "and the game goes, which takes away what was shown");
        showOnDiscord({"Bayside", ""});
        std::this_thread::sleep_for(400ms);
        expect(!discord.hasGuest(), "it stays away until it is switched on again");
    }
    {
        PretendDiscord discord(name + "0");
        expect(isDiscordDue(true), "switched on it is due at once");
        showOnDiscord({"Bayside", ""});
        expect(comesTrue([&] { return discord.hasGuest(); }) && discord.next(), "the game is back");
        discord.say(CLOSE, R"({"code":4000,"message":"Invalid Client ID"})");
        expect(comesTrue([&] { return !discord.hasGuest(); }), "it goes if Discord doesn't know the app");
        const auto before = std::chrono::steady_clock::now();
        stopDiscord();
        expect(std::chrono::steady_clock::now() - before < 1s, "it stops at once");
    }
    {
        PretendDiscord discord(name + "0");
        startDiscord("12345", name);
        isDiscordDue(true);
        showOnDiscord({"Bayside", ""});
        expect(comesTrue([&] { return discord.hasGuest(); }) && discord.next(), "it can start again");
        discord.write(std::string(8, '\xFF'));
        expect(comesTrue([&] { return !discord.hasGuest(); }), "it goes if what comes makes no sense");
        stopDiscord();
    }
    return finishTest("discord_test");
}
