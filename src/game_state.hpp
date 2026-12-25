#pragma once

#include "config.hpp"
#include "discord_ipc.hpp"

#include <vise_game.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace drpc {

enum class Character { unknown, jason, lucia };

// Plain values only: no entity handle or game pointer outlives the tick that read it.
struct Snapshot {
    bool in_game = false;
    Character character = Character::unknown;
    std::uint64_t player_model = 0;
    bool custom_model = false; // neither Jason nor Lucia
    bool dead = false;
    bool in_vehicle = false;
    std::uint64_t vehicle_model = 0;
    float speed_mps = 0.0f;
    int wanted = 0;
    std::optional<std::pair<float, float>> position; // x, y
    std::uint32_t street_hash = 0;
    std::optional<std::pair<int, int>> clock; // hours, minutes
    std::uint32_t weather_hash = 0;
};

// Call only from a VISE tick callback.
[[nodiscard]] Snapshot read_snapshot(const vise::game::NativeInvoker& inv);

[[nodiscard]] Activity format_activity(const Snapshot& snapshot, const Config& config,
                                       std::int64_t session_start);

// Empty when the hash is unknown.
[[nodiscard]] std::string_view character_name(std::uint64_t model, const Config& config);
[[nodiscard]] std::string_view vehicle_name(std::uint64_t model, const Config& config);
[[nodiscard]] std::string_view street_name(std::uint32_t hash, const Config& config);

// "Ocean Beach, Vice City". Only the region far from any known place, empty outside the map.
[[nodiscard]] std::string place_name(float x, float y, Language language);

} // namespace drpc
