// Link RpgGame, RpgEconomy, RpgBandits, RpgWorld, RpgExpedition, WorldSimulation, TownNpc, TownKnowledge, DollBehavior.
#include "../BaseProject_SE/SimpleGame/RpgGame.h"
#include <cassert>
#include <cmath>

namespace
{
void Isolate(RpgGame &game)
{
    game.Reset(42);
    game.npcs.clear();
    game.world = narrative::WorldSimulation{};
    game.worldBodies.clear();
    game.banditGroups.clear();
    game.enemies.clear();
    game.player = {3, 3};
}

void Advance(RpgGame &game, int frames)
{
    for (int i = 0; i < frames; ++i)
        game.Update(1.0f / 60);
}
}

int main()
{
    RpgGame game;
    game.Reset(42);
    assert(game.enemies.size() == 100 && game.banditGroups.size() == 40);
    for (int corridor = 0; corridor < 4; ++corridor)
    {
        int count = 0;
        for (const auto &enemy : game.enemies)
            if (enemy.band / 10 == corridor)
            {
                ++count;
                assert(enemy.hp > 0 && game.Fits(enemy.position));
            }
        assert(count == 25);
    }
    Isolate(game);
    game.enemies.push_back({{3.5f, 3}, 40, 40});
    Advance(game, 60);
    assert(game.hp == 100);
    assert(game.enemies[0].action == BanditAction::Observe);
    game.aim = game.enemies[0].position;
    game.Attack();
    Advance(game, 1);
    assert(game.enemies[0].action == BanditAction::Attack);
    assert(game.enemies[0].attackTelegraph && game.hp == 100);
    Advance(game, 60);
    assert(game.hp < 100);

    Isolate(game);
    game.enemies.push_back({{4, 3}, 5, 40});
    game.enemies[0].traits.selfPreservation = .8f;
    Advance(game, 1);
    assert(game.enemies[0].action == BanditAction::Retreat);
    assert(game.enemies[0].reason == std::string("low_health_retreat"));

    Isolate(game);
    game.enemies.push_back({{3.5f, 3}, 40, 40});
    game.enemies[0].action = BanditAction::Attack;
    game.enemies[0].decisionTimer = 100;
    game.enemies[0].seesPlayer = true;
    game.enemies[0].appearance = 0;
    game.enemies[0].provokedUntil = 100;
    game.enemies[0].lastSeen = game.player;
    game.enemies[0].memoryUntil = 100;
    game.Update(1.0f / 60);
    assert(game.enemies[0].attackTelegraph);
    assert(game.enemies[0].attackWindup > .8f); // Bandits commit to a slower heavy strike.
    Advance(game, 30);
    assert(game.enemies[0].attackTelegraph);
    assert(game.hp == 100); // Telegraph gives the player a response window.
    Advance(game, 30);
    assert(!game.enemies[0].attackTelegraph);
    assert(game.hp < 100); // The strike resolves after the wind-up.

    Isolate(game);
    RpgEnemy wolf{{3, 5}, 40, 40};
    wolf.band = 0;
    wolf.appearance = 1;
    wolf.action = BanditAction::Attack;
    wolf.seesPlayer = true;
    wolf.memoryUntil = 100;
    wolf.provokedUntil = 100;
    wolf.lastSeen = game.player;
    wolf.decisionTimer = 100;
    game.enemies.push_back(wolf);
    Advance(game, 1);
    const auto flankGoal = game.enemies[0].locomotion.goal;
    assert(std::abs(flankGoal.x - game.player.x) > .5f ||
           std::abs(flankGoal.z - game.player.z) > .5f);

    Isolate(game);
    game.enemies = {{{4, 3}, 40, 40}, {{5, 3}, 40, 40}, {{6, 3}, 40, 40}};
    game.enemies[0].band = game.enemies[1].band = 0;
    game.enemies[2].band = 1;
    game.aim = {4, 3};
    game.Attack();
    assert(game.enemies[1].provokedUntil > game.time);
    assert(game.enemies[2].provokedUntil < game.time);

    Isolate(game);
    assert(!game.QuestReady());
    game.visitedVillages.fill(true);
    game.kills = 12;
    assert(!game.QuestReady()); // Old kill/visit counters cannot complete a rescue.
    game.expeditionState.rescue.stage = expedition::RescueStage::Returned;
    assert(game.QuestReady());
    TownNpc guard;
    guard.role = NpcRole::Guard;
    guard.position = {3, 3};
    game.npcs.push_back(guard);
    int silver = game.silver;
    game.InteractNpc();
    assert(game.silver == silver); // Opening the dialogue never awards a quest.
    game.NpcChoice(3);
    assert(game.expeditionState.rescue.stage == expedition::RescueStage::Completed);
    assert(game.silver == silver + 12);
    game.NpcChoice(3);
    assert(game.silver == silver + 12);
    game.Reset(42);
    assert(game.itemsCollected == 0 && !game.QuestReady());
}
