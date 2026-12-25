#include "discord_ipc.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <utility>

namespace drpc {

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr std::size_t kHeaderSize = 8;
constexpr DWORD kWriteTimeoutMs = 500;
constexpr DWORD kStopTimeoutMs = 3000; // enough for two hung clients, two writes each
constexpr auto kReadyTimeout = 5s;
constexpr std::size_t kMaxLogs = 64;
constexpr int kPipeCount = 10; // each running Discord client takes the first free pipe

void put_u32(std::string& out, std::uint32_t value)
{
    for (int shift = 0; shift < 32; shift += 8)
        out += static_cast<char>((value >> shift) & 0xFFu);
}

std::uint32_t get_u32(const std::string& in, std::size_t at)
{
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i)
        value |= static_cast<std::uint32_t>(static_cast<unsigned char>(in[at + i])) << (8 * i);
    return value;
}

// Length of the valid UTF-8 sequence at `at`, or 0 (overlong, surrogate, truncated, > U+10FFFF).
std::size_t utf8_length(std::string_view s, std::size_t at)
{
    const auto byte = [&](std::size_t i) -> unsigned {
        return at + i < s.size() ? static_cast<unsigned char>(s[at + i]) : 0u;
    };
    const auto tail = [&](std::size_t i) { return (byte(i) & 0xC0u) == 0x80u; };
    const unsigned a = byte(0);
    const unsigned b = byte(1);
    if (a < 0x80u)
        return 1;
    if (a >= 0xC2u && a <= 0xDFu)
        return tail(1) ? 2 : 0;
    if (a >= 0xE0u && a <= 0xEFu) {
        if (!tail(1) || !tail(2) || (a == 0xE0u && b < 0xA0u) || (a == 0xEDu && b > 0x9Fu))
            return 0;
        return 3;
    }
    if (a >= 0xF0u && a <= 0xF4u) {
        if (!tail(1) || !tail(2) || !tail(3) || (a == 0xF0u && b < 0x90u) ||
            (a == 0xF4u && b > 0x8Fu))
            return 0;
        return 4;
    }
    return 0;
}

// Appends "key":"value", and skips values Discord rejects: fewer than 2 characters, not bytes.
void put_field(std::string& out, std::string_view key, std::string_view value,
               std::size_t max_bytes)
{
    value = truncate_utf8(value, max_bytes);
    const auto characters = std::count_if(value.begin(), value.end(), [](char c) {
        return (static_cast<unsigned char>(c) & 0xC0) != 0x80; // not a UTF-8 continuation byte
    });
    if (characters < 2)
        return;
    out += json_string(key);
    out += ':';
    out += json_string(value);
    out += ',';
}

} // namespace

std::string encode_frame(std::uint32_t opcode, std::string_view payload)
{
    std::string out;
    out.reserve(kHeaderSize + payload.size());
    put_u32(out, opcode);
    put_u32(out, static_cast<std::uint32_t>(payload.size()));
    out += payload;
    return out;
}

Decode decode_frame(std::string& buffer, Frame& out)
{
    if (buffer.size() < kHeaderSize)
        return Decode::need_more;
    const std::size_t length = get_u32(buffer, 4);
    if (length > kMaxPayload)
        return Decode::invalid;
    if (buffer.size() < kHeaderSize + length)
        return Decode::need_more;
    out.opcode = get_u32(buffer, 0);
    out.payload = buffer.substr(kHeaderSize, length);
    buffer.erase(0, kHeaderSize + length);
    return Decode::ok;
}

std::string json_string(std::string_view text)
{
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out = "\"";
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t length = utf8_length(text, i);
        if (length == 0) {
            out += "\xEF\xBF\xBD"; // U+FFFD
            ++i;
            continue;
        }
        const char c = text[i];
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (length == 1 && static_cast<unsigned char>(c) < 0x20u) {
            out += "\\u00";
            out += kHex[(c >> 4) & 0xF];
            out += kHex[c & 0xF];
        } else {
            out += text.substr(i, length);
        }
        i += length;
    }
    out += '"';
    return out;
}

std::string_view truncate_utf8(std::string_view text, std::size_t max_bytes)
{
    if (text.size() <= max_bytes)
        return text;
    while (max_bytes > 0 && (static_cast<unsigned char>(text[max_bytes]) & 0xC0u) == 0x80u)
        --max_bytes;
    return text.substr(0, max_bytes);
}

std::string handshake_json(std::string_view client_id)
{
    return "{\"v\":1,\"client_id\":" + json_string(client_id) + "}";
}

std::string set_activity_json(const Activity* activity, std::uint32_t pid, std::string_view nonce)
{
    std::string out = "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":" + std::to_string(pid) +
                      ",\"activity\":";
    if (activity) {
        out += "{\"type\":" + std::to_string(activity->type) + ",";
        put_field(out, "details", activity->details, 128);
        put_field(out, "state", activity->state, 128);
        if (activity->start > 0)
            out += "\"timestamps\":{\"start\":" + std::to_string(activity->start) + "},";
        std::string assets;
        put_field(assets, "large_image", activity->large_image, 256);
        put_field(assets, "large_text", activity->large_text, 128);
        put_field(assets, "small_image", activity->small_image, 256);
        put_field(assets, "small_text", activity->small_text, 128);
        if (!assets.empty()) {
            assets.pop_back(); // trailing comma
            out += "\"assets\":{" + assets + "},";
        }
        out += "\"instance\":false}";
    } else {
        out += "null";
    }
    out += "},\"nonce\":" + json_string(nonce) + "}";
    return out;
}

struct DiscordIpc::Shared {
    explicit Shared(IpcOptions o) : options(std::move(o)), min_interval(options.min_interval) {}

    const IpcOptions options;
    std::mutex mutex; // guards everything below; never held during pipe I/O
    std::condition_variable wake;
    bool stopping = false;
    std::optional<Activity> wanted;
    std::chrono::milliseconds min_interval;
    std::vector<LogLine> logs;

    void log(LogLine::Level level, std::string text)
    {
        const std::lock_guard lock(mutex);
        if (logs.size() < kMaxLogs)
            logs.push_back({level, std::move(text)});
    }

    void run();
};

namespace {

// The connection to one pipe, used only by the background thread. Every wait has a time limit.
template <class Log>
class Connection {
public:
    Connection(int pipe, Log log) : number_(std::to_string(pipe)), log_(std::move(log)) {}
    ~Connection()
    {
        close();
        if (event_)
            CloseHandle(event_);
    }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    [[nodiscard]] bool is_open() const { return pipe_ != INVALID_HANDLE_VALUE; }
    [[nodiscard]] bool ready() const { return ready_; }
    // The last open() found no Discord client on this pipe.
    [[nodiscard]] bool absent() const { return absent_; }

    bool open(const IpcOptions& options)
    {
        if (!event_)
            event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!event_)
            return false;
        const std::wstring name = options.pipe_prefix + std::wstring(number_.begin(), number_.end());
        // Identification level: a fake server on this pipe name cannot act as the user.
        pipe_ = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION,
                            nullptr);
        absent_ = !is_open();
        if (absent_)
            return false;
        opened_at_ = Clock::now();
        return send(OP_HANDSHAKE, handshake_json(options.client_id));
    }

    void close()
    {
        if (is_open())
            CloseHandle(pipe_);
        pipe_ = INVALID_HANDLE_VALUE;
        ready_ = false;
        rx_.clear();
    }

    // Discord needs each frame in a single write.
    bool send(std::uint32_t opcode, std::string_view payload)
    {
        std::string frame = encode_frame(opcode, payload);
        DWORD done = 0;
        return transfer(true, frame.data(), static_cast<DWORD>(frame.size()), done) &&
               done == frame.size();
    }

    // Handles everything Discord has sent. Returns false when the connection is unusable.
    bool pump()
    {
        // The bound keeps a flooding peer from delaying stop().
        for (int i = 0; i < 64; ++i) {
            DWORD available = 0;
            if (!PeekNamedPipe(pipe_, nullptr, 0, nullptr, &available, nullptr)) {
                log(LogLine::Level::info, "Discord connection lost; reconnecting");
                return false;
            }
            if (available == 0)
                break;
            char chunk[4096];
            DWORD done = 0;
            if (!transfer(false, chunk, std::min<DWORD>(available, sizeof(chunk)), done))
                return false;
            rx_.append(chunk, done);
            Frame frame;
            Decode result = Decode::need_more;
            while ((result = decode_frame(rx_, frame)) == Decode::ok) {
                if (!handle(frame))
                    return false;
            }
            if (result == Decode::invalid) {
                log(LogLine::Level::warn, "Discord sent an invalid frame; reconnecting");
                return false;
            }
        }
        if (!ready_ && Clock::now() - opened_at_ > kReadyTimeout) {
            log(LogLine::Level::warn, "Discord did not answer the handshake; retrying");
            return false;
        }
        return true;
    }

private:
    // Drops a line equal to the previous one, so that retries do not flood vise.log.
    void log(LogLine::Level level, std::string text)
    {
        text += " (pipe " + number_ + ")";
        if (text == last_log_)
            return;
        last_log_ = text;
        log_(level, std::move(text));
    }

    bool transfer(bool write, char* data, DWORD size, DWORD& done)
    {
        OVERLAPPED overlapped{};
        overlapped.hEvent = event_;
        const BOOL started = write ? WriteFile(pipe_, data, size, nullptr, &overlapped)
                                   : ReadFile(pipe_, data, size, nullptr, &overlapped);
        if (!started && GetLastError() != ERROR_IO_PENDING)
            return false;
        if (GetOverlappedResultEx(pipe_, &overlapped, &done, kWriteTimeoutMs, FALSE))
            return true;
        // The kernel uses `overlapped` and `data` until the cancelled operation completes.
        CancelIoEx(pipe_, &overlapped);
        GetOverlappedResult(pipe_, &overlapped, &done, TRUE);
        return false;
    }

    bool handle(const Frame& frame)
    {
        const auto has = [&](std::string_view text) {
            return frame.payload.find(text) != std::string::npos;
        };
        const auto excerpt = [&] { return std::string(truncate_utf8(frame.payload, 300)); };
        switch (frame.opcode) {
        case OP_PING:
            return send(OP_PONG, frame.payload);
        case OP_CLOSE:
            // An account switch closes every connection with code 1000, and so does each new
            // connection until the next account is signed in.
            if (has("\"code\":1000,"))
                log(LogLine::Level::info, "Discord account signed out or switched; reconnecting");
            else
                log(LogLine::Level::warn, "Discord refused the connection: " + excerpt());
            return false;
        case OP_FRAME:
            // Quotes inside JSON strings are escaped, so these patterns only match real fields.
            // The READY payload holds the user's account details: never log it.
            if (!ready_ && has("\"evt\":\"READY\"")) {
                ready_ = true;
                log(LogLine::Level::info, "connected to Discord");
            } else if (has("\"evt\":\"ERROR\"")) {
                log(LogLine::Level::warn, "Discord rejected the presence: " + excerpt());
            }
            return true;
        default:
            return true;
        }
    }

    const std::string number_;
    Log log_;
    std::string last_log_;
    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    HANDLE event_ = nullptr;
    bool absent_ = false;
    bool ready_ = false;
    Clock::time_point opened_at_{};
    std::string rx_;
};

// Two clients can run at once, each with its own account: Discord and Discord Canary, for example.
// Each has its own retry delay, so that one that hangs or is signed out does not stop the other.
template <class Log>
struct Client {
    Client(int pipe, Log log, std::chrono::milliseconds delay)
        : connection(pipe, std::move(log)), backoff(delay)
    {
    }

    Connection<Log> connection;
    std::chrono::milliseconds backoff;
    Clock::time_point next_try{};
    std::optional<Clock::time_point> last_send;
    std::optional<Activity> sent; // what this client currently shows
};

} // namespace

void DiscordIpc::Shared::run()
{
    const auto logger = [this](LogLine::Level level, std::string text) {
        log(level, std::move(text));
    };
    std::deque<Client<decltype(logger)>> clients; // a deque never moves its elements
    for (int pipe = 0; pipe < kPipeCount; ++pipe)
        clients.emplace_back(pipe, logger, options.backoff_min);

    const std::uint32_t pid = GetCurrentProcessId();
    unsigned sequence = 0;
    const auto send_activity = [&](auto& client, const Activity* activity) {
        const std::string nonce = std::to_string(pid) + "-" + std::to_string(++sequence);
        return client.connection.send(OP_FRAME, set_activity_json(activity, pid, nonce));
    };
    bool was_absent = false;

    std::unique_lock lock(mutex);
    const auto is_stopping = [this] { return stopping; };
    while (!stopping) {
        const std::optional<Activity> next = wanted;
        const auto interval = min_interval;
        lock.unlock();

        std::chrono::milliseconds pause = 250ms;
        for (auto& client : clients) {
            auto& connection = client.connection;
            if (!connection.is_open() && Clock::now() < client.next_try)
                continue;
            bool alive = connection.is_open() || connection.open(options);
            alive = alive && connection.pump();
            if (alive && connection.ready()) {
                client.backoff = options.backoff_min;
                if (next && next != client.sent &&
                    (!client.last_send || Clock::now() - *client.last_send >= interval)) {
                    alive = send_activity(client, &*next);
                    client.sent = next;
                    client.last_send = Clock::now();
                }
            }
            if (!alive) {
                connection.close();
                client.sent.reset(); // send again after the reconnection
                if (connection.absent())
                    client.backoff = options.backoff_min; // looking for a pipe disturbs nobody
                client.next_try = Clock::now() + client.backoff;
                client.backoff = std::min(client.backoff * 2, options.backoff_max);
            } else if (!connection.ready()) {
                pause = 50ms;
            }
        }
        const bool absent = std::all_of(clients.begin(), clients.end(), [](const auto& client) {
            return client.connection.absent();
        });
        if (absent && !was_absent)
            log(LogLine::Level::info, "Discord is not running; retrying in the background");
        was_absent = absent;

        lock.lock();
        wake.wait_for(lock, pause, is_stopping);
    }
    lock.unlock();

    for (auto& client : clients) {
        if (!client.connection.ready())
            continue;
        if (client.sent && !send_activity(client, nullptr))
            continue; // it hangs: closing the pipe also clears the presence
        client.connection.send(OP_CLOSE, "{}");
    }
}

DiscordIpc::DiscordIpc(IpcOptions options)
    : shared_(std::make_shared<Shared>(std::move(options)))
{
    // The thread co-owns its state, and the CRT keeps this module loaded while the thread runs.
    thread_ = std::thread([shared = shared_]() noexcept {
        try {
            shared->run();
        } catch (...) {
            // Out of memory: the presence stops, the game does not.
        }
    });
}

DiscordIpc::~DiscordIpc()
{
    stop();
}

void DiscordIpc::set_activity(Activity activity)
{
    const std::lock_guard lock(shared_->mutex);
    shared_->wanted = std::move(activity);
}

void DiscordIpc::set_min_interval(std::chrono::milliseconds interval)
{
    const std::lock_guard lock(shared_->mutex);
    shared_->min_interval = interval;
}

std::vector<LogLine> DiscordIpc::take_logs()
{
    const std::lock_guard lock(shared_->mutex);
    return std::exchange(shared_->logs, {});
}

void DiscordIpc::stop()
{
    if (!thread_.joinable())
        return;
    {
        const std::lock_guard lock(shared_->mutex);
        shared_->stopping = true;
    }
    shared_->wake.notify_all();
    // A thread cannot finish exiting while our caller holds the loader lock, so a plain join()
    // could wait forever there. Detaching is safe: see the constructor.
    if (WaitForSingleObject(thread_.native_handle(), kStopTimeoutMs) == WAIT_OBJECT_0)
        thread_.join();
    else
        thread_.detach();
}

} // namespace drpc
