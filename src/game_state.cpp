#include "game_state.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>

// Native signatures: include/vise_game.hpp in the SDK wraps most of them. For the others, see the
// comment at the call. profiles/natives.1.0.2.1.json lists only names, hashes and handler RVAs;
// the argument layouts are in docs/re-shards/ and docs/re-deep/ of the VISE repository.

namespace drpc {

namespace {

namespace natives = vise::natives;

constexpr std::uint64_t kJasonModel = vise::game::model_hash64("player_story000_01");
constexpr std::uint64_t kLuciaModel = vise::game::model_hash64("player_story000_00");

// shortcut: walk/run limits are estimates in m/s, adjust after watching GET_ENTITY_SPEED in game.
constexpr float kWalkSpeed = 0.3f;
constexpr float kRunSpeed = 2.5f;

struct Text {
    const char* fr;
    const char* en;
    [[nodiscard]] const char* in(Language language) const
    {
        return language == Language::fr ? fr : en;
    }
};

// Weather names loaded by build 1.0.2.1, from scripts/lib/world_helpers.luau in the SDK.
constexpr struct {
    std::uint32_t hash;
    Text text;
} kWeather[] = {
    {vise::game::joaat32("sun"), {"Ensoleillé", "Sunny"}},
    {vise::game::joaat32("sunny"), {"Ensoleillé", "Sunny"}},
    {vise::game::joaat32("extrasunny"), {"Grand soleil", "Sunny"}},
    {vise::game::joaat32("clear"), {"Dégagé", "Clear"}},
    {vise::game::joaat32("clouds"), {"Nuageux", "Cloudy"}},
    {vise::game::joaat32("cloudy"), {"Nuageux", "Cloudy"}},
    {vise::game::joaat32("overcast"), {"Couvert", "Overcast"}},
    {vise::game::joaat32("drizzle"), {"Bruine", "Drizzle"}},
    {vise::game::joaat32("rain"), {"Pluie", "Rainy"}},
    {vise::game::joaat32("hail"), {"Grêle", "Hail"}},
    {vise::game::joaat32("thunder"), {"Orage", "Thunderstorm"}},
    {vise::game::joaat32("thunderstorm"), {"Orage", "Thunderstorm"}},
    {vise::game::joaat32("hurricane"), {"Ouragan", "Hurricane"}},
    {vise::game::joaat32("wind"), {"Venteux", "Windy"}},
    {vise::game::joaat32("fog"), {"Brouillard", "Foggy"}},
    {vise::game::joaat32("foggy"), {"Brouillard", "Foggy"}},
    {vise::game::joaat32("misty"), {"Brume", "Misty"}},
    {vise::game::joaat32("smog"), {"Smog", "Smoggy"}},
    {vise::game::joaat32("snow"), {"Neige", "Snowy"}},
};

struct CastMember {
    std::string_view model;
    std::string_view name;
    std::string_view image; // art asset key in the Discord application
    bool feminine = false;
};

enum class Verb { drive, ride, fly };
constexpr const char* kVerbs[] = {"Driving", "Riding", "Flying"};

struct Vehicle {
    std::string_view model;
    std::string_view name;
    Verb verb = Verb::drive;
};

constexpr Text same(const char* name)
{
    return {name, name};
}

enum class Region : std::uint8_t { vice_city, keys, leonida };

// Beyond `reach` metres from every known point, only the region is shown. In a test that hid the
// closest points, the nearest one named the right area for 94 % of positions at 100-200 m in the
// city, 71 % at 300-400 m, and 69 % at 600-900 m elsewhere.
constexpr struct {
    Text name;
    float reach;
} kRegions[] = {
    {same("Vice City"), 400.0f},
    {same("Leonida Keys"), 900.0f},
    {same("Leonida"), 900.0f},
};

// Areas the game draws on its map, with its en-US names. leonida_points.inc uses this order.
constexpr struct {
    Text name;
    Region region;
} kAreas[] = {
    {same("Ocean Beach"), Region::vice_city},
    {same("Washington Beach"), Region::vice_city},
    {same("Leaf Links"), Region::vice_city},
    {same("Dalton Island"), Region::vice_city},
    {same("Rialto Islands"), Region::vice_city},
    {same("Starfish Island"), Region::vice_city},
    {same("Waxman Island"), Region::vice_city},
    {{"Centre-ville de Vice City", "Downtown Vice City"}, Region::vice_city},
    {same("Balsero"), Region::vice_city},
    {same("Bayside"), Region::vice_city},
    {same("Catalan Key"), Region::vice_city},
    {same("Crosstown"), Region::vice_city},
    {same("Decor District"), Region::vice_city},
    {same("Gloriana Key"), Region::vice_city},
    {same("La Perle"), Region::vice_city},
    {same("Little Cuba"), Region::vice_city},
    {same("Peacock Bay"), Region::vice_city},
    {{"Port de Vice City", "Port of Vice City"}, Region::vice_city},
    {same("Rockridge"), Region::vice_city},
    {same("Salton"), Region::vice_city},
    {same("Southside"), Region::vice_city},
    {same("Stockyard"), Region::vice_city},
    {same("Tequesta"), Region::vice_city},
    {same("Tequesta Retreat"), Region::vice_city},
    {{"Aéroport international de Vice City", "Vice City International Airport"}, Region::vice_city},
    {same("Abismo Key"), Region::keys},
    {same("Key Lento"), Region::keys},
    {same("Maroon Key"), Region::keys},
    {{"Base aérienne de Mile Zero", "Mile Zero Air Station"}, Region::keys},
    {same("Riquezas Keys"), Region::keys},
    {same("Shoeless Keys"), Region::keys},
    {same("Southwind"), Region::keys},
    {same("Ambrosia"), Region::leonida},
    {same("Belpoint"), Region::leonida},
    {same("Belville"), Region::leonida},
    {same("Bobcat Key"), Region::leonida},
    {same("Bonanza"), Region::leonida},
    {same("Buckskin Swamp"), Region::leonida},
    {same("Capri"), Region::leonida},
    {same("Corsair Key"), Region::leonida},
    {same("Crude Islands"), Region::leonida},
    {same("Draper Island"), Region::leonida},
    {same("Emerald Springs"), Region::leonida},
    {same("Frogswater"), Region::leonida},
    {same("Gellhorn"), Region::leonida},
    {same("Grassrivers"), Region::leonida},
    {same("Grayson"), Region::leonida},
    {same("Hamlet"), Region::leonida},
    {same("Little Hardin Island"), Region::leonida},
    {same("Manifest Canyon"), Region::leonida},
    {same("Millport"), Region::leonida},
    {same("Moreau"), Region::leonida},
    {{"Parc national du mont Kalaga", "Mount Kalaga National Park"}, Region::leonida},
    {same("Port Gellhorn"), Region::leonida},
    {same("Waning Sands"), Region::leonida},
    {same("Watson Bay"), Region::leonida},
    {same("Wild Hog Point"), Region::leonida},
    {{"Comté de Kelly (nord)", "North Kelly County"}, Region::leonida},
    {{"Comté de Kelly (sud)", "South Kelly County"}, Region::leonida},
    {{"Comté de Leonard (nord)", "North Leonard County"}, Region::leonida},
    {{"Comté de Leonard (sud)", "South Leonard County"}, Region::leonida},
    {{"Comté de Lummox (est)", "East Lummox County"}, Region::leonida},
    {{"Comté de Mariana", "Mariana County"}, Region::leonida},
    {{"Comté de Mariana (nord)", "North Mariana County"}, Region::leonida},
    {{"Comté de Vice-Dale (sud)", "South Vice-Dale County"}, Region::leonida},
    {{"Comté de Vice-Dale (ouest)", "West Vice-Dale County"}, Region::leonida},
};

constexpr struct Point {
    std::uint8_t area;
    std::int16_t x, y;
} kPoints[] = {
#include "data/leonida_points.inc"
};
static_assert(std::all_of(std::begin(kPoints), std::end(kPoints),
                          [](const Point& p) { return p.area < std::size(kAreas); }));

// Names and positions from plugins/vise-menu/src/world_poi_catalog.hpp in VISE v0.9.7.
// shortcut: the radii are estimates in metres, adjust them after a visit in game.
constexpr struct {
    Text name;
    float x, y, radius;
} kLandmarks[] = {
    {{"Parc d'État d'Abismo Key", "Abismo Key State Park"}, -4805.0f, -7303.0f, 300.0f},
    {same("Ambrosia Raceway Park"), -2979.0f, 4639.0f, 250.0f},
    {same("Aqua Stadium"), 597.0f, -1857.0f, 130.0f},
    {same("Boone Speedway"), -3172.0f, -3415.0f, 200.0f},
    {same("Capri Country Club"), -7228.0f, 166.0f, 200.0f},
    {same("Galina Opera House"), -492.0f, 701.0f, 70.0f},
    {{"Aéroport H J Edwards", "H J Edwards Airport"}, -5906.0f, -2420.0f, 500.0f},
    {{"Golf de Leaf Links", "Leaf Links Golf Course"}, 764.0f, 2309.0f, 250.0f},
    {{"Prison d'État de Leonida", "Leonida State Prison"}, -5174.0f, 1677.0f, 280.0f},
    {same("Malibu Club"), 1300.0f, 1600.0f, 50.0f},
    {{"Scierie Moreau", "Moreau Sawmill"}, -3520.0f, 7559.0f, 150.0f},
    {{"Golf de Mount Hailes", "Mount Hailes Golf Course"}, -1137.0f, 5274.0f, 300.0f},
    {same("Rodgers Ranch"), -5960.0f, 4544.0f, 130.0f},
    {same("Sahara Arena"), -368.0f, 467.0f, 120.0f},
    {same("Shady Grove Mall"), -792.0f, -253.0f, 100.0f},
    {{"Scierie Stone Hills", "Stone Hills Sawmill"}, -4010.0f, 6880.0f, 120.0f},
    {same("Swampy Sal's Safari"), -3303.0f, 1403.0f, 120.0f},
    {same("The Rusty Anchor"), -2250.0f, -5271.0f, 50.0f},
    {{"Casino de Vice City", "Vice City Casino"}, -108.0f, 3137.0f, 150.0f},
    {{"Hôtel de ville de Vice City", "Vice City Hall"}, -972.0f, -2166.0f, 70.0f},
    {{"Hôpital de Vice City", "Vice City Hospital"}, -1100.0f, 947.0f, 80.0f},
    {{"Océanarium de Vice City", "Vice City Oceanarium"}, 59.0f, -1673.0f, 150.0f},
    {{"Police de Vice City", "Vice City Police Department"}, -1276.0f, -1415.0f, 60.0f},
    {{"Aérodrome de Wild Hog", "Wild Hog Airfield"}, -7242.0f, 3421.0f, 300.0f},
    {same("Wildland Zoo"), 379.0f, 425.0f, 150.0f},
    {{"Raffinerie Xero Draper", "Xero Draper Refinery"}, -7502.0f, 5390.0f, 200.0f},
};

void append(std::string& out, std::string_view part)
{
    if (part.empty())
        return;
    if (!out.empty())
        out += " · ";
    out += part;
}

const CastMember* known_character(std::uint64_t model)
{
    static constexpr CastMember kCast[] = {
#include "data/character_names.inc"
    };
    const auto known = std::ranges::find_if(kCast, [model](const CastMember& member) {
        return vise::game::model_hash64(member.model) == model;
    });
    return known != std::end(kCast) ? known : nullptr;
}

struct Shown {
    std::string_view name;
    std::string_view image;
    bool feminine = false;
};

// The icon is the one of the model played, so a renamed unknown model has none.
Shown shown_character(const Snapshot& s, const Config& config)
{
    const CastMember* member = known_character(s.player_model);
    std::string_view name = character_name(s.player_model, config);
    if (s.custom_model && !config.custom_character_name.empty())
        name = config.custom_character_name;
    if (name.empty() && s.character != Character::unknown) {
        member = known_character(s.character == Character::jason ? kJasonModel : kLuciaModel);
        name = member->name;
    }
    return member ? Shown{name, member->image, member->feminine} : Shown{name, {}};
}

const Vehicle* known_vehicle(std::uint64_t model)
{
    // VEHICLE::GET_DISPLAY_NAME_FROM_VEHICLE_MODEL is u64 -> u32 in 1.0.2.1: it returns a label
    // hash, and no known native turns that hash into text. Hence this table.
    static constexpr Vehicle kVehicles[] = {
#include "data/vehicle_names.inc"
    };
    static const auto table = [] {
        std::unordered_map<std::uint64_t, const Vehicle*> map;
        for (const Vehicle& vehicle : kVehicles)
            map.emplace(vise::game::model_hash64(vehicle.model), &vehicle);
        return map;
    }();
    const auto known = table.find(model);
    return known != table.end() ? known->second : nullptr;
}

std::string activity_text(const Snapshot& s, const Config& config)
{
    const Language language = config.language;
    if (s.dead) {
        return Text{shown_character(s, config).feminine ? "Morte" : "Mort", "Wasted"}.in(language);
    }
    if (!s.in_vehicle) {
        if (s.speed_mps < kWalkSpeed)
            return Text{"À pied", "On foot"}.in(language);
        if (s.speed_mps < kRunSpeed)
            return Text{"À pied (marche)", "Walking"}.in(language);
        return Text{"À pied (course)", "Running"}.in(language);
    }
    const Vehicle* known = known_vehicle(s.vehicle_model);
    const auto verb = static_cast<std::size_t>(known ? known->verb : Verb::drive);
    std::string text = Text{"En véhicule", kVerbs[verb]}.in(language);
    if (config.show_vehicle) {
        if (const auto name = vehicle_name(s.vehicle_model, config); !name.empty())
            text.append(Text{" : ", " "}.in(language)).append(name);
    }
    if (config.show_speed)
        text += " (" + std::to_string(std::lround(s.speed_mps * 3.6f)) + " km/h)";
    return text;
}

} // namespace

std::string place_name(float x, float y, Language language)
{
    // Map bounds from plugins/vise-menu/src/leonida_landmarks.hpp in VISE v0.9.7. Also rejects NaN.
    if (!(x >= -10156.0f && x <= 4712.0f && y >= -8574.0f && y <= 10742.0f))
        return {};
    const Point* nearest = nullptr;
    float distance = std::numeric_limits<float>::max();
    for (const Point& point : kPoints) {
        if (const float d = std::hypot(point.x - x, point.y - y); d < distance) {
            distance = d;
            nearest = &point;
        }
    }
    const auto& area = kAreas[nearest->area];
    const auto& region = kRegions[static_cast<std::size_t>(area.region)];
    std::string parent = region.name.in(language);
    std::string name = distance <= region.reach ? area.name.in(language) : parent;
    for (const auto& landmark : kLandmarks) {
        if (std::hypot(landmark.x - x, landmark.y - y) <= landmark.radius) {
            parent = std::exchange(name, landmark.name.in(language));
            break;
        }
    }
    // "Downtown Vice City" already says where it is.
    return name.find(parent) != std::string::npos ? name : name + ", " + parent;
}

std::string_view character_name(std::uint64_t model, const Config& config)
{
    if (const auto custom = config.names.find(model); custom != config.names.end())
        return custom->second;
    const CastMember* known = known_character(model);
    return known ? known->name : std::string_view{};
}

std::string_view vehicle_name(std::uint64_t model, const Config& config)
{
    if (const auto custom = config.names.find(model); custom != config.names.end())
        return custom->second;
    const Vehicle* known = known_vehicle(model);
    return known ? known->name : std::string_view{};
}

std::string_view street_name(std::uint32_t hash, const Config& config)
{
    static constexpr struct {
        std::uint32_t hash;
        std::string_view name;
    } kStreets[] = {
#include "data/street_names.inc"
    };
    constexpr auto by_hash = [](const auto& a, const auto& b) { return a.hash < b.hash; };
    static_assert(std::is_sorted(std::begin(kStreets), std::end(kStreets), by_hash));

    if (const auto custom = config.names.find(hash); custom != config.names.end())
        return custom->second;
    const auto known = std::lower_bound(std::begin(kStreets), std::end(kStreets), hash,
                                        [](const auto& street, auto h) { return street.hash < h; });
    return known != std::end(kStreets) && known->hash == hash ? known->name : std::string_view{};
}

Snapshot read_snapshot(const vise::game::NativeInvoker& inv)
{
    Snapshot s;
    if (!inv.ready())
        return s;
    const vise::game::Player player(inv);
    const vise::game::Ped ped = player.ped();
    if (!ped.exists())
        return s;
    s.in_game = true;

    s.player_model = ped.model_hash();
    if (s.player_model == kJasonModel) {
        s.character = Character::jason;
    } else if (s.player_model == kLuciaModel) {
        s.character = Character::lucia;
    } else {
        s.custom_model = true;
        const vise::game::Protagonist protagonist(inv);
        if (protagonist.is_jason())
            s.character = Character::jason;
        else if (protagonist.is_lucia())
            s.character = Character::lucia;
    }

    s.dead = ped.is_entity_dead();
    // PED::IS_PED_IN_ANY_VEHICLE (0xE2DA35F466854298): (Ped 16B, BOOL, BOOL, BOOL) -> BOOL.
    // Same call as scripts/lib/debug_inspect.luau in the SDK.
    s.in_vehicle = inv.call<bool>(natives::PED::IS_PED_IN_ANY_VEHICLE, ped.handle(), false, false,
                                  false);
    float speed = 0.0f;
    if (const auto vehicle = s.in_vehicle ? player.current_vehicle() : vise::game::Vehicle{};
        vehicle.exists()) {
        s.vehicle_model = vehicle.model_hash();
        speed = vehicle.speed();
    } else {
        speed = ped.speed();
    }
    s.speed_mps = speed >= 0.0f && speed < 1000.0f ? speed : 0.0f; // also rejects NaN
    s.wanted = std::clamp(player.wanted_level(), 0, vise::game::kMaxWantedLevel);

    // try_call, because the helpers return 0 on failure: a real position and a real time.
    if (const auto pos =
            inv.try_call<vise::Vec3>(natives::ENTITY::GET_ENTITY_COORDS, ped.handle(), true);
        pos && vise::game::is_finite(*pos)) {
        s.position.emplace(pos->x, pos->y);
        if (const auto street = vise::game::Path(inv).street_name_at(*pos))
            // Both are 0 off the road. At a junction the game may give only the crossing.
            s.street_hash = street->street_hash ? street->street_hash : street->crossing_hash;
    }
    const auto hours = inv.try_call<std::int32_t>(natives::CLOCK::GET_CLOCK_HOURS);
    const auto minutes = inv.try_call<std::int32_t>(natives::CLOCK::GET_CLOCK_MINUTES);
    if (hours && minutes && *hours >= 0 && *hours < 24 && *minutes >= 0 && *minutes < 60)
        s.clock.emplace(*hours, *minutes);

    // MISC::_GET_WEATHER_NAME is u32 -> u64 with no documented meaning for the result, so it is
    // not safe to read as text. The weather hash gives the same information.
    if (const auto weather = vise::game::World(inv).weather_state())
        s.weather_hash = weather->blend >= 0.5f ? weather->next_hash : weather->prev_hash;
    return s;
}

Activity format_activity(const Snapshot& s, const Config& config, std::int64_t session_start)
{
    Activity activity;
    activity.type = static_cast<int>(config.activity_type);
    activity.start = session_start;
    activity.large_image = config.large_image_key;
    activity.large_text = config.large_image_text;
    if (!s.in_game) {
        activity.details =
            Text{"Dans les menus / Chargement", "In the menus"}.in(config.language);
        return activity;
    }

    if (config.show_character) {
        const Shown shown = shown_character(s, config);
        append(activity.details, shown.name);
        if (config.show_small_image && !shown.image.empty()) {
            activity.small_image = shown.image;
            activity.small_text = shown.name;
        }
    }
    append(activity.details, activity_text(s, config));

    if (config.show_wanted) {
        std::string stars;
        for (int i = 0; i < s.wanted; ++i)
            stars += "★";
        append(activity.state, stars);
    }
    if (config.show_location) {
        append(activity.state, street_name(s.street_hash, config));
        if (s.position)
            append(activity.state,
                   place_name(s.position->first, s.position->second, config.language));
    }
    if (config.show_time_weather) {
        if (s.clock) {
            const auto two = [](int n) { return (n < 10 ? "0" : "") + std::to_string(n); };
            append(activity.state, two(s.clock->first) + ":" + two(s.clock->second));
        }
        for (const auto& weather : kWeather) {
            if (weather.hash == s.weather_hash)
                append(activity.state, weather.text.in(config.language));
        }
    }
    return activity;
}

} // namespace drpc
