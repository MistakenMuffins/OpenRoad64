#include "discord/discord.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

#include "core/json.hpp"
#include "debug/log.hpp"
#include "discord/local_pipe.hpp"

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr auto TELL_EVERY = 1s;     // the main thread, with isDiscordDue()
constexpr auto LOOK_EVERY = 250ms;  // the thread here, for what is new on either side
constexpr auto CONNECT_EVERY = 15s;
constexpr auto SEND_EVERY = 4s;     // Discord takes five in 20 seconds
constexpr int PIPE_COUNT = 10;

constexpr std::size_t MOST_TEXT_BYTES = 128;  // Discord refuses longer ones,
constexpr std::size_t LEAST_TEXT_BYTES = 2;   // and shorter ones

// A message is its kind, its size and then JSON. Both numbers have four bytes, the lowest first, as on every PC.
static_assert(std::endian::native == std::endian::little);
constexpr std::size_t HEAD_BYTES = 8;
constexpr std::uint32_t MOST_MESSAGE_BYTES = 1024 * 1024;
enum MessageKind : std::uint32_t { HANDSHAKE, FRAME, CLOSE, PING, PONG };

struct Shown {
    DiscordActivity activity;
    std::int64_t since_ms = 0;  // since 1970
    bool operator==(const Shown&) const = default;
};

int processId() {
#ifdef _WIN32
    return _getpid();
#else
    return static_cast<int>(getpid());
#endif
}

Json text(std::string value) { return Json{std::move(value)}; }
Json number(std::int64_t value) { return Json{static_cast<double>(value)}; }

// Never cuts a letter in two.
std::string shortened(std::string text) {
    if (text.size() > MOST_TEXT_BYTES) {
        std::size_t end = MOST_TEXT_BYTES;
        while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) {
            end--;
        }
        text.resize(end);
    }
    return text;
}

std::string activityMessage(const Shown& shown, int message_number) {
    Json::Object activity;
    for (const auto& [name, words] : {std::pair("details", shown.activity.what), std::pair("state", shown.activity.more)}) {
        if (words.size() >= LEAST_TEXT_BYTES) {
            activity.push_back({name, text(shortened(words))});
        }
    }
    activity.push_back({"timestamps", Json{Json::Object{{"start", number(shown.since_ms)}}}});
    return writeJson(Json{Json::Object{{"cmd", text("SET_ACTIVITY")},
                                       {"args", Json{Json::Object{{"pid", number(processId())}, {"activity", Json{std::move(activity)}}}}},
                                       {"nonce", text(std::to_string(message_number))}}});
}

std::string textIn(const Json* json, std::string_view name) {
    const Json* const member = json != nullptr ? json->find(name) : nullptr;
    const std::string* const words = member != nullptr ? member->as<std::string>() : nullptr;
    return words != nullptr ? *words : "";
}

// Only the thread uses it.
class DiscordConnection {
public:
    DiscordConnection(std::string app_id, std::string pipe_name) : m_app_id(std::move(app_id)), m_pipe_name(std::move(pipe_name)) {}

    // Often. Nothing is shown any more once the pipe is closed, so for that it needs no message.
    void update(const std::optional<Shown>& wanted) {
        const Clock::time_point now = Clock::now();
        if (!wanted || m_is_refused) {
            close();
            m_next_connect = {};
            return;
        }
        if (!m_pipe && now >= m_next_connect) {
            m_next_connect = now + CONNECT_EVERY;
            connect();
        }
        if (m_pipe && !listen()) {
            close();
        }
        if (m_pipe && m_is_ready && wanted != m_shown && now >= m_next_send) {
            m_next_send = now + SEND_EVERY;
            m_shown = wanted;
            send(FRAME, activityMessage(*wanted, ++m_messages));
        }
    }

private:
    void connect() {
        for (int i = 0; i < PIPE_COUNT && !m_pipe; i++) {
            m_pipe = LocalPipe::open(m_pipe_name + std::to_string(i));
        }
        if (m_pipe) {
            send(HANDSHAKE, writeJson(Json{Json::Object{{"v", number(1)}, {"client_id", text(m_app_id)}}}));
        }
    }

    void close() {
        m_pipe.reset();
        m_received.clear();
        m_shown.reset();
        m_is_ready = false;
    }

    void send(MessageKind kind, const std::string& words) {
        const std::uint32_t head[] = {kind, static_cast<std::uint32_t>(words.size())};
        static_assert(sizeof(head) == HEAD_BYTES);
        std::string message(HEAD_BYTES, '\0');
        std::memcpy(message.data(), head, HEAD_BYTES);
        if (!m_pipe->write(message + words)) {
            close();
        }
    }

    // False if the connection is of no use any more.
    bool listen() {
        const bool is_there = m_pipe->readWhatIsThere(m_received);  // before it went it may have said why
        while (m_pipe && m_received.size() >= HEAD_BYTES) {
            std::uint32_t head[2];
            std::memcpy(head, m_received.data(), HEAD_BYTES);
            if (head[1] > MOST_MESSAGE_BYTES) {
                return false;
            }
            if (m_received.size() < HEAD_BYTES + head[1]) {
                break;
            }
            const std::string words = m_received.substr(HEAD_BYTES, head[1]);
            m_received.erase(0, HEAD_BYTES + head[1]);
            if (!hear(head[0], words)) {
                return false;
            }
        }
        return is_there;
    }

    bool hear(std::uint32_t kind, const std::string& words) {
        if (kind == PING) {
            send(PONG, words);
            return true;
        }
        std::string error;
        const std::optional<Json> json = parseJson(words, error);
        const Json* const said = json ? &*json : nullptr;
        if (kind == CLOSE) {
            // Before it was ready that is about our app, and won't get better by asking again.
            m_is_refused = !m_is_ready;
            LOG_WARNING("discord", "Discord has ended the connection: {}", textIn(said, "message"));
            return false;
        }
        const std::string event = textIn(said, "evt");
        if (event == "READY") {
            m_is_ready = true;
            LOG_INFO("discord", "connected");
        } else if (event == "ERROR") {
            LOG_WARNING("discord", "Discord doesn't take that: {}", textIn(said->find("data"), "message"));
        }
        return true;
    }

    const std::string m_app_id;
    const std::string m_pipe_name;
    std::unique_ptr<LocalPipe> m_pipe;
    std::string m_received;        // not yet a whole message
    std::optional<Shown> m_shown;  // that Discord has been told on this connection
    Clock::time_point m_next_connect;
    Clock::time_point m_next_send;
    int m_messages = 0;
    bool m_is_ready = false;  // Discord knows our app
    bool m_is_refused = false;
};

std::mutex s_lock;
std::condition_variable s_wake;
std::optional<Shown> s_wanted;  // these two under the lock
bool s_stopping = false;
std::thread s_thread;

// Only the main thread's.
Clock::time_point s_next_due;
bool s_is_on = false;

void run(std::string app_id, std::string pipe_name) {
    nameThisThread("discord");
    DiscordConnection connection(std::move(app_id), std::move(pipe_name));
    std::unique_lock lock(s_lock);
    while (!s_stopping) {
        const std::optional<Shown> wanted = s_wanted;
        lock.unlock();
        connection.update(wanted);
        lock.lock();
        s_wake.wait_for(lock, LOOK_EVERY, [] { return s_stopping; });
    }
}

}  // namespace

void startDiscord(const std::string& app_id, const std::string& pipe_name) {
    if (app_id.empty() || s_thread.joinable()) {
        return;
    }
    s_stopping = false;
    s_wanted.reset();
    s_next_due = {};
    s_is_on = false;
    s_thread = std::thread(run, app_id, pipe_name);
}

void stopDiscord() {
    if (!s_thread.joinable()) {
        return;
    }
    {
        const std::lock_guard guard(s_lock);
        s_stopping = true;
    }
    s_wake.notify_one();
    s_thread.join();
    s_is_on = false;
}

bool isDiscordDue(bool is_on) {
    if (!s_thread.joinable()) {
        return false;
    }
    if (s_is_on && !is_on) {
        const std::lock_guard guard(s_lock);
        s_wanted.reset();
    }
    const Clock::time_point now = Clock::now();
    const bool is_due = is_on && (!s_is_on || now >= s_next_due);
    s_is_on = is_on;
    if (is_due) {
        s_next_due = now + TELL_EVERY;
    }
    return is_due;
}

void showOnDiscord(const DiscordActivity& activity) {
    if (!s_is_on) {
        return;
    }
    const std::lock_guard guard(s_lock);
    if (!s_wanted || s_wanted->activity.what != activity.what) {
        const auto since_1970 = std::chrono::system_clock::now().time_since_epoch();
        s_wanted = Shown{activity, std::chrono::duration_cast<std::chrono::milliseconds>(since_1970).count()};
    }
    s_wanted->activity = activity;
}
