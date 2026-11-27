#include "stdafx.h"
#include "RpgGame.h"
#include <algorithm>
#include <cmath>
#include <queue>

namespace
{
float Distance(WorldPoint a, WorldPoint b)
{
    return std::hypot(a.x - b.x, a.z - b.z);
}

}

RpgGame::RpgGame()
{
    Reset(std::random_device{}());
}

int RpgGame::MaxHp() const
{
    return 100;
}

int RpgGame::AttackPower() const
{
    return 14 + expeditionState.progress.WeaponSkill() / 10;
}

int RpgGame::Defense() const
{
    return expeditionState.progress.Veteran() ? 3 : 2;
}

RpgGame::Ground RpgGame::Terrain(int x, int z) const
{
    if (TownNpc::InTown(float(x), float(z)) || novel::OnRoad(float(x), float(z)))
        return Ground::Dirt;
    // Coordinate hashing generates the same world without storing visited ground.
    // Isolated obstacle cells leave two-cell-wide connected corridors everywhere.
    auto mod3 = [](int value)
    {
        int remainder = value % 3;
        return remainder < 0 ? remainder + 3 : remainder;
    };
    if ((x >= 0 && x <= 6 && z >= 0 && z <= 6) || mod3(x) != 1 || mod3(z) != 1)
        return Ground::Dirt;
    uint32_t hash = seed ^ (uint32_t(x) * 0x9e3779b9u) ^ (uint32_t(z) * 0x85ebca6bu);
    hash ^= hash >> 16;
    hash *= 0x7feb352du;
    hash ^= hash >> 15;
    hash *= 0x846ca68bu;
    hash ^= hash >> 16;
    if (hash % 10 < 3)
        return Ground::Dirt;
    return hash % 4 == 0 ? Ground::Rock : Ground::Tree;
}

bool RpgGame::Walkable(int x, int z) const
{
    if (novel::PropBlocked(float(x), float(z)))
        return false;
    for (const auto &building : TownNpc::Buildings())
        if (std::abs(float(x) - building.x) <= building.width * .5f &&
            std::abs(float(z) - building.z) <= building.depth * .5f)
            return false;
    return Terrain(x, z) == Ground::Dirt;
}

bool RpgGame::Fits(WorldPoint p) const
{
    // Four corners provide clearance for a continuous .44-unit wide collision box.
    for (float dx : {-.22f, .22f})
        for (float dz : {-.22f, .22f})
            if (!Walkable(int(std::floor(p.x + dx + .5f)), int(std::floor(p.z + dz + .5f))))
                return false;
    return true;
}

bool RpgGame::Connected() const
{
    // Audit a player-centered window, including negative world coordinates.
    int originX = int(std::floor(player.x + .5f)) - Size / 2;
    int originZ = int(std::floor(player.z + .5f)) - Size / 2;
    std::array<bool, Size * Size> seen{};
    std::queue<int> pending;
    int start = (Size / 2) * Size + Size / 2;
    if (!Walkable(originX + Size / 2, originZ + Size / 2))
        return false;
    pending.push(start);
    seen[start] = true;
    int count = 0, total = 0;
    for (int z = 0; z < Size; ++z)
        for (int x = 0; x < Size; ++x)
            total += Walkable(originX + x, originZ + z) ? 1 : 0;
    while (!pending.empty())
    {
        int i = pending.front();
        pending.pop();
        ++count;
        for (auto d : {WorldPoint{1, 0}, WorldPoint{-1, 0}, WorldPoint{0, 1}, WorldPoint{0, -1}})
        {
            int x = i % Size + int(d.x), z = i / Size + int(d.z);
            if (x < 0 || z < 0 || x >= Size || z >= Size)
                continue;
            int j = z * Size + x;
            if (!seen[j] && Walkable(originX + x, originZ + z))
            {
                seen[j] = true;
                pending.push(j);
            }
        }
    }
    return count == total;
}

void RpgGame::Reset(uint32_t newSeed)
{
    dollTraining.Stop();
    seed = newSeed;
    novel::ConfigureVillages(seed);
    random.seed(seed);
    const auto &startingVillage = novel::Villages().front();
    player = {startingVillage.x, startingVillage.z};
    aim = {startingVillage.x + 1, startingVillage.z};
    hp = 100;
    playerMoveSpeed = novel::PlayerSpeed;
    potions = 3;
    silver = 10;
    kills = itemsCollected = 0;
    storyJournalOpen = false;
    economyEvents.clear();
    time = attackCooldown = hurt = 0;
    attackStarted = -100;
    paused = inventory = moving = false;
    ClearInput();
    enemies.clear();
    drops.clear();
    shots.clear();
    fires.clear();
    InitializeTown();
    InitializeWorld();
    InitializeBandits();
    InitializeExpedition();
    drops.push_back({{player.x + 1, player.z}, true});
    Notify("실종 사냥꾼: 출발지 경비에게 F → 3으로 단서를 문의하세요. L: 일지");
}

void RpgGame::ClearInput()
{
    keys.fill(false);
    firing = false;
    moving = false;
}

void RpgGame::Move(WorldPoint &p, float x, float z)
{
    WorldPoint next{p.x + x, p.z};
    if (Fits(next))
        p = next;
    next = {p.x, p.z + z};
    if (Fits(next))
        p = next;
}

bool RpgGame::LineOfSight(WorldPoint a, WorldPoint b) const
{
    int steps = std::max(1, int(std::ceil(Distance(a, b) / .1f)));
    for (int i = 0; i <= steps; ++i)
    {
        float t = float(i) / steps;
        if (!Walkable(int(std::floor(a.x + (b.x - a.x) * t + .5f)),
                      int(std::floor(a.z + (b.z - a.z) * t + .5f))))
            return false;
    }
    return true;
}

void RpgGame::Notify(const std::string &text)
{
    message = text;
    messageTime = 4;
}

void RpgGame::Attack()
{
    if (paused || hp <= 0 || attackCooldown > 0 || talkingNpc >= 0 || inventory || storyJournalOpen)
        return;
    if (!expeditionState.needs.SpendStamina(10))
    {
        attackCooldown = .25f;
        Notify("기력이 부족합니다. 공격을 멈추고 회복하거나 마을에서 쉬세요.");
        return;
    }
    expeditionState.resting = false;
    expeditionState.needs.fatigue = std::min(100.0f, expeditionState.needs.fatigue + .25f);
    EmitNoise(player, keys['c'] ? 4.0f : 10.0f);
    attackCooldown = .4f;
    attackStarted = time;
    float dx = aim.x - player.x, dz = aim.z - player.z, length = std::hypot(dx, dz);
    if (length < .01f)
    {
        dx = 1;
        dz = 0;
        length = 1;
    }
    dx /= length;
    dz /= length;
    int target = -1, npcTarget = -1;
    float nearest = 6;
    for (int i = 0; i < int(enemies.size()); ++i)
    {
        const auto &e = enemies[i];
        if (e.hp <= 0)
            continue;
        float ex = e.position.x - player.x, ez = e.position.z - player.z;
        float forward = ex * dx + ez * dz, side = std::abs(ex * dz - ez * dx);
        if (forward >= 0 && forward < nearest && side < .5f && LineOfSight(player, e.position))
        {
            target = i;
            nearest = forward;
        }
    }
    for (int i = 0; i < int(npcs.size()); ++i)
    {
        const auto &npc = npcs[i];
        if ((!npc.hostile && npc.criminalUntil <= time) || npc.hp <= 0 ||
            (TownNpc::InTown(npc.position.x, npc.position.z) && npc.criminalUntil <= time))
            continue;
        float ex = npc.position.x - player.x, ez = npc.position.z - player.z;
        float forward = ex * dx + ez * dz, side = std::abs(ex * dz - ez * dx);
        if (forward >= 0 && forward < nearest && side < .5f &&
            LineOfSight(player, {npc.position.x, npc.position.z}))
        {
            npcTarget = i;
            nearest = forward;
        }
    }
    WorldPoint end{player.x + dx * 6, player.z + dz * 6};
    if (npcTarget >= 0)
    {
        auto &npc = npcs[npcTarget];
        end = {npc.position.x, npc.position.z};
        npc.hp = std::max(0.0f, npc.hp - AttackPower());
        npc.recovery = 0;
        npc.Remember("player_retaliated");
        if (npc.hp == 0)
        {
            RecoverStolenGoods(npc);
            Notify("적대 NPC를 제압했습니다. 도난 은화은 피해자에게 반환됩니다.");
        }
    }
    else if (target >= 0)
    {
        auto &e = enemies[target];
        end = e.position;
        ProvokeBand(e);
        DamageMonster(e, AttackPower(), true);
    }
    else
    {
        for (float d = .1f; d <= 6; d += .1f)
        {
            WorldPoint p{player.x + dx * d, player.z + dz * d};
            if (!Walkable(int(std::floor(p.x + .5f)), int(std::floor(p.z + .5f))))
            {
                end = p;
                break;
            }
        }
    }
    shots.push_back({player, end, .12f});
}

void RpgGame::Pickup()
{
    if (paused || hp <= 0 || talkingNpc >= 0 || inventory || storyJournalOpen)
        return;
    int count = 0;
    drops.erase(std::remove_if(drops.begin(),
                               drops.end(),
                               [&](const RpgDrop &d)
                               {
                                   if (Distance(d.position, player) > 1.5f ||
                                       !LineOfSight(player, d.position))
                                       return false;
                                   if (d.clue)
                                       LearnRescueClue(2);
                                   else if (d.potion)
                                       ++potions;
                                   else
                                   {
                                       ++silver;
                                       RecordEconomy("salvage", -2, -1, 1);
                                   }
                                   ++count;
                                   ++itemsCollected;
                                   return true;
                               }),
                drops.end());
    Notify(count ? std::to_string(count) + "개 아이템 획득"
                 : "주변에 획득 가능한 아이템이 없습니다.");
}

void RpgGame::Heal()
{
    if (paused || hp <= 0 || talkingNpc >= 0 || storyJournalOpen)
        return;
    if (potions <= 0)
    {
        Notify("회복약이 없습니다.");
        return;
    }
    if (hp == MaxHp())
    {
        Notify("체력이 가득 찼습니다.");
        return;
    }
    --potions;
    hp = std::min(MaxHp(), hp + MaxHp() / 2);
    Notify("회복약 사용: 최대 체력의 50% 회복");
}

void RpgGame::Update(float dt)
{
    if (dollTraining.active)
    {
        if (!paused)
            dollTraining.Update(dt);
        return;
    }
    if (paused || hp <= 0)
        return;
    float remaining = std::clamp(dt, 0.0f, .1f);
    while (remaining > 0 && hp > 0)
    {
        float step = std::min(remaining, 1.0f / 60);
        Step(step);
        remaining -= step;
    }
}

void RpgGame::Step(float dt)
{
    time += dt;
    attackCooldown = std::max(0.0f, attackCooldown - dt);
    hurt = std::max(0.0f, hurt - dt);
    messageTime = std::max(0.0f, messageTime - dt);
    if (messageTime == 0)
        message.clear();
    for (auto &s : shots)
        s.life -= dt;
    shots.erase(std::remove_if(shots.begin(),
                               shots.end(),
                               [](const RpgShot &s)
                               {
                                   return s.life <= 0;
                               }),
                shots.end());
    // Screen-relative WASD mapped to the fixed quarter-view camera axes.
    float right = float(keys['d']) - float(keys['a']), up = float(keys['w']) - float(keys['s']);
    float length = std::hypot(right, up);
    WorldPoint before = player;
    bool inputBlocked = talkingNpc >= 0 || inventory || storyJournalOpen;
    float speed = novel::PlayerSpeed;
    bool sprinting = keys['g'] && !keys['c'] && expeditionState.needs.CanSprint();
    if (keys['c'])
        speed *= .55f;
    else if (sprinting)
        speed *= 1.5f;
    playerMoveSpeed = speed;
    if (length > 0 && !inputBlocked)
        Move(player,
             (.745f * right - .667f * up) / length * speed * dt,
             (-.667f * right - .745f * up) / length * speed * dt);
    moving = Distance(before, player) > .00001f;
    if (!inputBlocked && talkingActor == 0 && (firing || keys[' ']))
        Attack();
    UpdateExpedition(dt, Distance(before, player), sprinting);
    if (hp <= 0)
        return;
    UpdateWorld(dt);
    UpdateTown(dt);
    if (hp <= 0)
    {
        expeditionState.rescue.stage = expedition::RescueStage::Failed;
        return;
    }
    UpdateBandits(dt);
    UpdateRescue(dt);
}
