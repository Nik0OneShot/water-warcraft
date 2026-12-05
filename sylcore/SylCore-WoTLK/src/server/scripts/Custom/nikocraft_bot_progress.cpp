/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Skill progression and bond for hired bots (see nikocraft_bot_skill.h and nikocraft_bot_bond.h).
 *
 * Skill experience (casual -> gladiator), before NpcBot.NikoCraft.Skill.Progression.Rate, x MaxLevelRate
 * while the owner is at max level, x up to 1.2 from the bond level:
 *   - the owner gains XP:                 100 per full level's worth of XP
 *   - a kill by the owner or their bots:  1 normal, 3 elite, 30 dungeon / raid boss, 5 player or bot
 *                                         (nothing for gray kills)
 *   - the owner completes a quest:        8 (2 if the quest is gray)
 *   - battleground ends:                  40 win / 15 loss       arena: 30 win / 10 loss
 *
 * Bond history: time together, kills, bosses (first / latest by name), levels gained, quests, deaths
 * (bot and owner), battleground and arena wins, PvP kills. Milestones go to Lua (BotEvents.ON_MILESTONE).
 *
 * Only bots that are with the owner (same map, within 100 yards) count.
 * The world script here also saves the roster of persistent roaming bots (nikocraft_roster.cpp).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Battleground.h"
#include "Chat.h"
#include "Creature.h"
#include "Formulas.h"
#include "Log.h"
#include "Player.h"
#include "QuestDef.h"
#include "ScriptMgr.h"
#include "World.h"
#include "WorldSession.h"
#include "WorldSessionMgr.h"
#include "bot_ai.h"
#include "botmgr.h"
#include "nikocraft_bot_bond.h"
#include "nikocraft_bot_skill.h"
#include "nikocraft_roster.h"

#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include "GameTime.h" //NikoCraft

namespace
{
    constexpr float BOT_NEARBY_RANGE = 100.f;
    constexpr uint32 FLUSH_INTERVAL = 60000;
    constexpr uint32 TOGETHER_INTERVAL = 60000;
    constexpr uint32 ROSTER_SAVE_INTERVAL = 300000;

    char const* const RankColors[NikoCraftSkill::RANK_COUNT] = { "9d9d9d", "ffffff", "1eff00", "0070dd", "a335ee" };
    char const* const BondColors[NikoCraftBond::BOND_LEVEL_COUNT] = { "9d9d9d", "ffffff", "1eff00", "0070dd", "ff8000" };

    // kills can be reported by the owner and by a bot (or twice through different hooks): credit once
    std::mutex KillLock;
    std::unordered_map<ObjectGuid, std::deque<std::pair<ObjectGuid, uint32>>> RecentKills;

    // the same kill reported twice arrives within the same moment; a respawned creature (same guid) killed later counts
    bool FirstCredit(Player const* owner, Unit const* victim)
    {
        uint32 const now = uint32(GameTime::GetGameTimeMS().count());
        std::lock_guard<std::mutex> lock(KillLock);
        auto& recent = RecentKills[owner->GetGUID()];
        for (auto const& [guid, at] : recent)
            if (guid == victim->GetGUID() && now - at < 5000)
                return false;
        recent.push_back({ victim->GetGUID(), now });
        if (recent.size() > 32)
            recent.pop_front();
        return true;
    }

    bool IsHiredBot(Creature const* bot)
    {
        bot_ai const* ai = bot ? bot->GetBotAI() : nullptr;
        return ai && ai->IsSkillProgressionBot();
    }

    // the owner's hired bots that are with them right now
    void ForNearbyHiredBots(Player* owner, std::function<void(Creature*)> const& fn)
    {
        if (!owner || !owner->IsInWorld() || !owner->HaveBot())
            return;
        for (auto const& [guid, bot] : *owner->GetBotMgr()->GetBotMap())
        {
            if (!bot || !bot->IsInWorld() || bot->GetMap() != owner->GetMap() || bot->GetDistance(owner) > BOT_NEARBY_RANGE)
                continue;
            if (IsHiredBot(bot))
                fn(bot);
        }
    }

    void FireMilestone(Player* owner, Creature* bot, NikoCraftBond::Milestone const& m)
    {
        if (m.kind == NikoCraftBond::MILESTONE_BOND_LEVEL)
        {
            uint8 const level = uint8(std::min<uint32>(m.value, NikoCraftBond::BOND_LEVEL_COUNT - 1));
            ChatHandler(owner->GetSession()).PSendSysMessage("|cffffd200{}|r's bond with you grew: |cff{}{}|r.",
                bot->GetName(), BondColors[level], NikoCraftBond::BondLevelName(level));
        }
        sScriptMgr->OnNpcBotMilestone(bot, owner, m.kind, m.value);
    }

    void RecordBond(Player* owner, NikoCraftBond::Stat stat, uint32 amount, std::string const* bossName = nullptr)
    {
        if (!NikoCraftBond::BondEnabled() || !amount)
            return;
        uint32 const ownerLow = owner ? owner->GetGUID().GetCounter() : 0;
        ForNearbyHiredBots(owner, [&](Creature* bot) {
            for (NikoCraftBond::Milestone const& m : NikoCraftBond::AddStat(bot->GetEntry(), ownerLow, stat, amount, bossName))
                FireMilestone(owner, bot, m);
        });
    }

    void AwardSkill(Player* owner, float points)
    {
        if (points <= 0.f || !NikoCraftSkill::ProgressionEnabled())
            return;
        points *= NikoCraftSkill::ProgressionRate();
        if (owner && owner->GetLevel() >= sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL))
            points *= NikoCraftSkill::ProgressionMaxLevelRate();
        if (points <= 0.f)
            return;

        ForNearbyHiredBots(owner, [&](Creature* bot) {
            float const bonus = NikoCraftBond::SkillExperienceBonus(bot->GetEntry());
            auto const [before, after] = NikoCraftSkill::AddExperience(bot->GetEntry(), points * bonus);
            uint8 const rankBefore = NikoCraftSkill::RankIndex(before);
            uint8 const rankAfter = NikoCraftSkill::RankIndex(after);
            if (rankAfter > rankBefore)
            {
                bot->GetBotAI()->RefreshSkillValue();
                ChatHandler(owner->GetSession()).PSendSysMessage("|cffffd200{}|r has reached skill rank |cff{}{}|r ({}%).",
                    bot->GetName(), RankColors[rankAfter], NikoCraftSkill::RankName(after), uint32(after * 100.f + 0.5f));
                sScriptMgr->OnNpcBotMilestone(bot, owner, NikoCraftBond::MILESTONE_SKILL_RANK, rankAfter);
            }
        });
    }

    void CreditKill(Player* owner, Unit* victim)
    {
        if (!owner || !victim || !owner->HaveBot())
            return;

        uint8 const gray = Acore::XP::GetGrayLevel(owner->GetLevel());
        if (victim->GetLevel() <= gray || !FirstCredit(owner, victim))
            return;

        Creature const* creature = victim->ToCreature();
        if (victim->IsPlayer() || (creature && creature->IsNPCBot()))
        {
            AwardSkill(owner, 5.f);
            RecordBond(owner, NikoCraftBond::STAT_KILLS, 1);
            RecordBond(owner, NikoCraftBond::STAT_PVP_KILLS, 1);
            return;
        }
        if (!creature || creature->IsCritter() || creature->IsTotem() || creature->IsPet() || creature->IsNPCBotPet())
            return;

        if (creature->isWorldBoss() || creature->IsDungeonBoss())
        {
            AwardSkill(owner, 30.f);
            std::string const name = creature->GetName();
            RecordBond(owner, NikoCraftBond::STAT_KILLS, 1);
            RecordBond(owner, NikoCraftBond::STAT_BOSSES, 1, &name);
            return;
        }
        AwardSkill(owner, creature->isElite() ? 3.f : 1.f);
        RecordBond(owner, NikoCraftBond::STAT_KILLS, 1);
    }
}

class NikoCraft_BotProgressPlayer : public PlayerScript
{
public:
    NikoCraft_BotProgressPlayer() : PlayerScript("NikoCraft_BotProgressPlayer", {
        PLAYERHOOK_ON_GIVE_EXP, PLAYERHOOK_ON_CREATURE_KILL, PLAYERHOOK_ON_CREATURE_KILLED_BY_PET,
        PLAYERHOOK_ON_PVP_KILL, PLAYERHOOK_ON_PLAYER_COMPLETE_QUEST, PLAYERHOOK_ON_LEVEL_CHANGED,
        PLAYERHOOK_ON_PLAYER_JUST_DIED }) { }

    void OnPlayerGiveXP(Player* player, uint32& amount, Unit* /*victim*/, uint8 /*xpSource*/) override
    {
        uint32 const nextLevel = player->GetUInt32Value(PLAYER_NEXT_LEVEL_XP);
        if (amount && nextLevel)
            AwardSkill(player, 100.f * float(amount) / float(nextLevel));
    }

    void OnPlayerCreatureKill(Player* killer, Creature* killed) override { CreditKill(killer, killed); }
    void OnPlayerCreatureKilledByPet(Player* owner, Creature* killed) override { CreditKill(owner, killed); }
    void OnPlayerPVPKill(Player* killer, Player* killed) override { CreditKill(killer, killed); }

    void OnPlayerCompleteQuest(Player* player, Quest const* quest) override
    {
        bool const gray = quest && player->GetQuestLevel(quest) <= int32(Acore::XP::GetGrayLevel(player->GetLevel()));
        AwardSkill(player, gray ? 2.f : 8.f);
        RecordBond(player, NikoCraftBond::STAT_QUESTS, 1);
    }

    void OnPlayerLevelChanged(Player* player, uint8 oldLevel) override
    {
        if (player->GetLevel() > oldLevel)
            RecordBond(player, NikoCraftBond::STAT_LEVELS, player->GetLevel() - oldLevel);
    }

    void OnPlayerJustDied(Player* player) override
    {
        RecordBond(player, NikoCraftBond::STAT_OWNER_DEATHS, 1);
    }
};

class NikoCraft_BotProgressBot : public NpcBotScript
{
public:
    NikoCraft_BotProgressBot() : NpcBotScript("NikoCraft_BotProgressBot", { NPCBOTHOOK_ON_KILL, NPCBOTHOOK_ON_DEATH, NPCBOTHOOK_ON_HIRE }) { }

    void OnNpcBotKill(Creature* bot, Unit* victim) override
    {
        if (bot && !bot->IsFreeBot())
            CreditKill(bot->GetBotOwner(), victim);
    }

    void OnNpcBotDeath(Creature* bot, Unit* /*killer*/) override
    {
        if (!bot || bot->IsFreeBot() || !IsHiredBot(bot))
            return;
        if (Player* owner = bot->GetBotOwner())
            NikoCraftBond::AddStat(bot->GetEntry(), owner->GetGUID().GetCounter(), NikoCraftBond::STAT_DEATHS, 1);
    }

    void OnNpcBotHire(Player* owner, Creature* bot) override
    {
        if (owner && bot && !bot->IsSummon())
            NikoCraftBond::OnHired(bot->GetEntry(), owner->GetGUID().GetCounter());
    }
};

class NikoCraft_BotProgressBattleground : public AllBattlegroundScript
{
public:
    NikoCraft_BotProgressBattleground() : AllBattlegroundScript("NikoCraft_BotProgressBattleground", { ALLBATTLEGROUNDHOOK_ON_BATTLEGROUND_END }) { }

    void OnBattlegroundEnd(Battleground* bg, TeamId winnerTeam) override
    {
        for (auto const& [guid, player] : bg->GetPlayers())
        {
            if (!player || !player->HaveBot())
                continue;
            bool const won = player->GetBgTeamId() == winnerTeam;
            AwardSkill(player, bg->isArena() ? (won ? 30.f : 10.f) : (won ? 40.f : 15.f));
            if (won)
                RecordBond(player, bg->isArena() ? NikoCraftBond::STAT_ARENA_WINS : NikoCraftBond::STAT_BG_WINS, 1);
        }
    }
};

class NikoCraft_BotProgressWorld : public WorldScript
{
public:
    NikoCraft_BotProgressWorld() : WorldScript("NikoCraft_BotProgressWorld", { WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE, WORLDHOOK_ON_SHUTDOWN }) { }

    void OnStartup() override
    {
        NikoCraftSkill::LoadProgress();
        NikoCraftBond::LoadBonds();
    }

    void OnUpdate(uint32 diff) override
    {
        _togetherTimer += diff;
        if (_togetherTimer >= TOGETHER_INTERVAL)
        {
            uint32 const seconds = _togetherTimer / 1000;
            _togetherTimer = 0;
            if (NikoCraftBond::BondEnabled())
                for (auto const& [accountId, session] : sWorldSessionMgr->GetAllSessions())
                    if (Player* player = session ? session->GetPlayer() : nullptr)
                        if (player->IsInWorld() && player->HaveBot())
                            RecordBond(player, NikoCraftBond::STAT_SECONDS, seconds);
        }

        _flushTimer += diff;
        if (_flushTimer >= FLUSH_INTERVAL)
        {
            _flushTimer = 0;
            NikoCraftSkill::FlushProgress(false);
            NikoCraftBond::FlushBonds(false);
        }

        // persistent roaming bots (nikocraft_roster.cpp)
        _rosterTimer += diff;
        if (_rosterTimer >= ROSTER_SAVE_INTERVAL)
        {
            _rosterTimer = 0;
            NikoCraftRoster::SaveAll(false);
        }
    }

    void OnShutdown() override
    {
        NikoCraftSkill::FlushProgress(true);
        NikoCraftBond::FlushBonds(true);
        NikoCraftRoster::SaveAll(true); // maps are still loaded at this point
    }

private:
    uint32 _togetherTimer = 0;
    uint32 _flushTimer = 0;
    uint32 _rosterTimer = 0;
};

void AddSC_nikocraft_bot_progress()
{
    new NikoCraft_BotProgressPlayer();
    new NikoCraft_BotProgressBot();
    new NikoCraft_BotProgressBattleground();
    new NikoCraft_BotProgressWorld();
}
