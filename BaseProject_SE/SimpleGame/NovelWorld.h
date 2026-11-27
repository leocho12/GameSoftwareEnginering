#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// These five compact settlements are a gameplay adaptation, not the novel's map.
namespace novel
{
constexpr int VillageCount = 5;
constexpr int ResidentsPerVillage = 10;
constexpr int CorridorCount = VillageCount - 1;
constexpr int MonstersPerCorridor = 25;
constexpr float PlayerSpeed = 3.6f;
constexpr float VillageSpacing = PlayerSpeed * 20.0f;

struct Village
{
    const char *id;
    const char *name;
    const char *description;
    float x, z;
};

inline std::array<Village, VillageCount> &MutableVillages()
{
    static std::array<Village, VillageCount> villages{
        {{"aplia", "아플리아 외곽", "아플리아 아카데미로 향하는 교역 거점", 3, 3},
         {"kadinak", "카디낙 길목", "밤의 도시 카디낙 인근의 여관과 장터", 75, 3},
         {"hameln", "하멜른", "쿠락트 산맥 인근의 은퇴자 마을", 147, 3},
         {"kirmelt", "키르멜트 후방", "협곡 전선을 지원하는 후방 정착지", 219, 3},
         {"kurakt", "쿠락트 산록", "북부 산악 길의 작은 교역 거점", 291, 3}}};
    return villages;
}

inline const std::array<Village, VillageCount> &Villages()
{
    return MutableVillages();
}

inline std::uint32_t &LayoutVersion()
{
    static std::uint32_t version = 0;
    return version;
}

inline void ConfigureVillages(std::uint32_t seed)
{
    static std::uint32_t configuredSeed = ~std::uint32_t(0);
    if (configuredSeed == seed)
        return;

    configuredSeed = seed;
    auto &villages = MutableVillages();
    std::uint32_t state = seed ^ 0xa511e9b3u;
    auto randomUnit = [&state]()
    {
        state ^= state >> 16;
        state *= 0x7feb352du;
        state ^= state >> 15;
        state *= 0x846ca68bu;
        state ^= state >> 16;
        return float(state) / 4294967295.0f;
    };

    constexpr float Pi = 3.14159265358979323846f;
    const float heading = randomUnit() * 2.0f * Pi;
    float turn = (randomUnit() - .5f) * .4f;
    for (int i = 1; i < VillageCount; ++i)
    {
        turn = std::clamp(turn + (randomUnit() - .5f) * .5f, -.75f, .75f);
        const float angle = heading + turn;
        villages[i].x = villages[i - 1].x + VillageSpacing * std::cos(angle);
        villages[i].z = villages[i - 1].z + VillageSpacing * std::sin(angle);
    }
    ++LayoutVersion();
}

inline void RoutePoint(int route, float progress, float offset, float &x, float &z)
{
    route = std::clamp(route, 0, CorridorCount - 1);
    progress = std::clamp(progress, 0.0f, 1.0f);
    const auto &a = Villages()[route];
    const auto &b = Villages()[route + 1];
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float length = std::max(.001f, std::hypot(dx, dz));
    x = a.x + dx * progress - dz / length * offset;
    z = a.z + dz * progress + dx / length * offset;
}

inline float DistanceToRouteSquared(float x, float z, int route, float *progress = nullptr)
{
    const auto &a = Villages()[route];
    const auto &b = Villages()[route + 1];
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float lengthSquared = dx * dx + dz * dz;
    const float t = std::clamp(((x - a.x) * dx + (z - a.z) * dz) / lengthSquared,
                               0.0f,
                               1.0f);
    if (progress)
        *progress = t;
    const float px = a.x + dx * t, pz = a.z + dz * t;
    return (x - px) * (x - px) + (z - pz) * (z - pz);
}

inline int RouteAt(float x, float z)
{
    int nearest = 0;
    float best = DistanceToRouteSquared(x, z, 0);
    for (int route = 1; route < CorridorCount; ++route)
    {
        const float distance = DistanceToRouteSquared(x, z, route);
        if (distance < best)
        {
            best = distance;
            nearest = route;
        }
    }
    return nearest;
}

inline int VillageAt(float x, float z)
{
    for (int i = 0; i < VillageCount; ++i)
    {
        const auto &v = Villages()[i];
        if (x >= v.x - 11 && x <= v.x + 11 && z >= v.z - 11 && z <= v.z + 11)
            return i;
    }
    return -1;
}

inline bool OnRoad(float x, float z)
{
    for (int route = 0; route < CorridorCount; ++route)
        if (DistanceToRouteSquared(x, z, route) <= 2.5f * 2.5f)
            return true;
    return false;
}

inline bool PropBlocked(float x, float z)
{
    for (const auto &v : Villages())
    {
        if (std::abs(x - (v.x - 6)) <= .8f && std::abs(z - (v.z + 3)) <= .5f)
            return true;
        if (std::abs(x - (v.x + 8)) <= .5f && std::abs(z - (v.z + 5)) <= .5f)
            return true;
        if (std::abs(x - v.x) <= 3 && std::abs(z - (v.z + 10)) <= .25f)
            return true;
    }
    return false;
}

}
