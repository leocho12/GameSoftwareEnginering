#include "stdafx.h"
#include "RpgGame.h"
#include "Platform.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <locale>

namespace
{
TownNpc *FindNpc(std::vector<TownNpc> &npcs, int id)
{
    auto found = std::find_if(npcs.begin(),
                              npcs.end(),
                              [id](const TownNpc &npc)
                              {
                                  return npc.id == id;
                              });
    return found == npcs.end() ? nullptr : &*found;
}

float Distance(DollPoint a, DollPoint b)
{
    return std::hypot(a.x - b.x, a.z - b.z);
}
}

bool RpgGame::TransferSilver(int &from, int &to, int amount)
{
    if (&from == &to || amount <= 0 || from < amount ||
        to > std::numeric_limits<int>::max() - amount)
        return false;
    from -= amount;
    to += amount;
    return true;
}

void RpgGame::DecideRobbery(TownNpc &npc)
{
    npc.robberyTarget = -1;
    const bool isSwindler = npc.role == NpcRole::Swindler;
    if ((!isSwindler && npc.role != NpcRole::Outlaw && npc.role != NpcRole::Bully) ||
        npc.robberyCooldown > 0 || npc.hp < 35)
        return;
    float best = -1;
    int guards = 0;
    for (const auto &entry : npc.mind.knowledge)
    {
        const auto &fact = entry.second;
        if (fact.kind != NpcFact::Ally || fact.Confidence(time) <= .25f || fact.hp <= 0)
            continue;
        auto *other = FindNpc(npcs, fact.subject);
        if (other && other->role == NpcRole::Guard && Distance(npc.position, fact.position) < 6)
            ++guards;
    }
    for (const auto &entry : npc.mind.knowledge)
    {
        const auto &fact = entry.second;
        auto *victim = FindNpc(npcs, fact.subject);
        if (fact.kind != NpcFact::Ally || fact.Confidence(time) <= .25f || fact.hp <= 0 ||
            fact.carriedSilver <= 0 || !victim || victim->id == npc.id ||
            victim->role == NpcRole::Guard || victim->role == NpcRole::Outlaw ||
            victim->role == NpcRole::Bully || victim->role == NpcRole::Swindler ||
            (talkingNpc >= 0 && npcs[talkingNpc].id == victim->id))
            continue;
        float score = .45f + npc.traits.aggression * .4f + (npc.silver < 4 ? .3f : 0) +
                      std::min(fact.carriedSilver, 10) * .015f - guards * .4f -
                      Distance(npc.position, fact.position) * .015f;
        if (score > best)
        {
            best = score;
            npc.robberyTarget = victim->id;
            npc.goal = fact.position;
        }
    }
    if (npc.robberyTarget >= 0)
        npc.scores[int(isSwindler ? NpcAction::Fraud : NpcAction::Rob)] = best;
}

void RpgGame::StepRobbery(TownNpc &npc, float dt)
{
    auto *victim = FindNpc(npcs, npc.robberyTarget);
    if (!victim || victim->hp <= 0 || victim->silver <= 0 ||
        (talkingNpc >= 0 && npcs[talkingNpc].id == victim->id))
    {
        npc.robberyProgress = 0;
        npc.decisionTimer = 0;
        return;
    }
    const auto *known = npc.mind.Find(NpcFact::Ally, victim->id, time);
    if (!known)
    {
        npc.robberyProgress = 0;
        npc.decisionTimer = 0;
        return;
    }
    if (Distance(npc.position, victim->position) > 1.25f ||
        !LineOfSight({npc.position.x, npc.position.z}, {victim->position.x, victim->position.z}))
    {
        npc.robberyProgress = 0;
        MoveNpc(npc, {known->position.x, known->position.z}, dt);
        return;
    }
    if (npc.robberyProgress <= 0)
        ReportNpcCrime(npc, *victim, 8);
    npc.robberyProgress += dt;
    if (npc.robberyProgress >= 2)
    {
        if (npc.role == NpcRole::Swindler)
            ResolveFraud(npc.id, victim->id);
        else
            ResolveRobbery(npc.id, victim->id);
        npc.robberyProgress = 0;
        npc.decisionTimer = 0;
    }
}

bool RpgGame::ResolveFraud(int swindlerId, int victimId)
{
    auto *swindler = FindNpc(npcs, swindlerId), *victim = FindNpc(npcs, victimId);
    if (!swindler || !victim || swindler == victim || swindler->hp <= 0 || victim->hp <= 0 ||
        swindler->role != NpcRole::Swindler || victim->role == NpcRole::Guard ||
        victim->role == NpcRole::Outlaw || victim->role == NpcRole::Bully ||
        victim->role == NpcRole::Swindler || swindler->robberyCooldown > 0 ||
        Distance(swindler->position, victim->position) > 1.25f ||
        !LineOfSight({swindler->position.x, swindler->position.z},
                     {victim->position.x, victim->position.z}))
        return false;

    const int amount = std::min(2, victim->silver);
    if (!TransferSilver(victim->silver, swindler->silver, amount))
        return false;

    swindler->stolenGoods[victimId] += amount;
    swindler->robberyCooldown = 45;
    swindler->trust = std::max(0.0f, swindler->trust - .1f);
    victim->robbedUntil = time + 12;
    victim->Remember("bought_fake_goods_from_" + std::to_string(swindlerId));
    swindler->Remember("npc_fraud_success");
    ReportNpcCrime(*swindler, *victim, 30);
    RecordEconomy("npc_fraud", victimId, swindlerId, amount);
    AddLocalRumor({swindler->position.x, swindler->position.z},
                  "장터에서 가짜 물건 사기가 일어나 경비가 수사 중이라고 한다.",
                  -1);
    if (std::hypot(player.x - swindler->position.x, player.z - swindler->position.z) < 12 &&
        LineOfSight(player, {swindler->position.x, swindler->position.z}))
        Notify(swindler->name + "이(가) " + victim->name + "을 속여 은화 " +
               std::to_string(amount) + "개를 챙겼습니다.");
    LogNpc(*swindler, "npc_fraud_success");
    LogNpc(*victim, "npc_fraud_victim");
    return true;
}

void RpgGame::ReportNpcCrime(TownNpc &perpetrator, TownNpc &victim, float duration)
{
    perpetrator.hostile = true;
    perpetrator.criminalUntil = std::max(perpetrator.criminalUntil, time + duration);
    perpetrator.hostileUntil = std::max(perpetrator.hostileUntil, time + duration);
    for (auto &observer : npcs)
        if (observer.id != perpetrator.id && observer.hp > 0 &&
            Distance(observer.position, perpetrator.position) <= 8 &&
            LineOfSight({observer.position.x, observer.position.z},
                        {perpetrator.position.x, perpetrator.position.z}))
        {
            observer.mind.Observe({NpcFact::Crime,
                                   perpetrator.id,
                                   victim.id,
                                   perpetrator.position,
                                   perpetrator.hp,
                                   1,
                                   time,
                                   true,
                                   true});
            observer.decisionTimer = 0;
            if (observer.role == NpcRole::Guard || observer.role == NpcRole::Hunter)
                observer.Remember("witnessed_npc_crime");
        }
}

bool RpgGame::ResolveRobbery(int robberId, int victimId)
{
    auto *robber = FindNpc(npcs, robberId), *victim = FindNpc(npcs, victimId);
    if (!robber || !victim || robber == victim || robber->hp <= 0 || victim->hp <= 0 ||
        victim->role == NpcRole::Guard || victim->role == NpcRole::Outlaw ||
        victim->role == NpcRole::Bully || victim->role == NpcRole::Swindler ||
        (robber->role != NpcRole::Outlaw && robber->role != NpcRole::Bully) ||
        robber->robberyCooldown > 0 || Distance(robber->position, victim->position) > 1.25f ||
        (talkingNpc >= 0 && (npcs[talkingNpc].id == victimId || npcs[talkingNpc].id == robberId)) ||
        !LineOfSight({robber->position.x, robber->position.z},
                     {victim->position.x, victim->position.z}))
        return false;
    int amount = std::min(3, victim->silver);
    if (!TransferSilver(victim->silver, robber->silver, amount))
        return false;
    robber->stolenGoods[victimId] += amount;
    robber->robberyCooldown = 30;
    robber->criminalUntil = time + 30;
    robber->hostile = true;
    victim->robbedUntil = time + 12;
    victim->decisionTimer = 0;
    victim->Remember("robbed_by_" + std::to_string(robberId));
    robber->Remember("robbery_success");
    ReportNpcCrime(*robber, *victim, 30);
    RecordEconomy("robbery", victimId, robberId, amount);
    AddLocalRumor({robber->position.x, robber->position.z},
                  "장터에서 약탈이 일어나 경비가 수사 중이라고 한다.",
                  -1);
    if (std::hypot(player.x - robber->position.x, player.z - robber->position.z) < 12 &&
        LineOfSight(player, {robber->position.x, robber->position.z}))
        Notify(robber->name + "이(가) " + victim->name + "의 은화 " + std::to_string(amount) +
               "개를 약탈했습니다. 범죄자를 제압하면 회수됩니다.");
    LogNpc(*robber, "robbery_success");
    LogNpc(*victim, "robbery_victim");
    return true;
}

void RpgGame::RecoverStolenGoods(TownNpc &robber)
{
    for (auto &entry : robber.stolenGoods)
    {
        auto *victim = FindNpc(npcs, entry.first);
        int amount = std::min(entry.second, robber.silver);
        if (victim && TransferSilver(robber.silver, victim->silver, amount))
        {
            entry.second -= amount;
            RecordEconomy("stolen_goods_returned", robber.id, victim->id, amount);
            victim->Remember("stolen_goods_returned");
        }
    }
    for (auto it = robber.stolenGoods.begin(); it != robber.stolenGoods.end();)
        if (it->second == 0)
            it = robber.stolenGoods.erase(it);
        else
            ++it;
    robber.criminalUntil = 0;
}

void RpgGame::RecordEconomy(const char *kind, int from, int to, int amount)
{
    economyEvents.push_back({time, kind, from, to, amount});
    if (economyEvents.size() > 128)
        economyEvents.erase(economyEvents.begin());
    auto directory = Platform::ExecutableDirectory() / "Profiles";
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    auto path = directory / "economy.jsonl";
    if (std::filesystem::exists(path, error) &&
        std::filesystem::file_size(path, error) > 5 * 1024 * 1024)
    {
        auto previous = directory / "economy.previous.jsonl";
        std::filesystem::remove(previous, error);
        error.clear();
        std::filesystem::rename(path, previous, error);
        if (error)
            return;
    }
    std::ofstream out(path, std::ios::app);
    out.imbue(std::locale::classic());
    auto balance = [&](int id)
    {
        if (id == -1)
            return silver;
        auto *npc = FindNpc(npcs, id);
        return npc ? npc->silver : -1;
    };
    out << "{\"event\":\"" << kind << "\",\"game_seconds\":" << time << ",\"from_npc_id\":" << from
        << ",\"to_npc_id\":" << to << ",\"amount\":" << amount
        << ",\"currency\":\"silver_units\",\"from_balance\":" << balance(from)
        << ",\"to_balance\":" << balance(to) << ",\"player_silver\":" << silver << "}\n";
}
