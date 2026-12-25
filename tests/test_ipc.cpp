// Self-contained tests: no game needed, and no Discord needed except with --live.
//   test_ipc    run every test
//   test_ipc --live <client_id> [seconds] [discord-rpc.ini]
//               show a sample presence in the running Discord client, with the settings of that ini

#include "config.hpp"
#include "default_ini.hpp"
#include "discord_ipc.hpp"
#include "game_state.hpp"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>

using namespace drpc;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

namespace {

int g_failures = 0;

void check(bool ok, const char* expression, int line)
{
    if (ok)
        return;
    ++g_failures;
    std::printf("FAILED line %d: %s\n", line, expression);
}
#define CHECK(expression) check((expression), #expression, __LINE__)

void check_text(std::string_view actual, std::string_view expected, int line)
{
    if (actual == expected)
        return;
    ++g_failures;
    std::printf("FAILED line %d:\n  expected: %.*s\n  actual:   %.*s\n", line,
                static_cast<int>(expected.size()), expected.data(), static_cast<int>(actual.size()),
                actual.data());
}
#define CHECK_TEXT(actual, expected) check_text((actual), (expected), __LINE__)

void test_framing()
{
    using namespace std::string_literals;
    CHECK(encode_frame(OP_FRAME, "{}") == "\x01\0\0\0\x02\0\0\0{}"s);
    CHECK(encode_frame(OP_CLOSE, std::string(0x1234, 'x')).substr(0, 8) == "\x02\0\0\0\x34\x12\0\0"s);

    const std::string stream = encode_frame(OP_HANDSHAKE, "first") + encode_frame(OP_PING, "");
    std::string buffer;
    std::vector<Frame> frames;
    for (const char c : stream) { // one byte at a time: the worst fragmentation
        buffer += c;
        Frame frame;
        if (decode_frame(buffer, frame) == Decode::ok)
            frames.push_back(frame);
    }
    CHECK(frames.size() == 2 && buffer.empty());
    CHECK(frames[0].opcode == OP_HANDSHAKE && frames[0].payload == "first");
    CHECK(frames[1].opcode == OP_PING && frames[1].payload.empty());

    std::string oversized = "\x01\0\0\0\xFF\xFF\xFF\xFF"s;
    Frame frame;
    CHECK(decode_frame(oversized, frame) == Decode::invalid);
}

void test_json()
{
    using namespace std::string_literals;
    CHECK_TEXT(json_string("a\"b\\c\n\x01\x1f/"), R"("a\"b\\c\u000a\u0001\u001f/")");
    CHECK_TEXT(json_string("nul\0!"s), R"("nul\u0000!")");
    CHECK_TEXT(json_string("Côte ★ 🚗"), "\"Côte ★ 🚗\"");
    CHECK_TEXT(json_string("\xC3"), "\"\xEF\xBF\xBD\"");                 // truncated
    CHECK_TEXT(json_string("\xC0\xAF"), "\"\xEF\xBF\xBD\xEF\xBF\xBD\""); // overlong
    CHECK_TEXT(json_string("\xED\xA0\x80"),
               "\"\xEF\xBF\xBD\xEF\xBF\xBD\xEF\xBF\xBD\""); // surrogate
    CHECK_TEXT(json_string("\xF4\x90\x80\x80").substr(0, 4), "\"\xEF\xBF\xBD"); // > U+10FFFF
    CHECK_TEXT(truncate_utf8("ab★", 4), "ab");
    CHECK_TEXT(truncate_utf8("ab★", 5), "ab★");

    CHECK_TEXT(handshake_json("123"), R"({"v":1,"client_id":"123"})");
    CHECK_TEXT(set_activity_json(nullptr, 7, "n"),
               R"({"cmd":"SET_ACTIVITY","args":{"pid":7,"activity":null},"nonce":"n"})");
    const Activity full{"De \"tails\"", "État", "big", "Big", "small", "Small", 1700000000, 3};
    CHECK_TEXT(set_activity_json(&full, 7, "7-1"),
               R"({"cmd":"SET_ACTIVITY","args":{"pid":7,"activity":{"type":3,"details":"De \"tails\"",)"
               R"("state":"État","timestamps":{"start":1700000000},"assets":{"large_image":"big",)"
               R"("large_text":"Big","small_image":"small","small_text":"Small"},)"
               R"("instance":false}},"nonce":"7-1"})");
    const Activity tiny{"x", "", "", "", "", "", 0}; // Discord rejects one-character fields
    CHECK_TEXT(
        set_activity_json(&tiny, 7, "n"),
        R"({"cmd":"SET_ACTIVITY","args":{"pid":7,"activity":{"type":0,"instance":false}},"nonce":"n"})");
    // The limit is in characters: one star is 3 bytes, but still one character.
    const Activity star{"é", "★", "", "", "", "", 0};
    CHECK(set_activity_json(&star, 7, "n") == set_activity_json(&tiny, 7, "n"));
    const Activity stars{"éa", "★★", "", "", "", "", 0};
    CHECK_TEXT(set_activity_json(&stars, 7, "n"),
               R"({"cmd":"SET_ACTIVITY","args":{"pid":7,"activity":{"type":0,"details":"éa","state":"★★",)"
               R"("instance":false}},"nonce":"n"})");
}

void test_config()
{
    std::vector<std::string> warnings;
    // The shipped ini may carry the user's application ID; the rest must match the defaults.
    const Config shipped = parse_config(kDefaultIni, warnings);
    Config expected;
    expected.client_id = shipped.client_id;
    CHECK(shipped == expected);
    CHECK(shipped.client_id.empty() || valid_client_id(shipped.client_id));
    CHECK(warnings.empty());
    CHECK(shipped.language == Language::en && shipped.show_small_image);

    const Config c = parse_config("\xEF\xBB\xBF[discord-rpc]\r\n Client_ID = 123456789012345678 \r\n"
                                  "language=FR\r\nupdate_interval_sec=1\r\nshow_speed=off\r\n"
                                  "show_small_image=false\r\n"
                                  "large_image_text = Été = chaud\r\n[names]\r\n0xAbC = Rue #1",
                                  warnings);
    CHECK(warnings.empty());
    CHECK(c.client_id == "123456789012345678" && valid_client_id(c.client_id));
    CHECK(c.language == Language::fr && c.update_interval_sec == 5 && !c.show_speed);
    CHECK(!c.show_small_image);
    CHECK_TEXT(c.large_image_text, "Été = chaud");
    CHECK(c.names.at(0xABC) == "Rue #1");

    CHECK(parse_config("enabled=maybe\nlanguage=de\nupdate_interval_sec=5s\nfoo=1\nbar\n[names]\n12=x",
                       warnings) == Config{});
    CHECK(warnings.size() == 6);
    CHECK(!valid_client_id("") && !valid_client_id("12345678901234567x"));

    CHECK(config_path(L"C:\\g\\plugins\\discord-rpc.asi") == L"C:\\g\\plugins\\discord-rpc.ini");
    CHECK(config_path(L"C:\\g\\plugins\\.vise-hot\\discord-rpc.3.99.asi") ==
          L"C:\\g\\plugins\\discord-rpc.ini");

    const auto folder = std::filesystem::temp_directory_path() /
                        (L"drpc-test-é-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directory(folder);
    warnings.clear();
    CHECK(load_config(folder / "discord-rpc.ini", warnings) == shipped);
    CHECK(std::filesystem::file_size(folder / "discord-rpc.ini") == std::strlen(kDefaultIni));
    std::ofstream(folder / "discord-rpc.ini") << "language = fr";
    CHECK(load_config(folder / "discord-rpc.ini", warnings).language == Language::fr);
    CHECK(warnings.empty());

    // Round-trip save_config + menu JSON sync (client_id and [names] must stay untouched).
    CHECK(menu_state_path(L"C:\\g\\plugins\\discord-rpc.ini") ==
          L"C:\\g\\scripts\\.data\\discord_rpc_menu.json");
    Config edited = c;
    CHECK(save_config(folder / "saved.ini", edited));
    warnings.clear();
    CHECK(load_config(folder / "saved.ini", warnings) == edited);
    CHECK(warnings.empty());

    std::uint64_t seq = 0;
    const std::string mjson =
        R"({"settings":{"enabled":false,"language":"en","activity_type":"watching","update_interval_sec":15,"show_speed":true,"show_small_image":false,"seq":7}})";
    CHECK(apply_menu_json(mjson, edited, seq) && seq == 7);
    CHECK(!edited.enabled && edited.language == Language::en &&
          edited.activity_type == ActivityType::watching && edited.update_interval_sec == 15);
    CHECK(edited.show_speed && !edited.show_small_image);
    CHECK(edited.client_id == c.client_id && edited.names == c.names);
    CHECK(menu_state_json(edited, seq).find(R"("seq":7)") != std::string::npos);

    // Full cycle, once per mode: save, load, change everything the menu can change, save, load.
    edited.custom_character_name = "Zoé ★";
    edited.names[0xFEDCBA9876543210] = "Add-on = car";
    for (const ActivityType mode : {ActivityType::playing, ActivityType::watching,
                                    ActivityType::listening, ActivityType::competing}) {
        CHECK(save_config(folder / "saved.ini", edited));
        Config loaded = load_config(folder / "saved.ini", warnings);
        CHECK(loaded == edited);

        Config changed = loaded; // client_id, art assets and [names] stay as they are
        changed.activity_type = mode;
        changed.language = loaded.language == Language::fr ? Language::en : Language::fr;
        changed.update_interval_sec = loaded.update_interval_sec + 5;
        for (bool Config::*field :
             {&Config::enabled, &Config::show_character, &Config::show_vehicle, &Config::show_speed,
              &Config::show_wanted, &Config::show_location, &Config::show_time_weather,
              &Config::show_small_image})
            changed.*field = !(loaded.*field);
        const std::uint64_t next = seq + 1;
        CHECK(apply_menu_json(menu_state_json(changed, next), loaded, seq) && seq == next);
        CHECK(loaded == changed);

        CHECK(save_config(folder / "saved.ini", loaded));
        CHECK(load_config(folder / "saved.ini", warnings) == changed);
        edited = changed;
    }
    CHECK(warnings.empty());
    CHECK(!std::filesystem::exists(folder / "saved.ini.tmp"));

    std::filesystem::remove_all(folder);
}

void test_activity_types()
{
    static constexpr struct {
        ActivityType type;
        const char* name;
        const char* short_name;
        const char* id; // Discord's number
    } kModes[] = {
        {ActivityType::playing, "playing", "play", "0"},
        {ActivityType::watching, "watching", "watch", "3"},
        {ActivityType::listening, "listening", "listen", "2"},
        {ActivityType::competing, "competing", "compete", "5"},
    };
    std::vector<std::string> warnings;
    std::uint64_t seq = 0;
    for (const auto& mode : kModes) {
        for (const char* value : {mode.name, mode.short_name, mode.id})
            CHECK(parse_config(std::string("activity_type = ") + value, warnings).activity_type ==
                  mode.type);

        Config config;
        config.activity_type = mode.type;
        const Activity activity = format_activity({}, config, 0);
        const std::string json = menu_state_json(config, 1);
        const std::string sent = std::string(R"("activity":{"type":)") + mode.id + ",";
        const std::string in_ini = std::string("\nactivity_type = ") + mode.name + "\n";
        const std::string in_menu = "\"activity_type\":" + json_string(mode.name);
        CHECK(set_activity_json(&activity, 7, "n").find(sent) != std::string::npos);
        CHECK(serialize_config(config).find(in_ini) != std::string::npos);
        CHECK(json.find(in_menu) != std::string::npos);
        for (const auto& previous : kModes) { // the menu can go from any mode to any other
            Config menu;
            menu.activity_type = previous.type;
            CHECK(apply_menu_json(json, menu, seq) && menu == config);
        }
    }
    CHECK(parse_config("activity_type = WATCHING", warnings).activity_type == ActivityType::watching);
    CHECK(warnings.empty());

    CHECK(parse_config("activity_type = streaming", warnings) == Config{}); // unknown: ignored
    CHECK(warnings.size() == 1);
    Config kept;
    kept.activity_type = ActivityType::competing;
    CHECK(apply_menu_json(R"({"settings":{"activity_type":"streaming","seq":2}})", kept, seq));
    CHECK(kept.activity_type == ActivityType::competing);
}

void test_format()
{
    const Config en;
    Config fr;
    fr.language = Language::fr;

    CHECK_TEXT(format_activity({}, en, 5).details, "In the menus");
    CHECK_TEXT(format_activity({}, fr, 5).details, "Dans les menus / Chargement");
    CHECK(format_activity({}, en, 5).state.empty() && format_activity({}, en, 5).start == 5);

    Snapshot s;
    s.in_game = true;
    s.character = Character::jason;
    s.position.emplace(1804.0f, 601.0f);
    s.clock.emplace(13, 9);
    s.weather_hash = vise::game::joaat32("SUNNY");
    CHECK_TEXT(format_activity(s, en, 0).details, "Jason · On foot");
    CHECK_TEXT(format_activity(s, en, 0).state, "Ocean Beach, Vice City · 13:09 · Sunny");
    s.speed_mps = 1.4f;
    CHECK_TEXT(format_activity(s, en, 0).details, "Jason · Walking");
    CHECK_TEXT(format_activity(s, fr, 0).details, "Jason · À pied (marche)");
    s.speed_mps = 6.0f;
    CHECK_TEXT(format_activity(s, en, 0).details, "Jason · Running");

    s.character = Character::lucia;
    s.in_vehicle = true;
    s.vehicle_model = vise::game::model_hash64("italirsx");
    s.speed_mps = 39.5f;
    s.wanted = 3;
    s.clock.emplace(9, 5);
    s.weather_hash = vise::game::joaat32("RAIN");
    Activity a = format_activity(s, en, 0);
    CHECK_TEXT(a.details, "Lucia · Driving Grotti Itali RSX (142 km/h)");
    CHECK_TEXT(a.state, "★★★ · Ocean Beach, Vice City · 09:05 · Rainy");
    CHECK(a.large_image == "gtavi_logo" && a.small_image == "lucia" && a.small_text == "Lucia");
    a = format_activity(s, fr, 0);
    CHECK_TEXT(a.details, "Lucia · En véhicule : Grotti Itali RSX (142 km/h)");
    CHECK_TEXT(a.state, "★★★ · Ocean Beach, Vice City · 09:05 · Pluie");
    fr.show_small_image = false;
    a = format_activity(s, fr, 0);
    CHECK(a.small_image.empty() && a.small_text.empty());
    fr.show_small_image = true;

    s.vehicle_model = vise::game::model_hash64("maverick");
    CHECK_TEXT(format_activity(s, en, 0).details, "Lucia · Flying Buckingham Maverick (142 km/h)");
    s.vehicle_model = vise::game::model_hash64("bmx");
    CHECK_TEXT(format_activity(s, en, 0).details, "Lucia · Riding Tuff BMX (142 km/h)");

    s.dead = true;
    CHECK_TEXT(format_activity(s, en, 0).details, "Lucia · Wasted");
    CHECK_TEXT(format_activity(s, fr, 0).details, "Lucia · Morte");
    s.dead = false;
    s.vehicle_model = 42;
    s.street_hash = 43;
    CHECK_TEXT(format_activity(s, en, 0).details, "Lucia · Driving (142 km/h)");
    CHECK_TEXT(format_activity(s, fr, 0).details, "Lucia · En véhicule (142 km/h)");
    s.street_hash = 0xFF2F95AC;
    CHECK_TEXT(format_activity(s, en, 0).state,
               "★★★ · Scuttlebutt Dr · Ocean Beach, Vice City · 09:05 · Rainy");
    s.street_hash = 43;
    fr.names = {{42, "Mon mod"}, {43, "Ocean Drive"}};
    CHECK_TEXT(format_activity(s, fr, 0).details, "Lucia · En véhicule : Mon mod (142 km/h)");
    CHECK_TEXT(format_activity(s, fr, 0).state, // the named street comes first
               "★★★ · Ocean Drive · Ocean Beach, Vice City · 09:05 · Pluie");

    s.custom_model = true;
    fr.custom_character_name = "Tommy";
    fr.show_vehicle = fr.show_speed = fr.show_wanted = fr.show_location = false;
    fr.show_time_weather = false;
    CHECK_TEXT(format_activity(s, fr, 0).details, "Tommy · En véhicule");
    CHECK(format_activity(s, fr, 0).state.empty());
    CHECK(format_activity(s, fr, 0).small_image.empty()); // not Lucia's face under another name

    // A swap mod: the icon and the name follow the model, whoever the game says is played.
    s.player_model = vise::game::model_hash64("cs_nicole");
    a = format_activity(s, fr, 0);
    CHECK(a.small_image == "nicole" && a.small_text == "Tommy");
    fr.custom_character_name.clear();
    a = format_activity(s, fr, 0);
    CHECK_TEXT(a.details, "Nicole · En véhicule");
    CHECK(a.small_image == "nicole" && a.small_text == "Nicole");
    s.dead = true;
    CHECK_TEXT(format_activity(s, fr, 0).details, "Nicole · Morte");
    s.dead = false;
    fr.names[s.player_model] = "Nicole Park";
    CHECK_TEXT(format_activity(s, fr, 0).details, "Nicole Park · En véhicule");
    s.player_model = 0xBAD; // not in the table: the protagonist
    a = format_activity(s, fr, 0);
    CHECK_TEXT(a.details, "Lucia · En véhicule");
    CHECK(a.small_image == "lucia");
    fr.show_character = false;
    CHECK_TEXT(format_activity(s, fr, 0).details, "En véhicule");
    CHECK(format_activity(s, fr, 0).small_image.empty());
}

void test_places()
{
    CHECK_TEXT(street_name(0x00352E82, {}), "Caravel Ct"); // first, last and non-ASCII rows
    CHECK_TEXT(street_name(0xFFE5560C, {}), "Peach Palm Dr");
    CHECK_TEXT(street_name(0xC07F3CC3, {}), "Calle Paraíso");
    CHECK(street_name(0, {}).empty() && street_name(0xFFFFFFFF, {}).empty());
    Config custom;
    custom.names = {{0x00352E82, "My street"}};
    CHECK_TEXT(street_name(0x00352E82, custom), "My street");

    const auto en = [](float x, float y) { return place_name(x, y, Language::en); };
    CHECK_TEXT(en(1420.0f, 1321.0f), "Ocean Beach, Vice City");
    CHECK_TEXT(en(1353.0f, 2246.0f), "Washington Beach, Vice City");
    CHECK_TEXT(en(-300.0f, 117.0f), "Downtown Vice City");
    CHECK_TEXT(en(620.0f, 367.0f), "Starfish Island, Vice City");
    CHECK_TEXT(en(-1212.0f, 17.0f), "Little Cuba, Vice City");
    CHECK_TEXT(en(-1625.0f, -494.0f), "Vice City International Airport");
    CHECK_TEXT(en(336.0f, -442.0f), "Port of Vice City");
    CHECK_TEXT(en(-2350.0f, -5536.0f), "Key Lento, Leonida Keys");
    CHECK_TEXT(en(-6356.0f, 3523.0f), "Port Gellhorn, Leonida");
    CHECK_TEXT(en(-4700.0f, -2460.0f), "Grassrivers, Leonida");
    CHECK_TEXT(en(-2677.0f, 3249.0f), "Ambrosia, Leonida");
    CHECK_TEXT(en(-3292.0f, 6427.0f), "Mount Kalaga National Park, Leonida");
    CHECK_TEXT(en(-4206.0f, -265.0f), "West Vice-Dale County, Leonida");

    CHECK_TEXT(en(1300.0f, 1600.0f), "Malibu Club, Washington Beach"); // landmarks
    CHECK_TEXT(en(-5174.0f, 1677.0f), "Leonida State Prison, Gellhorn");
    CHECK_TEXT(en(-2979.0f, 4639.0f), "Ambrosia Raceway Park");

    CHECK_TEXT(en(3500.0f, 0.0f), "Vice City"); // too far from any known point: region only
    CHECK_TEXT(en(-9900.0f, 9900.0f), "Leonida");
    CHECK(en(99999.0f, 0.0f).empty() && en(NAN, 0.0f).empty());

    CHECK_TEXT(place_name(-300.0f, 117.0f, Language::fr), "Centre-ville de Vice City");
    CHECK_TEXT(place_name(-3292.0f, 6427.0f, Language::fr),
               "Parc national du mont Kalaga, Leonida");
}

// A fake VISE host that answers natives from a table and checks the argument cells.
struct FakeHost {
    static constexpr vise::NativeHandle kPed{0x1111, 0x2222};
    static constexpr vise::NativeHandle kCar{0x3333, 0x4444};

    bool natives = true;
    std::uint32_t street = 0xCAFE;
    std::uint32_t crossing = 0xBEEF;
    std::map<std::uint64_t, std::vector<std::uint64_t>> results;
    vise_host_api_v1 api{};

    FakeHost()
    {
        api.size = sizeof(api);
        api.abi_major = VISE_ABI_MAJOR;
        api.abi_minor = VISE_ABI_MINOR;
        api.ctx = this;
        api.query_capability = [](void* ctx, vise_str_view_t, int32_t* present) {
            *present = static_cast<FakeHost*>(ctx)->natives;
            return VISE_OK;
        };
        api.invoke_native = [](void* ctx, uint64_t hash, vise_native_ctx_v1* call) {
            return static_cast<FakeHost*>(ctx)->invoke(hash, *call);
        };
    }

    vise_status_t invoke(std::uint64_t hash, vise_native_ctx_v1& call)
    {
        namespace n = vise::natives;
        const auto is = [&](vise::NativeHandle h) {
            return call.args[0] == h.lo && call.args[1] == h.hi;
        };
        if (hash == n::PLAYER::GET_PLAYER_WANTED_LEVEL)
            CHECK(call.arg_count == 2 && is(kPed)); // a ped handle, not a player index
        if (hash == n::PED::IS_PED_IN_ANY_VEHICLE)
            CHECK(call.arg_count == 5 && is(kPed));
        if (hash == n::ENTITY::GET_ENTITY_COORDS)
            CHECK(call.arg_count == 3 && is(kPed));
        if (hash == n::PATH::GET_STREET_NAME_AT_COORD) {
            CHECK(call.arg_count == 4);
            *reinterpret_cast<std::uint32_t*>(call.args[2]) = street;
            *reinterpret_cast<std::uint32_t*>(call.args[3]) = crossing;
            return VISE_OK;
        }
        if (hash == n::MISC::GET_CURR_WEATHER_STATE) {
            CHECK(call.arg_count == 3);
            *reinterpret_cast<std::uint32_t*>(call.args[0]) = vise::game::joaat32("clear");
            *reinterpret_cast<std::uint32_t*>(call.args[1]) = vise::game::joaat32("rain");
            *reinterpret_cast<float*>(call.args[2]) = 0.75f;
            return VISE_OK;
        }
        // The car has its own model and speed.
        const auto found = results.find(is(kCar) ? ~hash : hash);
        if (found == results.end())
            return VISE_ERR_NOT_FOUND;
        call.return_count = static_cast<std::uint32_t>(found->second.size());
        std::copy(found->second.begin(), found->second.end(), call.returns);
        return VISE_OK;
    }
};

void test_game_state()
{
    namespace n = vise::natives;
    const auto f = [](float value) { return std::uint64_t{std::bit_cast<std::uint32_t>(value)}; };
    FakeHost host;
    const vise::game::NativeInvoker inv(&host.api);

    CHECK(!read_snapshot(vise::game::NativeInvoker{}).in_game);
    CHECK(!read_snapshot(inv).in_game); // no ped yet
    host.results = {
        {n::PLAYER::GET_PLAYER_PED, {FakeHost::kPed.lo, FakeHost::kPed.hi}},
        {n::ENTITY::DOES_ENTITY_EXIST, {1}},
    };
    Snapshot s = read_snapshot(inv); // every other native fails
    CHECK(s.in_game && !s.position && !s.clock && s.custom_model && !s.in_vehicle && s.wanted == 0);

    host.results[n::ENTITY::GET_ENTITY_MODEL] = {0xFBF1DAE41545B75D}; // Jason, as listed for 1.0.2.1
    host.results[n::ENTITY::GET_ENTITY_SPEED] = {f(NAN)};
    host.results[n::ENTITY::GET_ENTITY_COORDS] = {f(-1102.0f) | f(789.0f) << 32, f(4.0f)};
    host.results[n::PLAYER::GET_PLAYER_WANTED_LEVEL] = {99};
    host.results[n::CLOCK::GET_CLOCK_HOURS] = {21};
    host.results[n::CLOCK::GET_CLOCK_MINUTES] = {45};
    s = read_snapshot(inv);
    CHECK(s.character == Character::jason && !s.custom_model && s.speed_mps == 0.0f);
    CHECK(s.wanted == 6 && s.position == std::make_pair(-1102.0f, 789.0f) && s.street_hash == 0xCAFE);
    CHECK(s.clock == std::make_pair(21, 45));
    CHECK(s.weather_hash == vise::game::joaat32("rain"));

    host.street = 0; // a junction
    CHECK(read_snapshot(inv).street_hash == 0xBEEF);

    host.results[n::PED::IS_PED_IN_ANY_VEHICLE] = {1};
    host.results[n::PED::GET_VEHICLE_PED_IS_USING] = {FakeHost::kCar.lo, FakeHost::kCar.hi};
    host.results[~n::ENTITY::DOES_ENTITY_EXIST] = {1};
    host.results[~n::ENTITY::GET_ENTITY_MODEL] = {vise::game::model_hash64("banshee")};
    host.results[~n::ENTITY::GET_ENTITY_SPEED] = {f(10.0f)};
    s = read_snapshot(inv);
    CHECK(s.in_vehicle && s.speed_mps == 10.0f);
    CHECK_TEXT(vehicle_name(s.vehicle_model, {}), "Bravado Banshee");

    host.results[n::ENTITY::GET_ENTITY_MODEL] = {0xBAD};
    host.results[n::PLAYER::_GET_PLAYER_CHARACTER_HASH] = {
        vise::game::Protagonist::kPersCharLucia};
    s = read_snapshot(inv);
    CHECK(s.character == Character::lucia && s.custom_model && s.player_model == 0xBAD);

    host.natives = false;
    CHECK(!read_snapshot(inv).in_game);
}

// The Discord side of the pipe.
class FakeDiscord {
public:
    explicit FakeDiscord(const std::wstring& name)
        : pipe_(CreateNamedPipeW(name.c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT, 1,
                                 256, 256, 0, nullptr))
    {
        CHECK(pipe_ != INVALID_HANDLE_VALUE);
    }
    ~FakeDiscord() { CloseHandle(pipe_); }
    FakeDiscord(const FakeDiscord&) = delete;
    FakeDiscord& operator=(const FakeDiscord&) = delete;

    void accept()
    {
        CHECK(ConnectNamedPipe(pipe_, nullptr) || GetLastError() == ERROR_PIPE_CONNECTED);
    }
    void send(std::uint32_t opcode, std::string_view payload)
    {
        const std::string bytes = encode_frame(opcode, payload);
        DWORD done = 0;
        CHECK(WriteFile(pipe_, bytes.data(), static_cast<DWORD>(bytes.size()), &done, nullptr));
    }
    // Opcode ~0 means that the client closed the pipe.
    Frame receive()
    {
        Frame frame;
        while (decode_frame(rx_, frame) != Decode::ok) {
            char chunk[128];
            DWORD done = 0;
            if (!ReadFile(pipe_, chunk, sizeof(chunk), &done, nullptr))
                return {~0u, {}};
            rx_.append(chunk, done);
        }
        return frame;
    }
    void handshake()
    {
        accept();
        const Frame frame = receive();
        CHECK(frame.opcode == OP_HANDSHAKE);
        CHECK_TEXT(frame.payload, R"({"v":1,"client_id":"42"})");
        send(OP_FRAME, R"({"cmd":"DISPATCH","data":{"v":1},"evt":"READY","nonce":null})");
    }

private:
    HANDLE pipe_;
    std::string rx_;
};

bool contains(const Frame& frame, std::string_view text)
{
    return frame.opcode == OP_FRAME && frame.payload.find(text) != std::string::npos;
}

void test_pipe()
{
    IpcOptions options;
    options.client_id = "42";
    options.pipe_prefix = LR"(\\.\pipe\drpc-test-)" + std::to_wstring(GetCurrentProcessId()) + L"-";
    options.min_interval = 600ms;
    options.backoff_min = 50ms;
    options.backoff_max = 200ms;
    const std::wstring name = options.pipe_prefix + L"3"; // not the first pipe the client tries

    DiscordIpc ipc(options); // starts before "Discord"
    std::this_thread::sleep_for(300ms);
    auto logs = ipc.take_logs();
    CHECK(logs.size() == 1); // several attempts, one line
    {
        FakeDiscord discord(name);
        discord.handshake();
        ipc.set_activity({.details = "one"});
        CHECK(contains(discord.receive(), R"("details":"one")"));
        const auto first = Clock::now();
        ipc.set_activity({.details = "two"});
        ipc.set_activity({.details = "one"});
        ipc.set_activity({.details = "three"});
        discord.send(OP_PING, "beat");
        const Frame pong = discord.receive();
        CHECK(pong.opcode == OP_PONG && pong.payload == "beat");
        CHECK(contains(discord.receive(), R"("details":"three")")); // latest wins
        CHECK(Clock::now() - first >= 500ms);                       // throttled
        std::this_thread::sleep_for(700ms);
        ipc.set_activity({.details = "three"}); // unchanged: must not be sent again
        std::this_thread::sleep_for(700ms);
        discord.send(OP_PING, "still");
        CHECK(discord.receive().opcode == OP_PONG);
    }
    { // Discord restarts during the session
        FakeDiscord discord(name);
        discord.handshake();
        CHECK(contains(discord.receive(), R"("details":"three")"));
        const auto start = Clock::now();
        ipc.stop();
        CHECK(Clock::now() - start < 1s);
        CHECK(contains(discord.receive(), R"("activity":null)"));
        CHECK(discord.receive().opcode == OP_CLOSE);
        CHECK(discord.receive().opcode == ~0u);
    }
    ipc.stop(); // a second call is harmless

    { // a shorter interval applies at once, on the same connection
        FakeDiscord discord(name);
        IpcOptions slow = options;
        slow.min_interval = 5s;
        DiscordIpc changed(slow);
        discord.handshake();
        changed.set_activity({.details = "first"});
        CHECK(contains(discord.receive(), R"("details":"first")"));
        changed.set_activity({.details = "second"});
        const auto start = Clock::now();
        changed.set_min_interval(50ms);
        CHECK(contains(discord.receive(), R"("details":"second")"));
        CHECK(Clock::now() - start < 1s);
    }
    { // refused client_id: the reason reaches the log
        FakeDiscord discord(name);
        DiscordIpc refused(options);
        discord.accept();
        CHECK(discord.receive().opcode == OP_HANDSHAKE);
        discord.send(OP_CLOSE, R"({"code":4000,"message":"Invalid Client ID"})");
        CHECK(discord.receive().opcode == ~0u);
        logs = refused.take_logs();
        CHECK(!logs.empty() && logs.back().level == LogLine::Level::warn &&
              logs.back().text.find("Invalid Client ID") != std::string::npos);
    }
    { // account switch: Discord closes every connection until the next account is signed in
        std::optional<FakeDiscord> discord(std::in_place, name);
        DiscordIpc switched(options);
        switched.set_activity({.details = "before"});
        discord->handshake();
        CHECK(contains(discord->receive(), R"("details":"before")"));
        for (const char* reason : {"User logout", "User logged out"}) {
            discord->send(OP_CLOSE, std::string(R"({"code":1000,"message":")") + reason + "\"}");
            CHECK(discord->receive().opcode == ~0u);
            discord.emplace(name);
            discord->accept();
            CHECK(discord->receive().opcode == OP_HANDSHAKE);
        }
        discord->send(OP_FRAME, R"({"cmd":"DISPATCH","data":{"v":1},"evt":"READY","nonce":null})");
        CHECK(contains(discord->receive(), R"("details":"before")")); // shown on the new account
        logs = switched.take_logs();
        CHECK(std::count_if(logs.begin(), logs.end(), [](const LogLine& line) {
                  return line.text.starts_with("Discord account signed out or switched");
              }) == 1);
        CHECK(std::none_of(logs.begin(), logs.end(), [](const LogLine& line) {
            return line.level != LogLine::Level::info;
        }));
    }
    { // two clients, two accounts
        FakeDiscord first(options.pipe_prefix + L"0");
        DiscordIpc both(options);
        both.set_activity({.details = "one"});
        first.handshake();
        CHECK(contains(first.receive(), R"("details":"one")"));

        std::optional<FakeDiscord> second(std::in_place, options.pipe_prefix + L"1"); // starts later
        second->handshake();
        CHECK(contains(second->receive(), R"("details":"one")"));
        std::this_thread::sleep_for(700ms); // both throttles are over
        both.set_activity({.details = "two"});
        CHECK(contains(first.receive(), R"("details":"two")"));
        CHECK(contains(second->receive(), R"("details":"two")"));

        second.reset(); // one client quits: the other keeps its connection
        std::this_thread::sleep_for(700ms);
        both.set_activity({.details = "three"});
        CHECK(contains(first.receive(), R"("details":"three")"));

        second.emplace(options.pipe_prefix + L"1");
        second->handshake();
        CHECK(contains(second->receive(), R"("details":"three")"));
        both.stop();
        for (FakeDiscord* discord : {&first, &*second}) {
            CHECK(contains(discord->receive(), R"("activity":null)"));
            CHECK(discord->receive().opcode == OP_CLOSE);
        }
    }
    { // the first client never answers: the second one still shows the presence
        FakeDiscord silent(options.pipe_prefix + L"0");
        FakeDiscord working(options.pipe_prefix + L"1");
        DiscordIpc mixed(options);
        mixed.set_activity({.details = "shown"});
        silent.accept();
        working.handshake();
        CHECK(contains(working.receive(), R"("details":"shown")"));
    }
    { // Discord hangs and never reads: stop() still returns
        FakeDiscord discord(name);
        DiscordIpc hung(options);
        discord.handshake();
        hung.set_activity({.details = std::string(120, 'x'), .state = std::string(120, 'y'),
                           .large_text = std::string(120, 'z')});
        std::this_thread::sleep_for(400ms);
        const auto start = Clock::now();
        hung.stop();
        CHECK(Clock::now() - start < 3s);
    }
    { // no Discord at all, during a long backoff
        options.backoff_min = 30s;
        options.backoff_max = 30s;
        DiscordIpc absent(options);
        std::this_thread::sleep_for(100ms);
        const auto start = Clock::now();
        absent.stop();
        CHECK(Clock::now() - start < 500ms);
    }
}

int run_live(const char* client_id, int seconds, const char* ini_path)
{
    Config live_cfg;
    if (ini_path && *ini_path) {
        std::vector<std::string> warnings;
        live_cfg = load_config(ini_path, warnings);
    } else {
        live_cfg.show_small_image = true;
    }
    IpcOptions options;
    options.client_id = client_id;
    DiscordIpc ipc(options);
    Snapshot s;
    s.in_game = true;
    s.character = Character::lucia;
    s.in_vehicle = true;
    s.vehicle_model = vise::game::model_hash64("italirsx");
    s.speed_mps = 39.5f;
    s.wanted = 3;
    s.position.emplace(1804.0f, 601.0f);
    s.clock.emplace(21, 45);
    s.weather_hash = vise::game::joaat32("rain");
    ipc.set_activity(format_activity(s, live_cfg, std::time(nullptr)));
    bool connected = false;
    const auto print_logs = [&] {
        for (const auto& line : ipc.take_logs()) {
            connected = connected || line.text.starts_with("connected to Discord");
            std::printf("%s\n", line.text.c_str());
        }
    };
    for (int i = 0; i < seconds; ++i) {
        std::this_thread::sleep_for(1s);
        print_logs();
    }
    ipc.stop();
    print_logs();
    std::printf(connected ? "OK: presence shown, then cleared\n" : "FAILED: not connected\n");
    return connected ? 0 : 1;
}

} // namespace

int main(int argc, char** argv)
{
    SetConsoleOutputCP(CP_UTF8);
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc >= 3 && std::strcmp(argv[1], "--live") == 0)
        return run_live(argv[2], argc >= 4 ? std::atoi(argv[3]) : 20, argc >= 5 ? argv[4] : nullptr);
    if (argc != 1) {
        std::printf("usage: test_ipc [--live <client_id> [seconds] [discord-rpc.ini]]\n");
        return 2;
    }
    test_framing();
    test_json();
    test_config();
    test_activity_types();
    test_format();
    test_places();
    test_game_state();
    test_pipe();
    std::printf(g_failures ? "%d check(s) failed\n" : "all tests passed\n", g_failures);
    return g_failures ? 1 : 0;
}
