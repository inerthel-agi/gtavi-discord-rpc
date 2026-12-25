-- Discord Rich Presence In-Game Settings Menu for VISE (`Insert` -> `Extensions & Custom Menus`)
-- Syncs live with `plugins/discord-rpc.asi` and `plugins/discord-rpc.ini` via `vise.storage`.
-- Never modifies `client_id`, art asset keys, or `[names]`.

local ok_bridge, MenuBridge = pcall(require, "menu_bridge")
if not ok_bridge or not MenuBridge then
    if vise and vise.log then
        vise.log("[discord-rpc-menu] menu_bridge.luau not available")
    end
    return
end

local INTERVALS = { 5, 10, 15, 30, 60 }
local MODES = { "playing", "watching", "listening", "competing" }

local state = {
    enabled = true,
    language = "en",
    activity_type = "playing",
    update_interval_sec = 5,
    show_character = true,
    show_vehicle = true,
    show_speed = true,
    show_wanted = true,
    show_location = true,
    show_time_weather = true,
    show_small_image = true,
    seq = 0,
}

local function load_state()
    if not vise or not vise.storage or not vise.storage.get then
        return false
    end
    local ok, saved = pcall(vise.storage.get, "settings")
    if not ok or type(saved) ~= "table" then
        return false
    end
    local changed = false
    local function copy_bool(k: string)
        if type(saved[k]) == "boolean" and saved[k] ~= (state :: any)[k] then
            (state :: any)[k] = saved[k]
            changed = true
        end
    end
    copy_bool("enabled")
    copy_bool("show_character")
    copy_bool("show_vehicle")
    copy_bool("show_speed")
    copy_bool("show_wanted")
    copy_bool("show_location")
    copy_bool("show_time_weather")
    copy_bool("show_small_image")
    if (saved.language == "en" or saved.language == "fr") and saved.language ~= state.language then
        state.language = saved.language
        changed = true
    end
    if (saved.activity_type == "playing" or saved.activity_type == "watching" or saved.activity_type == "listening" or saved.activity_type == "competing")
        and saved.activity_type ~= state.activity_type then
        state.activity_type = saved.activity_type
        changed = true
    end
    if type(saved.update_interval_sec) == "number" then
        local sec = math.floor(saved.update_interval_sec)
        if sec >= 5 and sec <= 300 and sec ~= state.update_interval_sec then
            state.update_interval_sec = sec
            changed = true
        end
    end
    if type(saved.seq) == "number" and saved.seq > state.seq then
        state.seq = math.floor(saved.seq)
    end
    return changed
end

local function save_state()
    state.seq = state.seq + 1
    if vise and vise.storage and vise.storage.set then
        pcall(vise.storage.set, "settings", state)
    end
end

load_state()

local bridge = MenuBridge.new()
local page = bridge:add_menu(
    "discord_rpc",
    "Discord Rich Presence",
    "Configure Discord RPC live (client_id stays locked in discord-rpc.ini)"
)

local function mode_label(): string
    if state.activity_type == "watching" then
        return "Mode: Watching"
    elseif state.activity_type == "listening" then
        return "Mode: Listening"
    elseif state.activity_type == "competing" then
        return "Mode: Competing"
    end
    return "Mode: Playing"
end

local function lang_label(): string
    return "Language: " .. (if state.language == "fr" then "Francais (FR)" else "English (EN)")
end

local function interval_label(): string
    return "Update Interval: " .. tostring(state.update_interval_sec) .. "s"
end

local function refresh_ui()
    page:set_toggle("enabled", state.enabled)
    page:set_label("activity_type", mode_label())
    page:set_label("language", lang_label())
    page:set_label("interval", interval_label())
    page:set_toggle("show_character", state.show_character)
    page:set_toggle("show_vehicle", state.show_vehicle)
    page:set_toggle("show_speed", state.show_speed)
    page:set_toggle("show_wanted", state.show_wanted)
    page:set_toggle("show_location", state.show_location)
    page:set_toggle("show_time_weather", state.show_time_weather)
    page:set_toggle("show_small_image", state.show_small_image)
    bridge:sync(true)
end

page:add_toggle("enabled", "Discord RPC Enabled", "Turn Discord Rich Presence on or off live", state.enabled, function(on: boolean)
    state.enabled = on
    save_state()
end)

page:add_action("activity_type", mode_label(), "Switch Discord status mode: Playing / Watching / Listening / Competing", function()
    local next_mode = MODES[1]
    for i = 1, #MODES do
        if MODES[i] == state.activity_type then
            next_mode = MODES[(i % #MODES) + 1]
            break
        end
    end
    state.activity_type = next_mode
    save_state()
    refresh_ui()
end)

page:add_action("language", lang_label(), "Switch status language between English and French", function()
    state.language = if state.language == "en" then "fr" else "en"
    save_state()
    refresh_ui()
end)

page:add_action("interval", interval_label(), "Cycle minimum seconds between Discord updates (5-60s)", function()
    local next_val = INTERVALS[1]
    for i = 1, #INTERVALS do
        if INTERVALS[i] > state.update_interval_sec then
            next_val = INTERVALS[i]
            break
        end
    end
    state.update_interval_sec = next_val
    save_state()
    refresh_ui()
end)

page:add_toggle("show_character", "Show Character Name", "Display the character you play in Discord details", state.show_character, function(on: boolean)
    state.show_character = on
    save_state()
end)

page:add_toggle("show_vehicle", "Show Vehicle Name", "Display current vehicle name when driving", state.show_vehicle, function(on: boolean)
    state.show_vehicle = on
    save_state()
end)

page:add_toggle("show_speed", "Show Speed (km/h)", "Display driving speed next to vehicle", state.show_speed, function(on: boolean)
    state.show_speed = on
    save_state()
end)

page:add_toggle("show_wanted", "Show Wanted Stars", "Display current wanted level stars", state.show_wanted, function(on: boolean)
    state.show_wanted = on
    save_state()
end)

page:add_toggle("show_location", "Show Location (District / Street)", "Display Leonida district and street name", state.show_location, function(on: boolean)
    state.show_location = on
    save_state()
end)

page:add_toggle("show_time_weather", "Show In-Game Time & Weather", "Display clock and current weather", state.show_time_weather, function(on: boolean)
    state.show_time_weather = on
    save_state()
end)

page:add_toggle("show_small_image", "Show Character Icon", "Requires one art asset per character on Discord (jason, lucia, nicole...)", state.show_small_image, function(on: boolean)
    state.show_small_image = on
    save_state()
end)

page:add_action("reset_defaults", "Reset Display Defaults", "Restore default display toggles (keeps client_id untouched)", function()
    state.enabled = true
    state.language = "en"
    state.activity_type = "playing"
    state.update_interval_sec = 5
    state.show_character = true
    state.show_vehicle = true
    state.show_speed = true
    state.show_wanted = true
    state.show_location = true
    state.show_time_weather = true
    state.show_small_image = true
    save_state()
    refresh_ui()
end)

bridge:sync(true)

local resync_elapsed = 0.0
if vise and vise.on_tick then
    vise.on_tick(function(dt: number)
        bridge:poll()
        if bridge:is_dirty() then
            bridge:sync(false)
        end
        resync_elapsed += (dt or 0)
        if resync_elapsed >= 2.0 then
            resync_elapsed = 0.0
            if load_state() then
                refresh_ui()
            end
        end
    end)
end
