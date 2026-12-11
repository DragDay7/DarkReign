#include "render/trail.h"

#include <cstdio>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace dk;

struct Point {
    int action, x, y, delay;
    WAYPOINT* node;
    portmaster::LegacyWord address;
};
struct Route {
    TRAIL* trail = nullptr;
    std::vector<Point> points;
};

void require(bool valid, const char* detail) {
    if (!valid) throw std::runtime_error(detail);
}

void hash_word(std::uint32_t& hash, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        hash = (hash ^ ((value >> shift) & 0xFFU)) * 16777619U;
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 3) return 2;
    portmaster::EnginePlatform engine(argv[1]);
    auto& memory = engine.memory();
    std::ifstream scenario(argv[2]);
    require(scenario.is_open(), "cannot open stock FGX1.scn");
    const auto actions = memory.get(portmaster::LegacyRef<StoredData<const char>[2]>{0x005F6930U});
    require(std::string_view((*actions)[0].get()) == "Move", "pinned waypoint action encoding changed");
    engine.bind(0x00456710U, &Trail_AddWaypoint);
    const auto add = engine.find_function<WAYPOINT* (*)(TRAIL*, int, int, int, int)>(0x00456710U);
    require(add != nullptr, "interpreter waypoint binding is unavailable");

    Trail_Init();
    constexpr unsigned expected_routes = 40;
    const auto headers = memory.allocate(expected_routes * sizeof(TRAIL));
    std::map<int, Route> routes;
    std::uint32_t hash = 2166136261U;
    unsigned count = 0;
    for (std::string line; std::getline(scenario, line);) {
        const auto first = line.find_first_not_of(" \t");
        if (first == std::string::npos || !std::string_view(line).substr(first).starts_with("AddWaypoint(")) continue;
        int owner{}, x{}, y{}, delay{}, end{};
        char name[16]{};
        require(std::sscanf(line.c_str() + first, "AddWaypoint(%d %15s %d %d %d)%n", &owner, name,
                            &x, &y, &delay, &end) == 5 && end > 0 && std::string_view(name) == (*actions)[0].get(),
                "invalid stock AddWaypoint");
        auto [entry, inserted] = routes.try_emplace(owner);
        auto& route = entry->second;
        if (inserted) {
            require(routes.size() <= expected_routes, "too many stock trail owners");
            const auto offset = static_cast<std::ptrdiff_t>((routes.size() - 1) * sizeof(TRAIL));
            route.trail = memory.get(portmaster::LegacyRef<TRAIL>{memory.offset(headers.value, offset)});
            Trail_InitTrail(route.trail);
        }
        constexpr int action = 0;
        auto* point = add(route.trail, action, x, y, delay);
        route.points.push_back({action, x, y, delay, point, memory.encode(point)});
        for (int value : {owner, action, x, y, delay}) hash_word(hash, static_cast<std::uint32_t>(value));
        ++count;
    }
    require(scenario.eof() && count == 446 && routes.size() == expected_routes && hash == 0xF473294FU,
            "stock waypoint count, owner grouping, or sequence fingerprint differs");

    for (const auto& [owner, route] : routes) {
        (void)owner;
        WAYPOINT* previous = nullptr;
        auto* point = route.trail->head.get();
        for (const auto& expected : route.points) {
            require(point && point == expected.node && point->previous.get() == previous &&
                    point->action == expected.action && point->x == expected.x && point->y == expected.y &&
                    point->delay == expected.delay && Trail_FindWaypoint(route.trail, point->x, point->y) == point,
                    "waypoint identity, coordinates, or order differs");
            previous = point;
            point = point->next.get();
        }
        require(!point && route.trail->tail.get() == previous, "trail did not terminate at its final waypoint");
    }
    require(routes.at(1343).points.front().x == 94 && routes.at(1343).points.front().y == 97 &&
            routes.at(1394).points.back().x == 12 && routes.at(1394).points.back().y == 105,
            "first or last stock waypoint differs");

    auto& first = routes.at(1343);
    auto& last = first.points.back();
    first.trail->tail = first.trail->head.get();
    bool broken_tail = false;
    try { Trail_ClearTrail(first.trail); }
    catch (const std::logic_error&) { broken_tail = true; }
    first.trail->tail = last.node;
    require(broken_tail && Trail_FindWaypoint(first.trail, last.x, last.y) == last.node,
            "invalid tail was not rejected before mutation");
    bool active = false;
    try { Trail_Close(); }
    catch (const std::logic_error&) { active = true; }
    require(active, "close accepted uncleared owners");

    Trail_ClearTrail(first.trail);
    require(!first.trail->head && !first.trail->tail && !Trail_FindWaypoint(first.trail, last.x, last.y),
            "clear retained a stock waypoint");
    require(add(first.trail, last.action, last.x, last.y, last.delay) == last.node,
            "waypoint pool did not recycle the last cleared node");
    for (const auto& [owner, route] : routes) {
        (void)owner;
        Trail_ClearTrail(route.trail);
        require(!route.trail->head && !route.trail->tail, "owner still holds a cleared trail");
    }
    Trail_Close();
    Trail_Close();
    for (const auto& [owner, route] : routes) {
        (void)owner;
        for (const auto& expected : route.points) {
            bool released = false;
            try { memory.resolve(expected.address, sizeof(WAYPOINT)); }
            catch (const std::out_of_range&) { released = true; }
            require(released, "close left a waypoint allocation live");
        }
    }
    memory.release(headers);
    std::puts("PASS FGX1: 446 stock waypoints, 40 owner trails, checked order, identity, recycling and retirement");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
