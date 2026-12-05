/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Duels with and between bots - see nikocraft_duels.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_duels.h"
#include "nikocraft_bot_bond.h"
#include "bot_ai.h"
#include "botdatamgr.h"
#include "botmgr.h"
#include "Chat.h"
#include "Containers.h"
#include "Config.h"
#include "Creature.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Map.h"
#include "MapMgr.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "WorldSession.h"
#include "WorldSessionMgr.h"
#include "Timer.h"

#include <atomic>
#include <map>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace NikoCraftDuels
{
    static bool _enabled = true;
    static uint32 _botDuelMinutes = 5;
    static uint32 _challengeMinutes = 12;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Duels.Enable", true);
        _botDuelMinutes = sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.Duels.BotDuelMinutes", 5);
        _challengeMinutes = sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.Duels.ChallengeMinutes", 12);
    }

    bool Enabled() { return _enabled; }

    enum State : uint8
    {
        STATE_INVITE = 0,   // a bot challenged a player, waiting for an answer
        STATE_COUNTDOWN,    // flag is up, 3 seconds
        STATE_FIGHT
    };

    struct Duel
    {
        uint32 id = 0;
        ObjectGuid a;   // challenger
        ObjectGuid b;   // challenged
        State state = STATE_INVITE;
        uint32 stateAt = 0;
        uint32 mapId = 0;
        uint32 instanceId = 0;
        float cx = 0.f, cy = 0.f, cz = 0.f;
        ObjectGuid flag;
        uint32 factionA = 0, factionB = 0; // original factions of bots we turned neutral
        ObjectGuid lethalWinner;
        bool interrupted = false;
    };

    struct PlayerTimers
    {
        uint32 nextBotDuel = 0;
        uint32 nextChallenge = 0;
    };

    static std::recursive_mutex _lock;
    static std::map<uint32, Duel> _duels;
    static std::unordered_map<ObjectGuid, uint32> _byUnit;
    static std::atomic<uint32> _fighting{ 0 };
    static std::atomic<uint32> _total{ 0 };
    static uint32 _nextId = 0;
    static std::unordered_map<ObjectGuid, PlayerTimers> _timers;
    static uint32 _tickTimer = 0, _triggerTimer = 0;

    constexpr uint32 FACTION_NEUTRAL_CREATURE = 7;  // yellow: players may attack it, guards don't care
    constexpr uint32 GO_DUEL_FLAG = 21680;
    constexpr float AREA_RADIUS = 60.f;

    static uint32 NowMs() { return getMSTime(); }
    static inline bool TimeReached(uint32 stamp, uint32 now) { return int32(now - stamp) >= 0; }

    // ---- lines -----------------------------------------------------------------------------------
    static std::vector<char const*> const ChallengeLines = {
        "You there! Fancy a duel?", "Let's see what you've got. Duel me!", "I challenge you to a duel!",
        "Bet you can't beat me.", "Care for a friendly duel?", "I need the practice. Duel?", "Think you're tough? Prove it."
    };
    static std::vector<char const*> const AcceptLines = {
        "You're on!", "Prepare yourself!", "Gladly.", "Let's dance.", "Don't cry when you lose.", "Fine, but go easy on me.", "Bring it!"
    };
    static std::vector<char const*> const SparLines = {
        "Sparring? Sure!", "Alright, but no hard feelings.", "Training time!", "Let's see if you've improved."
    };
    static std::vector<char const*> const DeclineLines = {
        "Not today, thanks.", "Maybe some other time.", "I'm not in the mood.", "I'd rather not.", "Can't, I'm busy."
    };
    static std::vector<char const*> const DeclineStrongLines = {
        "You'll flatten me! No thanks.", "Pick on someone your own size!", "I'm not suicidal."
    };
    static std::vector<char const*> const DeclineWeakLines = {
        "Not worth my time.", "Come back when you've grown a bit.", "You? Duel me? Cute."
    };
    static std::vector<char const*> const WinLines = {
        "Good fight!", "Better luck next time.", "Too easy.", "Practice makes perfect.", "Victory!", "That's how it's done."
    };
    static std::vector<char const*> const LoseLines = {
        "Well fought. You win.", "Argh! Rematch later!", "You got me.", "I yield!", "I'll get you next time.", "Fine. You're better. Today."
    };
    static std::vector<char const*> const DrawLines = {
        "Let's call it a draw.", "We'll settle this another day.", "Time's up. Draw!"
    };
    static std::vector<char const*> const NoAnswerLines = {
        "Scared? Thought so.", "No? Your loss.", "Maybe next time, then."
    };

    static char const* Pick(std::vector<char const*> const& lines) { return lines[urand(0, uint32(lines.size()) - 1)]; }

    // ---- helpers ---------------------------------------------------------------------------------
    static ObjectGuid Resolve(Unit const* u)
    {
        if (!u)
            return ObjectGuid::Empty;
        if (u->IsNPCBotPet())
            if (Unit const* creator = u->GetCreator())
                return creator->GetGUID();
        if (!u->IsNPCBot())
        {
            ObjectGuid const owner = u->GetCharmerOrOwnerGUID();
            if (!owner.IsEmpty())
                return owner;
        }
        return u->GetGUID();
    }

    static Unit* Find(Map* map, ObjectGuid guid)
    {
        if (!map || guid.IsEmpty())
            return nullptr;
        if (guid.IsPlayer())
        {
            Player* p = ObjectAccessor::FindPlayer(guid);
            return (p && p->IsInWorld() && p->GetMap() == map) ? p : nullptr;
        }
        Creature* c = map->GetCreature(guid);
        return (c && c->IsInWorld()) ? c : nullptr;
    }

    static void BotSay(Unit* u, char const* text, Unit const* target = nullptr)
    {
        if (Creature* c = u ? u->ToCreature() : nullptr)
            c->Say(text, LANG_UNIVERSAL, target);
    }

    static void Tell(Unit* u, std::string const& text)
    {
        if (Player* p = u ? u->ToPlayer() : nullptr)
            if (p->GetSession())
                ChatHandler(p->GetSession()).SendSysMessage(text);
    }

    static bool InDuelZone(Map const* map)
    {
        return map && !map->IsDungeon() && !map->IsBattlegroundOrArena() && map->GetEntry() && map->GetEntry()->IsWorldMap();
    }

    static bool IsRegular(Creature const* c)
    {
        return c && c->IsInWorld() && c->IsAlive() && c->IsNPCBot() && c->IsWandererBot() && c->IsFreeBot() && BotMgr::IsWanderingWorldBot(c) &&
            !(c->GetBotAI() && c->GetBotAI()->NikoIsHolding()); // busy holding a post (Wintergrasp)
    }

    static TeamId TeamOf(Unit const* u)
    {
        if (Player const* p = u->ToPlayer())
            return p->GetTeamId();
        return BotDataMgr::GetTeamIdForFaction(u->GetFaction());
    }

    static void Register(Duel&& d)
    {
        d.id = ++_nextId;
        _byUnit[d.a] = d.id;
        _byUnit[d.b] = d.id;
        _duels[d.id] = std::move(d);
        ++_total;
    }

    // ---- hot paths -------------------------------------------------------------------------------
    bool AnyFighting() { return _fighting.load(std::memory_order_relaxed) > 0; }

    bool AreDueling(Unit const* a, Unit const* b)
    {
        if (!AnyFighting() || !a || !b)
            return false;
        std::lock_guard<std::recursive_mutex> lock(_lock);
        ObjectGuid const ga = Resolve(a), gb = Resolve(b);
        auto it = _byUnit.find(ga);
        if (it == _byUnit.end())
            return false;
        Duel const& d = _duels[it->second];
        return d.state == STATE_FIGHT && ((d.a == ga && d.b == gb) || (d.a == gb && d.b == ga));
    }

    ObjectGuid FightingOpponent(Unit const* u)
    {
        if (!AnyFighting() || !u)
            return ObjectGuid::Empty;
        std::lock_guard<std::recursive_mutex> lock(_lock);
        auto it = _byUnit.find(u->GetGUID());
        if (it == _byUnit.end())
            return ObjectGuid::Empty;
        Duel const& d = _duels[it->second];
        if (d.state != STATE_FIGHT)
            return ObjectGuid::Empty;
        return d.a == u->GetGUID() ? d.b : d.a;
    }

    bool IsBusy(Unit const* u)
    {
        if (_total.load(std::memory_order_relaxed) == 0 || !u)
            return false;
        std::lock_guard<std::recursive_mutex> lock(_lock);
        auto it = _byUnit.find(u->GetGUID());
        return it != _byUnit.end() && _duels[it->second].state != STATE_INVITE;
    }

    void OnDamage(Unit* attacker, Unit* victim, uint32& damage)
    {
        if (!AnyFighting() || !victim || !damage)
            return;
        std::lock_guard<std::recursive_mutex> lock(_lock);
        ObjectGuid const gv = Resolve(victim);
        ObjectGuid const ga = Resolve(attacker);

        auto vit = _byUnit.find(gv);
        if (vit != _byUnit.end())
        {
            Duel& d = _duels[vit->second];
            if (d.state == STATE_FIGHT)
            {
                ObjectGuid const opponent = d.a == gv ? d.b : d.a;
                if (ga == opponent)
                {
                    if (damage >= victim->GetHealth()) // the loser stays standing at 1 health
                    {
                        damage = victim->GetHealth() > 1 ? victim->GetHealth() - 1 : 0;
                        if (d.lethalWinner.IsEmpty())
                            d.lethalWinner = opponent;
                    }
                }
                else if (!ga.IsEmpty() && ga != gv)
                    d.interrupted = true; // somebody else joined in
            }
        }
        if (!ga.IsEmpty() && ga != gv)
        {
            auto ait = _byUnit.find(ga);
            if (ait != _byUnit.end())
            {
                Duel& d = _duels[ait->second];
                if (d.state == STATE_FIGHT && gv != (d.a == ga ? d.b : d.a))
                    d.interrupted = true;
            }
        }
    }

    // ---- duel flow -------------------------------------------------------------------------------
    static void EnterCountdown(Duel& d, Unit* ua, Unit* ub)
    {
        d.state = STATE_COUNTDOWN;
        d.stateAt = NowMs();
        d.cx = (ua->GetPositionX() + ub->GetPositionX()) * 0.5f;
        d.cy = (ua->GetPositionY() + ub->GetPositionY()) * 0.5f;
        d.cz = (ua->GetPositionZ() + ub->GetPositionZ()) * 0.5f;
        if (GameObject* flag = ua->SummonGameObject(GO_DUEL_FLAG, d.cx, d.cy, d.cz, ua->GetOrientation(), 0.f, 0.f, 0.f, 0.f, 0))
            d.flag = flag->GetGUID();
        for (Unit* u : { ua, ub })
        {
            if (u->IsCreature())
            {
                u->RemoveAurasByType(SPELL_AURA_MOUNTED);
                u->SetFacingToObject(u == ua ? ub : ua);
            }
            Tell(u, "|cffff8000[Duel]|r The duel starts in 3 seconds!");
        }
    }

    static void EnterFight(Duel& d, Unit* ua, Unit* ub)
    {
        // a bot that duels a player turns neutral so the player's client lets them attack it
        bool const vsPlayer = ua->IsPlayer() || ub->IsPlayer();
        if (vsPlayer)
        {
            if (ua->IsCreature())
            {
                d.factionA = ua->GetFaction();
                ua->SetFaction(FACTION_NEUTRAL_CREATURE);
            }
            if (ub->IsCreature())
            {
                d.factionB = ub->GetFaction();
                ub->SetFaction(FACTION_NEUTRAL_CREATURE);
            }
        }
        d.state = STATE_FIGHT;
        d.stateAt = NowMs();
        ++_fighting;
        Tell(ua, "|cffff8000[Duel]|r Fight!");
        Tell(ub, "|cffff8000[Duel]|r Fight!");
        if (ua->IsCreature() && ub->IsCreature())
        {
            ua->HandleEmoteCommand(EMOTE_ONESHOT_ROAR);
            ub->HandleEmoteCommand(EMOTE_ONESHOT_ROAR);
        }
    }

    static void StopFighting(Unit* u, uint32 originalFaction)
    {
        if (!u)
            return;
        if (Creature* c = u->ToCreature())
        {
            if (originalFaction)
                c->SetFaction(originalFaction);
            c->AttackStop();
            c->CombatStop(true);
            c->GetThreatMgr().ClearAllThreat();
            if (c->IsAlive() && c->GetHealthPct() < 40.f)
                c->SetHealth(c->CountPctFromMaxHealth(40));
        }
        else
        {
            u->AttackStop();
            u->CombatStopWithPets(true);
        }
    }

    static void Announce(Map* map, Duel const& d, std::string const& text)
    {
        if (!map)
            return;
        map->DoForAllPlayers([&](Player* p) {
            if (p->GetSession() && p->GetExactDist2d(d.cx, d.cy) < 80.f)
                ChatHandler(p->GetSession()).SendSysMessage(text);
        });
    }

    // winner empty = draw / cancel
    static void Finish(uint32 id, ObjectGuid winner, char const* reason)
    {
        auto it = _duels.find(id);
        if (it == _duels.end())
            return;
        Duel d = it->second;
        _duels.erase(it);
        _byUnit.erase(d.a);
        _byUnit.erase(d.b);
        --_total;
        if (d.state == STATE_FIGHT)
            --_fighting;

        Map* map = sMapMgr->FindMap(d.mapId, d.instanceId);
        Unit* ua = Find(map, d.a);
        Unit* ub = Find(map, d.b);
        if (d.state == STATE_FIGHT)
        {
            StopFighting(ua, d.factionA);
            StopFighting(ub, d.factionB);
        }
        if (map && !d.flag.IsEmpty())
            if (GameObject* flag = map->GetGameObject(d.flag))
                flag->DespawnOrUnsummon();

        if (d.state != STATE_FIGHT)
            return;

        if (!winner.IsEmpty() && ua && ub)
        {
            Unit* w = winner == d.a ? ua : ub;
            Unit* l = winner == d.a ? ub : ua;
            Announce(map, d, std::string("|cffff8000[Duel]|r ") + w->GetName() + " has defeated " + l->GetName() + " in a duel" + (reason ? reason : "") + ".");
            if (w->IsCreature())
            {
                w->HandleEmoteCommand(EMOTE_ONESHOT_CHEER);
                BotSay(w, Pick(WinLines), l);
            }
            if (l->IsCreature())
            {
                l->HandleEmoteCommand(urand(0, 1) ? EMOTE_ONESHOT_BOW : EMOTE_ONESHOT_CRY);
                BotSay(l, Pick(LoseLines), w);
            }
        }
        else if (ua && ub)
        {
            Announce(map, d, std::string("|cffff8000[Duel]|r The duel between ") + ua->GetName() + " and " + ub->GetName() + (reason ? reason : " ended in a draw") + ".");
            if (ua->IsCreature())
                BotSay(ua, Pick(DrawLines), ub);
            else if (ub->IsCreature())
                BotSay(ub, Pick(DrawLines), ua);
        }
    }

    static void Tick()
    {
        uint32 const now = NowMs();
        std::vector<std::pair<uint32, std::pair<ObjectGuid, char const*>>> finished;

        for (auto& [id, d] : _duels)
        {
            Map* map = sMapMgr->FindMap(d.mapId, d.instanceId);
            Unit* ua = Find(map, d.a);
            Unit* ub = Find(map, d.b);
            if (!ua || !ub || !ua->IsAlive() || !ub->IsAlive())
            {
                finished.push_back({ id, { ObjectGuid::Empty, " was called off" } });
                continue;
            }

            switch (d.state)
            {
                case STATE_INVITE:
                    if (ua->GetDistance(ub) > 40.f || ub->IsInCombat())
                        finished.push_back({ id, { ObjectGuid::Empty, nullptr } });
                    else if (getMSTimeDiff(d.stateAt, now) > 30000)
                    {
                        BotSay(ua, Pick(NoAnswerLines), ub);
                        finished.push_back({ id, { ObjectGuid::Empty, nullptr } });
                    }
                    break;
                case STATE_COUNTDOWN:
                    if (ua->IsInCombat() || ub->IsInCombat())
                        finished.push_back({ id, { ObjectGuid::Empty, nullptr } });
                    else if (getMSTimeDiff(d.stateAt, now) >= 3000)
                        EnterFight(d, ua, ub);
                    break;
                case STATE_FIGHT:
                    if (!d.lethalWinner.IsEmpty())
                        finished.push_back({ id, { d.lethalWinner, nullptr } });
                    else if (d.interrupted)
                        finished.push_back({ id, { ObjectGuid::Empty, " was interrupted" } });
                    else if (ua->GetExactDist2d(d.cx, d.cy) > AREA_RADIUS)
                        finished.push_back({ id, { d.b, " (forfeit)" } });
                    else if (ub->GetExactDist2d(d.cx, d.cy) > AREA_RADIUS)
                        finished.push_back({ id, { d.a, " (forfeit)" } });
                    else if (getMSTimeDiff(d.stateAt, now) > 120000)
                        finished.push_back({ id, { ObjectGuid::Empty, " ended in a draw" } });
                    break;
            }
        }

        for (auto const& [id, result] : finished)
            Finish(id, result.first, result.second);
    }

    // ---- starting duels --------------------------------------------------------------------------
    static std::vector<Creature*> RegularsNear(Player const* player, float range)
    {
        std::vector<Creature*> out;
        for (Creature const* bot : BotDataMgr::GetExistingNPCBots())
        {
            if (!IsRegular(bot) || bot->GetMap() != player->GetMap() || bot->IsInCombat() || bot->GetVictim())
                continue;
            if (bot->GetDistance(player) > range || _byUnit.contains(bot->GetGUID()))
                continue;
            out.push_back(const_cast<Creature*>(bot));
        }
        return out;
    }

    static uint32 Eagerness(Creature const* bot)
    {
        NikoCraftBond::Personality const p = NikoCraftBond::GetPersonality(bot->GetEntry());
        uint32 chance = p.courage == NikoCraftBond::COURAGE_BRAVE ? 90 : p.courage == NikoCraftBond::COURAGE_STEADY ? 65 : 30;
        if (p.mood == NikoCraftBond::MOOD_GRUMPY)
            chance = chance > 10 ? chance - 10 : 0;
        else if (p.mood == NikoCraftBond::MOOD_CHEERFUL)
            chance += 5;
        if (p.quirk == NikoCraftBond::QUIRK_COMPETITOR)
            chance += 20;
        return std::min<uint32>(chance, 98);
    }

    static void TryBotDuel(Player* player)
    {
        std::vector<Creature*> bots = RegularsNear(player, 60.f);
        if (bots.size() < 2)
            return;
        Acore::Containers::RandomShuffle(bots);
        for (std::size_t i = 0; i < bots.size(); ++i)
        {
            for (std::size_t j = i + 1; j < bots.size(); ++j)
            {
                Creature* a = bots[i];
                Creature* b = bots[j];
                if (TeamOf(a) != TeamOf(b) || a->GetDistance(b) > 30.f || std::abs(int32(a->GetLevel()) - int32(b->GetLevel())) > 8)
                    continue;
                if (Eagerness(a) < Eagerness(b))
                    std::swap(a, b); // the braver one challenges
                if (urand(1, 100) > Eagerness(a))
                    continue;
                BotSay(a, Pick(ChallengeLines), b);
                BotSay(b, Pick(AcceptLines), a);
                Duel d;
                d.a = a->GetGUID();
                d.b = b->GetGUID();
                d.mapId = a->GetMapId();
                d.instanceId = a->GetInstanceId();
                EnterCountdown(d, a, b);
                Register(std::move(d));
                return;
            }
        }
    }

    static void TryChallenge(Player* player)
    {
        if (player->IsInCombat() || !player->IsAlive() || _byUnit.contains(player->GetGUID()))
            return;
        std::vector<Creature*> bots = RegularsNear(player, 25.f);
        std::erase_if(bots, [player](Creature const* b) {
            return TeamOf(b) != player->GetTeamId() || std::abs(int32(b->GetLevel()) - int32(player->GetLevel())) > 10;
        });
        if (bots.empty())
            return;
        Creature* bot = bots[urand(0, uint32(bots.size()) - 1)];
        if (urand(1, 100) > Eagerness(bot) / 2)
            return;
        BotSay(bot, Pick(ChallengeLines), player);
        Tell(player, std::string("|cffff8000[Duel]|r ") + bot->GetName() + " challenges you to a duel! /bow at them or type .duel accept (.duel decline to refuse).");
        Duel d;
        d.a = bot->GetGUID();
        d.b = player->GetGUID();
        d.state = STATE_INVITE;
        d.stateAt = NowMs();
        d.mapId = bot->GetMapId();
        d.instanceId = bot->GetInstanceId();
        Register(std::move(d));
    }

    static uint32 Jitter(uint32 minutes)
    {
        uint32 const base = minutes * 60000u;
        return urand(base * 6 / 10, base * 14 / 10);
    }

    static void Triggers()
    {
        uint32 const now = NowMs();
        for (auto const& [accountId, session] : sWorldSessionMgr->GetAllSessions())
        {
            Player* player = session ? session->GetPlayer() : nullptr;
            if (!player || !player->IsInWorld() || !InDuelZone(player->GetMap()))
                continue;
            PlayerTimers& t = _timers[player->GetGUID()];
            if (!t.nextBotDuel)
                t.nextBotDuel = now + (_botDuelMinutes ? Jitter(_botDuelMinutes) : 0);
            if (!t.nextChallenge)
                t.nextChallenge = now + (_challengeMinutes ? Jitter(_challengeMinutes) : 0);
            if (_botDuelMinutes && TimeReached(t.nextBotDuel, now))
            {
                t.nextBotDuel = now + Jitter(_botDuelMinutes);
                TryBotDuel(player);
            }
            if (_challengeMinutes && TimeReached(t.nextChallenge, now))
            {
                t.nextChallenge = now + Jitter(_challengeMinutes);
                TryChallenge(player);
            }
        }
    }

    void Update(uint32 diff)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        _tickTimer += diff;
        if (_tickTimer >= 250)
        {
            _tickTimer = 0;
            if (!_duels.empty())
                Tick();
        }
        if (!_enabled)
            return;
        _triggerTimer += diff;
        if (_triggerTimer >= 5000)
        {
            _triggerTimer = 0;
            Triggers();
        }
    }

    // ---- commands --------------------------------------------------------------------------------
    void PlayerChallenge(ChatHandler* handler, Player* player, Creature* bot)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        if (!_enabled)
        {
            handler->SendSysMessage("|cffff8000[Duel]|r Duels with bots are turned off (NpcBot.NikoCraft.Duels.Enable).");
            return;
        }
        if (!bot || !bot->IsNPCBot() || !bot->IsAlive() || bot->GetMap() != player->GetMap())
        {
            handler->SendSysMessage("|cffff8000[Duel]|r Target a bot to challenge it (a roaming bot of your faction, or one of your own bots).");
            return;
        }
        if (!InDuelZone(player->GetMap()))
        {
            handler->SendSysMessage("|cffff8000[Duel]|r You can't duel here.");
            return;
        }
        if (player->GetDistance(bot) > 30.f)
        {
            handler->SendSysMessage("|cffff8000[Duel]|r Get closer first.");
            return;
        }
        if (player->IsInCombat() || bot->IsInCombat() || _byUnit.contains(player->GetGUID()) || _byUnit.contains(bot->GetGUID()))
        {
            handler->SendSysMessage("|cffff8000[Duel]|r Not right now - one of you is busy.");
            return;
        }

        bool const mine = !bot->IsFreeBot() && bot->GetBotOwner() == player;
        if (!mine && (!IsRegular(bot) || TeamOf(bot) != player->GetTeamId()))
        {
            handler->SendSysMessage("|cffff8000[Duel]|r You can duel roaming bots of your faction and your own bots.");
            return;
        }

        // will it accept?
        int32 const levelDiff = int32(bot->GetLevel()) - int32(player->GetLevel());
        bool accept;
        char const* refusal = nullptr;
        if (mine)
            accept = urand(1, 100) <= 90;
        else if (levelDiff < -10)
        {
            accept = false;
            refusal = Pick(DeclineStrongLines);
        }
        else if (levelDiff > 10 && urand(0, 1))
        {
            accept = false;
            refusal = Pick(DeclineWeakLines);
        }
        else
            accept = urand(1, 100) <= Eagerness(bot);

        if (!accept)
        {
            BotSay(bot, refusal ? refusal : Pick(DeclineLines), player);
            return;
        }

        BotSay(bot, mine ? Pick(SparLines) : Pick(AcceptLines), player);
        Duel d;
        d.a = player->GetGUID();
        d.b = bot->GetGUID();
        d.mapId = player->GetMapId();
        d.instanceId = player->GetInstanceId();
        EnterCountdown(d, player, bot);
        Register(std::move(d));
    }

    bool PlayerAccept(Player* player, Creature const* fromBot)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        auto it = _byUnit.find(player->GetGUID());
        if (it == _byUnit.end())
            return false;
        Duel& d = _duels[it->second];
        if (d.state != STATE_INVITE || d.b != player->GetGUID() || (fromBot && d.a != fromBot->GetGUID()))
            return false;
        Map* map = sMapMgr->FindMap(d.mapId, d.instanceId);
        Unit* bot = Find(map, d.a);
        if (!bot || player->IsInCombat())
            return false;
        BotSay(bot, Pick(AcceptLines), player);
        EnterCountdown(d, bot, player);
        return true;
    }

    bool PlayerDecline(Player* player)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        auto it = _byUnit.find(player->GetGUID());
        if (it == _byUnit.end())
            return false;
        Duel const& d = _duels[it->second];
        if (d.state != STATE_INVITE || d.b != player->GetGUID())
            return false;
        if (Unit* bot = Find(sMapMgr->FindMap(d.mapId, d.instanceId), d.a))
            BotSay(bot, Pick(NoAnswerLines), player);
        Finish(it->second, ObjectGuid::Empty, nullptr);
        return true;
    }
}
