/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Rivals: counts kills between players and persistent roaming bots ("regulars") in the open world and
 * reports them (system message when a rivalry escalates, BotEvents.ON_RIVAL_KILL for Lua).
 * See src/server/game/AI/NpcBots/nikocraft_rivals.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Chat.h"
#include "Creature.h"
#include "Map.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "bot_ai.h"
#include "botmgr.h"
#include "nikocraft_rivals.h"
#include "nikocraft_wintergrasp.h"

#include <deque>
#include <mutex>
#include <unordered_map>
#include "GameTime.h" //NikoCraft

namespace
{
    constexpr uint32 FLUSH_INTERVAL = 60000;

    // a regular in the open world (battleground / arena / Wintergrasp war bots are generated fresh and don't count)
    bool IsRegular(Creature const* creature)
    {
        return creature && creature->IsNPCBot() && creature->IsWandererBot() && creature->IsFreeBot() &&
            BotMgr::IsWanderingWorldBot(creature) && creature->FindMap() && !creature->GetMap()->IsBattlegroundOrArena() &&
            !NikoCraftWintergrasp::IsTemporaryBot(creature->GetEntry());
    }

    // a kill of a regular can arrive through several hooks (player, pet, hired bot): count it once
    std::mutex DedupLock;
    std::unordered_map<ObjectGuid, std::deque<std::pair<ObjectGuid, uint32>>> Recent;

    // one kill reported through several hooks arrives within the same moment; the same regular killed again later
    // (regulars keep their guid when they respawn) is a new kill
    bool FirstReport(Player const* player, Unit const* victim)
    {
        uint32 const now = uint32(GameTime::GetGameTimeMS().count());
        std::lock_guard<std::mutex> lock(DedupLock);
        auto& recent = Recent[player->GetGUID()];
        for (auto const& [guid, at] : recent)
            if (guid == victim->GetGUID() && now - at < 5000)
                return false;
        recent.push_back({ victim->GetGUID(), now });
        if (recent.size() > 16)
            recent.pop_front();
        return true;
    }

    void Record(Creature* bot, Player* player, bool botWon)
    {
        if (!NikoCraftRivals::Enabled() || !bot || !player || !player->GetSession())
            return;

        uint8 levelBefore = 0;
        NikoCraftRivals::Rivalry const r = NikoCraftRivals::RecordKill(bot->GetEntry(), bot->GetName(), player->GetGUID().GetCounter(), botWon, levelBefore);
        uint8 const levelAfter = NikoCraftRivals::LevelFor(r);

        if (levelAfter > levelBefore)
        {
            ChatHandler handler(player->GetSession());
            switch (levelAfter)
            {
                case NikoCraftRivals::LEVEL_GRUDGE:
                    handler.PSendSysMessage("|cffff8040{}|r will remember this.", r.botName);
                    break;
                case NikoCraftRivals::LEVEL_RIVAL:
                    handler.PSendSysMessage("|cffff4040{}|r is now your |cffff4040Rival|r (they {} : you {}).", r.botName, r.botKills, r.playerKills);
                    break;
                case NikoCraftRivals::LEVEL_NEMESIS:
                    handler.PSendSysMessage("|cffff2020{}|r has become your |cffff2020Nemesis|r! (they {} : you {})", r.botName, r.botKills, r.playerKills);
                    break;
                default:
                    break;
            }
        }

        sScriptMgr->OnNpcBotRivalry(bot, player, botWon, r.botKills, r.playerKills);
    }

    void PlayerKilledRegular(Player* player, Creature* creature)
    {
        if (player && IsRegular(creature) && FirstReport(player, creature))
            Record(creature, player, false);
    }
}

class NikoCraft_RivalsBot : public NpcBotScript
{
public:
    NikoCraft_RivalsBot() : NpcBotScript("NikoCraft_RivalsBot", { NPCBOTHOOK_ON_KILL }) { }

    void OnNpcBotKill(Creature* bot, Unit* victim) override
    {
        if (!bot || !victim)
            return;

        // a regular killed a player
        if (Player* player = victim->ToPlayer())
        {
            if (IsRegular(bot))
                Record(bot, player, true);
            return;
        }

        // a hired bot killed a regular: it counts for its owner
        if (!bot->IsFreeBot())
            if (Creature* regular = victim->ToCreature())
                PlayerKilledRegular(bot->GetBotOwner(), regular);
    }
};

class NikoCraft_RivalsPlayer : public PlayerScript
{
public:
    NikoCraft_RivalsPlayer() : PlayerScript("NikoCraft_RivalsPlayer", {
        PLAYERHOOK_ON_CREATURE_KILL, PLAYERHOOK_ON_CREATURE_KILLED_BY_PET }) { }

    void OnPlayerCreatureKill(Player* killer, Creature* killed) override { PlayerKilledRegular(killer, killed); }
    void OnPlayerCreatureKilledByPet(Player* owner, Creature* killed) override { PlayerKilledRegular(owner, killed); }
};

class NikoCraft_RivalsWorld : public WorldScript
{
public:
    NikoCraft_RivalsWorld() : WorldScript("NikoCraft_RivalsWorld", { WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE, WORLDHOOK_ON_SHUTDOWN }) { }

    void OnStartup() override { NikoCraftRivals::Load(); }

    void OnUpdate(uint32 diff) override
    {
        _flushTimer += diff;
        if (_flushTimer >= FLUSH_INTERVAL)
        {
            _flushTimer = 0;
            NikoCraftRivals::Flush(false);
        }
    }

    void OnShutdown() override { NikoCraftRivals::Flush(true); }

private:
    uint32 _flushTimer = 0;
};

void AddSC_nikocraft_bot_rivals()
{
    new NikoCraft_RivalsBot();
    new NikoCraft_RivalsPlayer();
    new NikoCraft_RivalsWorld();
}
