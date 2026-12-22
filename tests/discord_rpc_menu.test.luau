-- Run by vise-mod-test (VISE SDK), which compiles discord_rpc_menu.luau with the real Luau
-- compiler. A syntax or script error there fails this file.
local T = require("vise_test")

for _, mode in { "playing", "watching", "listening", "competing" } do
    T.test("takes the state written by the plugin and leaves it as it is: " .. mode, function()
        local settings = {
            enabled = false,
            language = "fr",
            activity_type = mode,
            update_interval_sec = 15,
            show_speed = false,
            show_small_image = true,
            seq = 4,
        }
        T.storage_seed("discord_rpc_menu", { settings = settings })
        T.equal(T.reload("discord_rpc_menu"), 1)
        T.wait(2500) -- longer than the menu's 2 s resync
        T.equal((T.storage_read("discord_rpc_menu")).settings, settings)
        T.equal(T.log_count("menu_bridge.luau not available"), 0)
    end)
end
