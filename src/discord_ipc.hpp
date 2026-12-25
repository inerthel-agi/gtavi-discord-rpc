#pragma once

// Discord Rich Presence over the local named pipe. No dependency on VISE or on any Discord library.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace drpc {

enum Opcode : std::uint32_t {
    OP_HANDSHAKE = 0,
    OP_FRAME = 1,
    OP_CLOSE = 2,
    OP_PING = 3,
    OP_PONG = 4,
};

struct Frame {
    std::uint32_t opcode = 0;
    std::string payload;
};

inline constexpr std::size_t kMaxPayload = 64 * 1024;

[[nodiscard]] std::string encode_frame(std::uint32_t opcode, std::string_view payload);

enum class Decode { need_more, ok, invalid };
// Moves one complete frame out of the front of `buffer`.
[[nodiscard]] Decode decode_frame(std::string& buffer, Frame& out);

// Quoted JSON string. Invalid UTF-8 becomes U+FFFD, so the result is always valid JSON.
[[nodiscard]] std::string json_string(std::string_view text);
// Cuts to at most `max_bytes` without splitting a UTF-8 sequence.
[[nodiscard]] std::string_view truncate_utf8(std::string_view text, std::size_t max_bytes);

struct Activity {
    std::string details;
    std::string state;
    std::string large_image;
    std::string large_text;
    std::string small_image;
    std::string small_text;
    std::int64_t start = 0; // Unix seconds, 0 = no timer
    int type = 0;           // Discord ActivityType: 0=Playing, 2=Listening, 3=Watching, 5=Competing

    bool operator==(const Activity&) const = default;
};

[[nodiscard]] std::string handshake_json(std::string_view client_id);
// A null `activity` clears the presence.
[[nodiscard]] std::string set_activity_json(const Activity* activity, std::uint32_t pid,
                                            std::string_view nonce);

struct LogLine {
    enum class Level { info, warn, error } level = Level::info;
    std::string text;
};

struct IpcOptions {
    std::string client_id;
    std::wstring pipe_prefix = LR"(\\.\pipe\discord-ipc-)"; // the digits 0 to 9 are appended
    std::chrono::milliseconds min_interval{5000};
    std::chrono::milliseconds backoff_min{2000};
    std::chrono::milliseconds backoff_max{30000};
};

// Shows the activity in every running Discord client, so on two accounts when two clients run.
// Owns the background thread. Every member function is safe to call from the game tick:
// none of them waits for the pipe, except stop() and the destructor.
class DiscordIpc {
public:
    explicit DiscordIpc(IpcOptions options);
    ~DiscordIpc();
    DiscordIpc(const DiscordIpc&) = delete;
    DiscordIpc& operator=(const DiscordIpc&) = delete;

    // Keeps only the latest activity. The thread sends it if it changed and the throttle allows it.
    void set_activity(Activity activity);
    // Applies to the open connection at once, without a new handshake.
    void set_min_interval(std::chrono::milliseconds interval);
    // Messages from the thread. The caller writes them to the host log from its own thread.
    [[nodiscard]] std::vector<LogLine> take_logs();
    // Clears the presence, closes the pipe and joins. Returns within about 3 s in all cases.
    void stop();

private:
    struct Shared;
    std::shared_ptr<Shared> shared_;
    std::thread thread_;
};

} // namespace drpc
