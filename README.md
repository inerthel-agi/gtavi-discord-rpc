# gtavi-discord-rpc

![GTA VI Discord Rich Presence with Jason and Lucia on Vice Beach](docs/readme-banner.jpg)

VISE plugin that shows what you do in GTA VI on your Discord profile: character, vehicle, speed, wanted level, street, district, in-game time and weather. It runs on Windows, in any launcher that loads VISE: VODKA, Vodka Continued, TEQUILA, Larp More Better and others.

## Requirements

To use the plugin:

- GTA VI `1.0.2.1`.
- A launcher with VISE `0.9.7` or later (plugin ABI 1.10) installed. The [VISE README](https://github.com/letilav0/VISE#readme) lists the launchers it supports.
- The Discord desktop application, running on the same PC.
- Windows PowerShell 5.1, for the settings window.

To build it:

- Visual Studio 2022 or its Build Tools, with the C++ x64 tools and CMake 3.24 or later.
- `VISE-Developer-SDK-0.9.7-windows-x64.zip`, extracted into `vise-sdk\`.

## Install

### From the shared zip

Extract `discord-rpc.zip` into the folder that contains `vise_core.dll`. It depends on the launcher:

| Launcher | Folder |
| --- | --- |
| VODKA, Vodka Continued, TEQUILA | The launcher folder. |
| Larp More Better, LarpCity, CNF-Larp | The `bin` folder, next to `larp.exe`. |
| Another launcher | The folder of the `.exe` that runs the game. |

If no folder contains `vise_core.dll`, install VISE first. Larp More Better has an **Install VISE** button.

To update, skip `plugins\discord-rpc.ini`, or it replaces your settings.

### From source

```powershell
.\deploy.ps1 -TargetDir "C:\path\to\launcher"
```

The script finds `vise_core.dll` in that folder or in its `bin` folder. It builds the plugin, runs the tests, then copies the plugin and the contents of `package\`. It copies nothing when a check fails. It never replaces an existing `plugins\discord-rpc.ini`. Close the game first: Windows locks the plugin while the game runs.

Add `-PackageZip` to also write `build\discord-rpc.zip`, with the settings of `package\plugins\discord-rpc.ini`.

To build and run the C++ tests only:

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
.\build\Release\test_ipc.exe
```

## Usage

- In-game: press `F4`, then open **Extensions & Custom Menus > Discord Rich Presence**.
- Outside the game: run `DiscordRPC-Settings.cmd`, in the folder where you extracted the zip. The window is in English or French, like the status.

Both write `plugins\discord-rpc.ini`, and the plugin applies a change within about a second. The window reads the file every 2 seconds, so it follows the in-game menu. It keeps a text that you are editing.

When you switch accounts in Discord, the status moves to the new account. This can take up to 30 seconds after the sign-in. To use two accounts at the same time, run two Discord applications, for example Discord and Discord Canary: the status appears on both. To hide it on one account, turn off activity sharing in the Discord settings of that account.

To show a sample status without the game, with the settings of an ini file:

```powershell
.\build\Release\test_ipc.exe --live <client_id> 15 "C:\path\to\launcher\plugins\discord-rpc.ini"
```

## Configuration

`plugins\discord-rpc.ini`, section `[discord-rpc]`:

| Name | Type | Default | Effect |
| --- | --- | --- | --- |
| `client_id` | 17 to 20 digits | set in `package\plugins\discord-rpc.ini` | ID of the Discord application. The plugin stays idle without it. |
| `enabled` | boolean | `true` | Turns the status on or off. |
| `language` | `en`, `fr` | `en` | Language of the status. |
| `activity_type` | `playing`, `watching`, `listening`, `competing` | `playing` | Verb that Discord shows before the game name. |
| `update_interval_sec` | 5 to 300 | `5` | Minimum time between two updates. |
| `show_character` | boolean | `true` | Name of the character played: Jason, Lucia, or another story character with a swap mod. |
| `show_vehicle` | boolean | `true` | Vehicle name. |
| `show_speed` | boolean | `true` | Speed in km/h. |
| `show_wanted` | boolean | `true` | Wanted stars. |
| `show_location` | boolean | `true` | Street and district. |
| `show_time_weather` | boolean | `true` | In-game time and weather. |
| `show_small_image` | boolean | `true` | Icon of the character played. Needs one image per character in the Discord application, named as in `src/data/character_names.inc`: `jason`, `lucia`, `nicole`... Without the image, Discord shows no icon. |
| `large_image_key` | text | `gtavi_logo` | Name of the large image in the Discord application. |
| `large_image_text` | text | `Grand Theft Auto VI` | Text shown over the large image. |
| `custom_character_name` | text | empty | Replaces the name of any player model other than Jason and Lucia. |

Section `[names]` adds or replaces a character, vehicle or street name, one `0xHASH = Name` per line. With `log_level = debug` in `vise.ini`, `vise.log` lists the hashes that have no name.

## Limitations

- Tested in the game with VODKA and Vodka Continued. TEQUILA loaded an earlier version. The other launchers are not tested.
- A launcher that cannot load VISE cannot load the plugin.
- The in-game menu does not change `client_id`, the image settings or `[names]`. The window shows `client_id` but does not change it.
- The size of the areas around the 26 landmarks is an estimate. A landmark name can appear slightly too early or too late.
- The plugin contains the `discord-rpc.ini` it was built with. If the file is missing, the plugin creates it again with that `client_id`.

## License

MIT, see [LICENSE](LICENSE). It does not cover the images.

- Banner artwork: [Jason and Lucia Beach by Rockstar Games](https://www.rockstargames.com/VI/media/artwork-wallpapers).
- Character models and names: Menyoo's `names.json`. Icon names: [ViceMoji](https://github.com/DogukanUrker/ViceMoji).
- Vehicle names: VISE, MIT. The license is in `src/data/vehicle_names.inc`.
- Street names: DarthPotato/street-names, MIT. The license is in `src/data/street_names.inc`.
- Area reference points: computed from shyncf-source/gta6-runtime-hashes, free to use for modding.
