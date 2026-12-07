// CPU-only checks. Link the RPG sources including RpgEconomy.cpp, RpgBandits.cpp and RpgExpedition.cpp; no renderer.
#include "../BaseProject_SE/SimpleGame/RpgGame.h"
#include <cassert>
#include <cmath>

namespace
{
void Advance(RpgGame &game, int frames)
{
    for (int i = 0; i < frames; ++i)
        game.Update(1.0f / 60);
}
}

int main()
{
    RpgGame game;
    for (unsigned seed = 0; seed < 64; ++seed)
    {
        game.Reset(seed);
        assert(game.Connected());
        assert(game.Fits(game.player));
        for (const auto &e : game.enemies)
            assert(game.Fits(e.position));
        for (int z = 1; z < RpgGame::Size - 1; ++z)
            for (int x = 1; x < RpgGame::Size - 1; ++x)
            {
                if (!game.Walkable(x, z))
                    continue;
                for (auto direction : {WorldPoint{1, 0}, WorldPoint{0, 1}})
                {
                    if (!game.Walkable(x + int(direction.x), z + int(direction.z)))
                        continue;
                    for (int n = 0; n <= 10; ++n)
                        assert(game.Fits({x + direction.x * n / 10, z + direction.z * n / 10}));
                }
            }
    }
    game.Reset(42);
    auto sample = game.Terrain(15, 15);
    game.Reset(42);
    assert(sample == game.Terrain(15, 15));
    game.expeditionState.progress.combatWins = 3;
    assert(game.MaxHp() == 100 && game.Defense() == 3);
    game.expeditionState.progress.combatWins = 10;
    assert(game.expeditionState.progress.WeaponSkill() == 30 && game.AttackPower() == 17);
    game.Reset(42);
    game.drops.clear();
    game.player = {3, 3};
    game.enemies.clear();
    game.enemies.push_back({{4, 3}, 14, 14});
    game.aim = {4, 3};
    game.Attack();
    assert(game.kills == 1 && game.expeditionState.progress.combatWins == 1 &&
           game.enemies[0].hp == 0);
    game.Attack();
    assert(game.kills == 1 && game.expeditionState.progress.combatWins == 1);
    game.Pickup();
    assert(game.drops.empty());

    game.Reset(42);
    game.npcs.clear();
    game.enemies.clear();
    game.world = narrative::WorldSimulation{};
    game.worldBodies.clear();
    game.drops.clear();
    game.player = {3, 3};
    game.aim = {4, 3};
    game.enemies.push_back({{4, 3}, 1000, 1000});
    float startingStamina = game.expeditionState.needs.stamina;
    game.Attack();
    float firstComboDamage = 1000 - game.enemies[0].hp;
    assert(game.attackLock > 0 && game.comboStep == 1);
    assert(game.expeditionState.needs.stamina == startingStamina - 10);
    auto lockedPosition = game.player;
    game.keys['d'] = true;
    game.Update(.1f);
    assert(game.player.x == lockedPosition.x && game.player.z == lockedPosition.z);
    game.Heal();
    assert(game.potions == 3); // Healing is blocked during an attack animation.
    game.keys['d'] = false;
    Advance(game, 37);
    game.enemies[0].hp = 1000;
    game.Attack();
    float secondComboDamage = 1000 - game.enemies[0].hp;
    assert(game.comboStep == 2 && secondComboDamage > firstComboDamage);
    Advance(game, 37);
    game.enemies[0].hp = 1000;
    game.Attack();
    float thirdComboDamage = 1000 - game.enemies[0].hp;
    assert(game.comboStep == 3 && thirdComboDamage > secondComboDamage);
    Advance(game, 37);
    game.enemies[0].hp = 1000;
    startingStamina = game.expeditionState.needs.stamina;
    game.Attack(true);
    assert(game.lastAttackHeavy && game.comboStep == 0);
    assert(game.enemies[0].hp < 1000 - thirdComboDamage);
    assert(game.expeditionState.needs.stamina < startingStamina - 20);

    game.Reset(42);
    game.npcs.clear();
    game.enemies.clear();
    game.world = narrative::WorldSimulation{};
    game.worldBodies.clear();
    game.drops.clear();
    game.player = {3, 3};
    game.enemies.push_back({{3.5f, 3}, 40, 40});
    const int initialHp = game.hp;
    assert(game.Dodge());
    game.ReceiveCombatHit(20, &game.enemies[0]);
    assert(game.hp == initialHp && game.successfulDodges == 1);
    Advance(game, 18);
    game.SetGuarding(true);
    game.ReceiveCombatHit(20, &game.enemies[0]);
    assert(game.hp == initialHp && game.successfulParries == 1);
    assert(game.enemies[0].stunTimer >= 1.2f);

    game.Reset(42);
    game.npcs.clear();
    game.enemies.clear();
    game.world = narrative::WorldSimulation{};
    game.worldBodies.clear();
    bool foundOutsidePair = false;
    for (int z = 100; z < 140 && !foundOutsidePair; ++z)
        for (int x = 100; x < 140 && !foundOutsidePair; ++x)
            if (game.Fits({float(x), float(z)}) && game.Fits({float(x + 1), float(z)}) &&
                game.LineOfSight({float(x), float(z)}, {float(x + 1), float(z)}))
            {
                game.player = {float(x), float(z)};
                foundOutsidePair = true;
            }
    assert(foundOutsidePair && !TownNpc::InTown(game.player.x, game.player.z));
    TownNpc bandit;
    bandit.id = 779;
    bandit.role = NpcRole::Outlaw;
    bandit.position = {game.player.x + 1, game.player.z};
    bandit.hostile = true;
    bandit.action = NpcAction::Attack;
    bandit.playerTarget = true;
    bandit.decisionTimer = 100;
    bandit.mind.Observe({NpcFact::Commander,
                         -1,
                         -1,
                         {game.player.x, game.player.z},
                         100,
                         1,
                         game.time,
                         true});
    game.npcs.push_back(bandit);
    game.Update(1.0f / 60);
    assert(game.npcs[0].attackTelegraph && game.npcs[0].attackWindup > .89f);
    const int hpBeforeBanditStrike = game.hp;
    Advance(game, 30);
    assert(game.hp == hpBeforeBanditStrike);
    Advance(game, 30);
    assert(game.hp < hpBeforeBanditStrike);

    game.Reset(42);
    game.npcs.clear();
    game.enemies.clear();
    game.world = narrative::WorldSimulation{};
    game.worldBodies.clear();
    game.drops.clear();
    game.player = {3, 3};
    game.aim = {4, 3};
    TownNpc victim;
    victim.id = 777;
    victim.name = "시험 주민";
    victim.position = {4, 3};
    victim.hp = 1;
    victim.silver = 5;
    game.npcs.push_back(victim);
    TownNpc witness;
    witness.id = 778;
    witness.name = "목격 경비";
    witness.role = NpcRole::Guard;
    witness.position = {3, 4};
    game.npcs.push_back(witness);
    game.Attack();
    assert(game.npcs[0].hp == 0 && game.npcs[0].hostile);
    assert(game.npcs[1].hostile && game.npcs[1].hostileUntil > game.time);
    assert(!game.rumors.empty());
    assert(game.drops.size() == 1 && game.drops[0].silver == 3);
    assert(game.drops[0].sourceNpc == victim.id);
    game.player = {4, 3};
    game.Pickup();
    assert(game.silver == 13 && game.drops.empty());
    assert(!game.economyEvents.empty() && game.economyEvents.back().kind == "npc_loot");

    game.Reset(42);
    game.hp = 30;
    game.potions = 1;
    game.Heal();
    assert(game.hp == 80 && game.potions == 0);
    game.paused = true;
    auto before = game.player;
    game.keys['w'] = true;
    game.Update(.1f);
    assert(game.player.x == before.x && game.player.z == before.z);
    game.Reset(42);
    game.enemies.clear();
    game.keys['d'] = true;
    for (int i = 0; i < 1800; ++i)
        game.Update(1.0f / 60);
    assert(game.Fits(game.player));
    game.hp = 0;
    int victories = game.expeditionState.progress.combatWins;
    game.Attack();
    game.Update(.1f);
    assert(game.expeditionState.progress.combatWins == victories);
    game.ClearInput();
    assert(!game.keys['d'] && !game.firing);
}
