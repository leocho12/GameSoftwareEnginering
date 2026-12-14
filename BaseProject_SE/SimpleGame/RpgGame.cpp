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
    karma = 100;
    playerMoveSpeed = novel::PlayerSpeed;
    potions = 3;
    silver = 10;
    kills = itemsCollected = 0;
    storyJournalOpen = false;
    economyEvents.clear();
    time = attackCooldown = hurt = 0;
    attackStarted = -100;
    attackLock = dodgeTimer = dodgeCooldown = parryWindow = comboTimer = 0;
    dodgeDirectionX = dodgeDirectionZ = 0;
    comboStep = successfulDodges = successfulParries = 0;
    parryFlash = dodgeFlash = 0;
    guarding = lastAttackHeavy = false;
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
    guarding = false;
    parryWindow = 0;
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

void RpgGame::Attack(bool heavy)
{
    if (paused || hp <= 0 || attackCooldown > 0 || attackLock > 0 || guarding || dodgeTimer > 0 ||
        talkingNpc >= 0 || inventory || storyJournalOpen)
        return;
    const float staminaCost = heavy ? 22.0f : 10.0f;
    if (!expeditionState.needs.SpendStamina(staminaCost))
    {
        attackCooldown = .25f;
        Notify("기력이 부족합니다. 공격을 멈추고 회복하거나 마을에서 쉬세요.");
        return;
    }
    expeditionState.resting = false;
    expeditionState.needs.fatigue = std::min(100.0f,
                                             expeditionState.needs.fatigue + (heavy ? .55f : .25f));
    EmitNoise(player, keys['c'] ? (heavy ? 9.0f : 4.0f) : (heavy ? 18.0f : 10.0f));
    attackCooldown = heavy ? .78f : .32f;
    // Keep movement and healing locked for the full visual attack clip.
    attackLock = heavy ? .82f : .6f;
    attackStarted = time;
    lastAttackHeavy = heavy;
    float multiplier = heavy ? 1.8f : 1.0f;
    if (heavy)
    {
        comboStep = 0;
        comboTimer = 0;
    }
    else
    {
        comboStep = comboTimer > 0 ? comboStep % 3 + 1 : 1;
        comboTimer = .9f;
        const float comboMultiplier[] = {1.0f, 1.15f, 1.35f};
        multiplier = comboMultiplier[comboStep - 1];
    }
    const int damage = std::max(1, int(std::round(AttackPower() * multiplier)));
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
        if (forward >= 0 && forward < nearest && side < (heavy ? .9f : .5f) &&
            LineOfSight(player, e.position))
        {
            target = i;
            nearest = forward;
        }
    }
    for (int i = 0; i < int(npcs.size()); ++i)
    {
        const auto &npc = npcs[i];
        if (npc.hp <= 0)
            continue;
        float ex = npc.position.x - player.x, ez = npc.position.z - player.z;
        float forward = ex * dx + ez * dz, side = std::abs(ex * dz - ez * dx);
        if (forward >= 0 && forward < nearest && side < (heavy ? .9f : .5f) &&
            LineOfSight(player, {npc.position.x, npc.position.z}))
        {
            npcTarget = i;
            nearest = forward;
        }
    }
    WorldPoint end{player.x + dx * 6, player.z + dz * 6};
    int karmaLoss = 0;
    if (npcTarget >= 0)
    {
        auto &npc = npcs[npcTarget];
        end = {npc.position.x, npc.position.z};
        const bool wasPeaceful = !npc.hostile && npc.criminalUntil <= time;
        npc.hp = std::max(0.0f, npc.hp - damage);
        npc.recovery = 0;
        npc.hostile = true;
        npc.hostileUntil = time + 45;
        npc.decisionTimer = 0;
        npc.Remember("attacked_by_player");
        if (npc.role == NpcRole::Guard)
        {
            karmaLoss = std::min(15, karma);
            karma -= karmaLoss;
            npc.playerAssaultUntil = time + 45;
            npc.mind.Observe({NpcFact::Commander,
                              -1,
                              npc.id,
                              {player.x, player.z},
                              float(hp),
                              1,
                              time,
                              true,
                              true});
            npc.goal = {player.x, player.z};
            npc.decisionTimer = 0;
        }
        if (npc.role == NpcRole::Outlaw || npc.role == NpcRole::Bully)
        {
            npc.serviceCooldown = 0;
            npc.mind.Observe({NpcFact::Commander,
                              -1,
                              npc.id,
                              {player.x, player.z},
                              float(hp),
                              1,
                              time,
                              true,
                              true});
            npc.goal = {player.x, player.z};
            npc.decisionTimer = 0;
        }
        if (wasPeaceful)
        {
            int witnesses = 0;
            for (auto &observer : npcs)
                if (observer.hp > 0 && observer.id != npc.id &&
                    (observer.role == NpcRole::Guard || observer.role == NpcRole::Hunter) &&
                    Distance({observer.position.x, observer.position.z},
                             {npc.position.x, npc.position.z}) <= 8 &&
                    LineOfSight({observer.position.x, observer.position.z},
                                {npc.position.x, npc.position.z}))
                {
                    observer.hostile = true;
                    observer.hostileUntil = time + 45;
                    if (observer.role == NpcRole::Guard || observer.role == NpcRole::Hunter)
                    {
                        observer.playerAssaultUntil = time + 45;
                        observer.mind.Observe({NpcFact::Commander,
                                               -1,
                                               observer.id,
                                               {player.x, player.z},
                                               float(hp),
                                               1,
                                               time,
                                               true,
                                               true});
                    }
                    observer.decisionTimer = 0;
                    observer.Remember("witnessed_player_assault");
                    ++witnesses;
                }
            AddLocalRumor({npc.position.x, npc.position.z}, "주민을 공격한 모험가를 경비가 찾고 있다.", -1);
            if (npc.role != NpcRole::Guard)
                Notify(witnesses > 0 ? "주민 공격을 목격한 경비가 적대했습니다."
                                     : "주민이 공격받았습니다. 주변에 소란이 퍼집니다.");
        }
        if (npc.hp == 0)
        {
            RecoverStolenGoods(npc);
            const int loot = std::min(3, npc.silver);
            npc.silver -= loot;
            if (loot > 0)
                drops.push_back({{npc.position.x, npc.position.z}, false, false, loot, npc.id});
            if (drops.size() > 128)
                drops.erase(drops.begin());
            Notify("NPC를 쓰러뜨렸습니다.");
        }
        if (npc.role == NpcRole::Guard)
        {
            const bool crossedWaryThreshold = karmaLoss > 0 && karma <= 50 && karma + karmaLoss > 50;
            if (crossedWaryThreshold)
                Notify("카르마가 절반 이하입니다. 시야에 든 주민들이 경계합니다.");
            else
                Notify("경비를 공격했습니다. 카르마 -" + std::to_string(karmaLoss) +
                       " · 주변 경비가 반격합니다.");
        }
    }
    else if (target >= 0)
    {
        auto &e = enemies[target];
        end = e.position;
        ProvokeBand(e);
        DamageMonster(e, damage, true);
        if (heavy && e.hp > 0)
        {
            e.stunTimer = std::max(e.stunTimer, .45f);
            e.attackWindup = 0;
        }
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
    shots.push_back({player, end, .22f, target >= 0 || npcTarget >= 0, heavy});
}

bool RpgGame::Dodge()
{
    if (paused || hp <= 0 || dodgeCooldown > 0 || attackLock > 0 || guarding || talkingNpc >= 0 ||
        inventory || storyJournalOpen)
        return false;
    if (!expeditionState.needs.SpendStamina(16))
    {
        Notify("회피할 기력이 부족합니다.");
        return false;
    }

    const float right = float(keys['d']) - float(keys['a']);
    const float up = float(keys['w']) - float(keys['s']);
    float dx = .745f * right - .667f * up;
    float dz = -.667f * right - .745f * up;
    float length = std::hypot(dx, dz);
    if (length < .01f)
    {
        dx = player.x - aim.x;
        dz = player.z - aim.z;
        length = std::hypot(dx, dz);
    }
    if (length < .01f)
    {
        dx = -1;
        dz = 0;
        length = 1;
    }
    dodgeDirectionX = dx / length;
    dodgeDirectionZ = dz / length;
    dodgeTimer = .24f;
    dodgeCooldown = .8f;
    guarding = false;
    parryWindow = 0;
    comboStep = 0;
    comboTimer = 0;
    expeditionState.resting = false;
    EmitNoise(player, 5.0f);
    return true;
}

void RpgGame::SetGuarding(bool active)
{
    if (!active)
    {
        guarding = false;
        parryWindow = 0;
        return;
    }
    if (paused || hp <= 0 || attackLock > 0 || dodgeTimer > 0 || talkingNpc >= 0 || inventory ||
        storyJournalOpen)
        return;
    if (!guarding)
    {
        guarding = true;
        parryWindow = .20f;
        expeditionState.resting = false;
    }
}

void RpgGame::ReceiveCombatHit(int damage, RpgEnemy *attacker, TownNpc *attackerNpc)
{
    if (hp <= 0 || damage <= 0)
        return;
    if (dodgeTimer > 0)
    {
        ++successfulDodges;
        dodgeFlash = .35f;
        if (attacker)
            attacker->decisionTimer = 0;
        return;
    }
    if (guarding)
    {
        if (parryWindow > 0 && expeditionState.needs.SpendStamina(8))
        {
            ++successfulParries;
            parryFlash = .62f;
            if (attacker)
            {
                attacker->stunTimer = std::max(attacker->stunTimer, 1.25f);
                attacker->attackWindup = 0;
                attacker->attackTelegraph = false;
                attacker->cooldown = std::max(attacker->cooldown, .7f);
            }
            if (attackerNpc)
            {
                attackerNpc->stunTimer = std::max(attackerNpc->stunTimer, 1.25f);
                attackerNpc->attackWindup = 0;
                attackerNpc->attackTelegraph = false;
                attackerNpc->cooldown = std::max(attackerNpc->cooldown, .7f);
            }
            guarding = false;
            parryWindow = 0;
            Notify("정확 방어! 적이 잠시 비틀거립니다.");
            return;
        }
        if (expeditionState.needs.SpendStamina(6))
        {
            damage = std::max(1, damage / 4);
            Notify("공격을 막았습니다.");
        }
        else
        {
            guarding = false;
            parryWindow = 0;
            Notify("기력이 바닥나 방어가 무너졌습니다.");
        }
    }
    hp = std::max(0, hp - std::max(1, damage - Defense()));
    hurt = .2f;
    parryFlash = 0;
    dodgeFlash = 0;
    EmitNoise(player, damage >= 10 ? 14.0f : 8.0f);
    if (hp == 0)
    {
        ClearInput();
        Notify("전투 불능 · Enter로 같은 맵에서 다시 시작");
    }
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
                                       const int amount = std::max(1, d.silver);
                                       silver += amount;
                                       RecordEconomy(d.sourceNpc >= 0 ? "npc_loot" : "salvage",
                                                     d.sourceNpc >= 0 ? d.sourceNpc : -2,
                                                     -1,
                                                     amount);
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
    if (attackLock > 0 || guarding || dodgeTimer > 0)
    {
        Notify("전투 동작이 끝난 뒤 회복약을 사용할 수 있습니다.");
        return;
    }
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
    attackLock = std::max(0.0f, attackLock - dt);
    dodgeTimer = std::max(0.0f, dodgeTimer - dt);
    dodgeCooldown = std::max(0.0f, dodgeCooldown - dt);
    parryWindow = std::max(0.0f, parryWindow - dt);
    comboTimer = std::max(0.0f, comboTimer - dt);
    hurt = std::max(0.0f, hurt - dt);
    parryFlash = std::max(0.0f, parryFlash - dt);
    dodgeFlash = std::max(0.0f, dodgeFlash - dt);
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
    bool sprinting = keys['g'] && !keys['c'] && !guarding && expeditionState.needs.CanSprint();
    if (keys['c'])
        speed *= .55f;
    else if (sprinting)
        speed *= 1.5f;
    if (guarding)
        speed *= .35f;
    playerMoveSpeed = speed;
    if (dodgeTimer > 0 && !inputBlocked)
        Move(player, dodgeDirectionX * 8.5f * dt, dodgeDirectionZ * 8.5f * dt);
    else if (length > 0 && !inputBlocked && attackLock <= 0)
        Move(player,
             (.745f * right - .667f * up) / length * speed * dt,
             (-.667f * right - .745f * up) / length * speed * dt);
    moving = Distance(before, player) > .00001f;
    if (!inputBlocked && talkingActor == 0 && firing)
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
