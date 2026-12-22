#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace drpc {

enum class Language { en, fr };
enum class ActivityType { playing = 0, listening = 2, watching = 3, competing = 5 };

struct Config {
    std::string client_id;
    bool enabled = true;
    Language language = Language::en;
    ActivityType activity_type = ActivityType::playing;
    int update_interval_sec = 5;

    bool show_character = true;
    bool show_vehicle = true;
    bool show_speed = true;
    bool show_wanted = true;
    bool show_location = true;
    bool show_time_weather = true;
    bool show_small_image = false; // needs the art assets "jason" and "lucia"

    std::string large_image_key = "gtavi_logo";
    std::string large_image_text = "Grand Theft Auto VI";
    std::string custom_character_name;

    // [names]: vehicle model hash (64-bit) or street hash (32-bit) -> text.
    std::unordered_map<std::uint64_t, std::string> names;

    bool operator==(const Config&) const = default;
};

// Invalid values keep their default and add one line to `warnings`.
[[nodiscard]] Config parse_config(std::string_view text, std::vector<std::string>& warnings);
// Creates the file with the default contents if it does not exist.
[[nodiscard]] Config load_config(const std::filesystem::path& path,
                                 std::vector<std::string>& warnings);
[[nodiscard]] bool valid_client_id(std::string_view id);
// Where discord-rpc.ini belongs for a plugin module loaded from `module`.
[[nodiscard]] std::filesystem::path config_path(const std::filesystem::path& module);
// Where the companion VISE Luau menu stores its state JSON (`scripts/.data/discord_rpc_menu.json`).
[[nodiscard]] std::filesystem::path menu_state_path(const std::filesystem::path& ini_path);

[[nodiscard]] std::string serialize_config(const Config& config);
bool save_config(const std::filesystem::path& path, const Config& config);

[[nodiscard]] std::string menu_state_json(const Config& config, std::uint64_t seq);
// Applies in-game menu toggles/language/mode/interval without touching client_id, assets, or [names].
[[nodiscard]] bool apply_menu_json(std::string_view json, Config& config, std::uint64_t& out_seq);

} // namespace drpc
