#include "config.hpp"
#include "discord_ipc.hpp"
#include "game_state.hpp"

#include <vise_game.hpp>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

constexpr double kSamplePeriod = 1.0; // seconds

struct FileStamp {
    bool exists = false;
    std::filesystem::file_time_type mtime{};
    std::uintmax_t size = 0;
    bool operator==(const FileStamp&) const = default;
};

FileStamp file_stamp(const std::filesystem::path& path)
{
    FileStamp s;
    if (path.empty())
        return s;
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) || ec)
        return s;
    s.exists = true;
    s.mtime = std::filesystem::last_write_time(path, ec);
    s.size = std::filesystem::file_size(path, ec);
    return s;
}

struct Plugin {
    vise::Host host;
    vise::game::NativeInvoker inv;
    std::filesystem::path ini_path;
    FileStamp ini_stamp;
    std::filesystem::path menu_path;
    FileStamp menu_stamp;
    std::uint64_t menu_seq = 0;
    drpc::Config config;
    std::string active_client_id;
    std::int64_t session_start = 0;
    double elapsed = kSamplePeriod; // sample on the first tick
    bool failed = false;
    std::unordered_set<std::uint64_t> reported_hashes;
    std::unique_ptr<drpc::DiscordIpc> ipc;
    vise_handle_t tick{};
};

// A raw pointer on purpose: when the process exits without a VISE shutdown, no static destructor
// may touch the thread, which Windows has already killed.
Plugin* g_plugin = nullptr;

void forward_logs(Plugin& plugin)
{
    if (!plugin.ipc)
        return;
    for (const auto& line : plugin.ipc->take_logs()) {
        const auto level = line.level == drpc::LogLine::Level::error  ? VISE_LOG_ERROR
                           : line.level == drpc::LogLine::Level::warn ? VISE_LOG_WARN
                                                                      : VISE_LOG_INFO;
        plugin.host.log(level, "[discord-rpc] " + line.text);
    }
}

void write_menu_state(Plugin& plugin)
{
    if (plugin.menu_path.empty())
        return;
    std::error_code ec;
    std::filesystem::create_directories(plugin.menu_path.parent_path(), ec);
    const std::filesystem::path tmp = plugin.menu_path.wstring() + L".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out || !(out << drpc::menu_state_json(plugin.config, plugin.menu_seq)).flush())
            return;
    }
    std::filesystem::rename(tmp, plugin.menu_path, ec);
    if (ec) {
        ec.clear();
        std::filesystem::copy_file(tmp, plugin.menu_path,
                                   std::filesystem::copy_options::overwrite_existing, ec);
        std::filesystem::remove(tmp, ec);
    }
    plugin.menu_stamp = file_stamp(plugin.menu_path);
}

void reconcile_ipc(Plugin& plugin)
{
    const bool should_run = plugin.config.enabled && drpc::valid_client_id(plugin.config.client_id);
    if (!should_run) {
        if (plugin.ipc) {
            plugin.ipc->stop();
            forward_logs(plugin);
            plugin.ipc.reset();
            plugin.active_client_id.clear();
            plugin.host.log(VISE_LOG_INFO, "[discord-rpc] paused (disabled or missing client_id)");
        }
        return;
    }
    const std::chrono::seconds interval(plugin.config.update_interval_sec);
    if (plugin.ipc && plugin.active_client_id == plugin.config.client_id) {
        plugin.ipc->set_min_interval(interval);
        return;
    }
    if (plugin.ipc) {
        plugin.ipc->stop();
        forward_logs(plugin);
        plugin.ipc.reset();
    }
    drpc::IpcOptions options;
    options.client_id = plugin.config.client_id;
    options.min_interval = interval;
    plugin.ipc = std::make_unique<drpc::DiscordIpc>(std::move(options));
    plugin.active_client_id = plugin.config.client_id;
    plugin.host.log(VISE_LOG_INFO, "[discord-rpc] active");
}

void poll_config_changes(Plugin& plugin)
{
    // 1. External edit of plugins/discord-rpc.ini (e.g. out-of-game Settings app or Notepad)
    const FileStamp current_ini = file_stamp(plugin.ini_path);
    if (current_ini.exists && current_ini != plugin.ini_stamp) {
        plugin.ini_stamp = current_ini;
        std::vector<std::string> warnings;
        drpc::Config reloaded = drpc::load_config(plugin.ini_path, warnings);
        for (const auto& warning : warnings)
            plugin.host.log(VISE_LOG_WARN, "[discord-rpc] " + warning);
        if (reloaded != plugin.config) {
            plugin.config = std::move(reloaded);
            plugin.host.log(VISE_LOG_INFO, "[discord-rpc] reloaded discord-rpc.ini");
            reconcile_ipc(plugin);
            write_menu_state(plugin);
        }
    }

    // 2. In-game VISE Menu edit (scripts/.data/discord_rpc_menu.json)
    const FileStamp current_menu = file_stamp(plugin.menu_path);
    if (current_menu.exists && current_menu != plugin.menu_stamp) {
        plugin.menu_stamp = current_menu;
        std::ifstream file(plugin.menu_path, std::ios::binary);
        if (file) {
            const std::string text{std::istreambuf_iterator<char>(file), {}};
            drpc::Config updated = plugin.config;
            std::uint64_t seq = 0;
            if (drpc::apply_menu_json(text, updated, seq) && seq > plugin.menu_seq) {
                plugin.menu_seq = seq;
                if (updated != plugin.config) {
                    plugin.config = std::move(updated);
                    if (drpc::save_config(plugin.ini_path, plugin.config))
                        plugin.ini_stamp = file_stamp(plugin.ini_path);
                    plugin.host.log(VISE_LOG_INFO, "[discord-rpc] settings updated from in-game menu");
                    reconcile_ipc(plugin);
                }
            }
        }
    }
}

void report_unknown(Plugin& plugin, const char* kind, std::uint64_t hash, std::string_view name)
{
    if (hash == 0 || !name.empty() || !plugin.reported_hashes.insert(hash).second)
        return;
    char text[128];
    std::snprintf(text, sizeof(text), "[discord-rpc] unnamed %s 0x%llX: add it to [names]", kind,
                  static_cast<unsigned long long>(hash));
    plugin.host.log(VISE_LOG_DEBUG, text);
}

void VISE_CALL on_tick(void* user, double dt_seconds)
{
    Plugin& plugin = *static_cast<Plugin*>(user);
    plugin.elapsed += dt_seconds;
    if (plugin.failed || plugin.elapsed < kSamplePeriod)
        return;
    plugin.elapsed = 0.0;
    try {
        poll_config_changes(plugin);
        if (!plugin.ipc)
            return;
        forward_logs(plugin);
        const drpc::Snapshot snapshot = drpc::read_snapshot(plugin.inv);
        report_unknown(plugin, "player model", snapshot.player_model,
                       drpc::character_name(snapshot.player_model, plugin.config));
        report_unknown(plugin, "vehicle model", snapshot.vehicle_model,
                       drpc::vehicle_name(snapshot.vehicle_model, plugin.config));
        report_unknown(plugin, "street", snapshot.street_hash,
                       drpc::street_name(snapshot.street_hash, plugin.config));
        plugin.ipc->set_activity(
            drpc::format_activity(snapshot, plugin.config, plugin.session_start));
    } catch (...) {
        plugin.failed = true; // one message, not one per second
        plugin.host.log(VISE_LOG_ERROR, "[discord-rpc] unexpected error, presence updates stopped");
    }
}

std::filesystem::path module_path()
{
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&g_plugin), &module))
        return {};
    std::wstring path(32768, L'\0'); // the longest path Windows allows
    path.resize(GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size())));
    return path;
}

vise_status_t start(vise::Host host)
{
    auto plugin = std::make_unique<Plugin>();
    plugin->host = host;
    plugin->inv.bind(host);
    plugin->session_start = std::time(nullptr);

    plugin->ini_path = drpc::config_path(module_path());
    plugin->menu_path = drpc::menu_state_path(plugin->ini_path);

    std::vector<std::string> warnings;
    plugin->config = drpc::load_config(plugin->ini_path, warnings);
    plugin->ini_stamp = file_stamp(plugin->ini_path);
    for (const auto& warning : warnings)
        host.log(VISE_LOG_WARN, "[discord-rpc] " + warning);

    write_menu_state(*plugin);

    if (!plugin->config.enabled) {
        host.log(VISE_LOG_INFO, "[discord-rpc] disabled in discord-rpc.ini (hot-reload active)");
    } else if (!drpc::valid_client_id(plugin->config.client_id)) {
        host.log(VISE_LOG_WARN, "[discord-rpc] idle: set client_id in plugins/discord-rpc.ini "
                                "(17 to 20 digits, from the Discord Developer Portal)");
    } else {
        reconcile_ipc(*plugin);
    }

    if (const auto status = host.register_tick(on_tick, plugin.get(), &plugin->tick);
        status != VISE_OK)
        return status; // ~DiscordIpc stops the thread
    g_plugin = plugin.release();
    host.log(VISE_LOG_INFO, "[discord-rpc] started (live hot-reload enabled)");
    return VISE_OK;
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info)
{
    const vise::Host api(host);
    if (const auto status = api.check(); status != VISE_OK)
        return status;
    if (g_plugin)
        return VISE_ERR_ALREADY_REGISTERED;
    if (!api.has_capability("script_tick"))
        return VISE_ERR_NOT_SUPPORTED;
    if (const auto status = vise::fill_info(info, "Discord Rich Presence", "1.3.0", "discord-rpc");
        status != VISE_OK)
        return status;
    try {
        return start(api);
    } catch (...) {
        api.log(VISE_LOG_ERROR, "[discord-rpc] could not start");
        return VISE_ERR_INTERNAL;
    }
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host)
{
    if (!g_plugin || g_plugin->host.get() != host)
        return;
    const std::unique_ptr<Plugin> plugin(std::exchange(g_plugin, nullptr));
    (void)plugin->host.unregister_tick(plugin->tick);
    if (plugin->ipc) {
        plugin->ipc->stop();
        try {
            forward_logs(*plugin);
        } catch (...) {
            // Out of memory: only log lines are lost.
        }
    }
    plugin->host.log(VISE_LOG_INFO, "[discord-rpc] stopped");
}
