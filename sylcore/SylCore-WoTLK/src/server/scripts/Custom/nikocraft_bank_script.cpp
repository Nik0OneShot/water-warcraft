/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The bank, at hand (asked, 2026-11-27):
 * - .bank - your bank, anywhere in the world. Any player may use it. The bank window opens with yourself as the
 *   "banker": the core already lets a player's own GUID stand in for one (WorldSession::CanUseBank,
 *   "isUsingBankCommand"), so depositing, withdrawing and buying bank slots work as at a banker.
 * - Summon Sentient Chest (111013, a Classless spell - tools/classless/classless.py): your reagent bank on demand. A
 *   chest (creature 930020: mod-reagent-bank-account's reagent banker in the Titan chest's model, rooted and unable to
 *   turn - data/sql/custom/db_world/2026_11_27_03_nikocraft_reagent_chest.sql) stands in front of you for 3 minutes;
 *   a second cast brings it to you (the first one goes). Instant, no cooldown. Every character learns it at login.
 * The reagent bank is at every banker too (mod-reagent-bank-account, NikoCraft's addition there).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Chat.h"
#include "CommandScript.h"
#include "Creature.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "PlayerScript.h"
#include "ScriptMgr.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "TemporarySummon.h"
#include "WorldSession.h"
#include <mutex>
#include <unordered_map>

using namespace Acore::ChatCommands;

namespace
{
    constexpr uint32 SPELL_SUMMON_SENTIENT_CHEST = 111013;
    constexpr uint32 NPC_SENTIENT_CHEST = 930020;
    constexpr uint32 SENTIENT_CHEST_MS = 3 * MINUTE * IN_MILLISECONDS;
    constexpr float SENTIENT_CHEST_DISTANCE = 2.5f;     // in front of you

    // each player's chest (one at a time): the summoner's GUID -> the chest's
    std::mutex s_chestLock;
    std::unordered_map<ObjectGuid, ObjectGuid> s_chests;
}

class NikoCraft_BankCommands : public CommandScript
{
public:
    NikoCraft_BankCommands() : CommandScript("NikoCraft_BankCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "bank", HandleBankCommand, SEC_PLAYER, Console::No },
        };
        return commandTable;
    }

    static bool HandleBankCommand(ChatHandler* handler)
    {
        WorldSession* session = handler->GetSession();
        Player* player = session ? session->GetPlayer() : nullptr;
        if (!player)
            return false;
        session->SendShowBank(player->GetGUID());
        return true;
    }
};

// Summon Sentient Chest: the chest in front of you, facing you; your earlier one goes
class spell_nikocraft_summon_sentient_chest : public SpellScript
{
    PrepareSpellScript(spell_nikocraft_summon_sentient_chest);

    SpellCastResult CheckCast()
    {
        Player* player = GetCaster()->ToPlayer();
        if (!player)
            return SPELL_FAILED_DONT_REPORT;
        if (player->IsInFlight())
            return SPELL_FAILED_NOT_ON_TAXI;
        if (player->IsFlying())
            return SPELL_FAILED_NOT_FLYING;     // it would hang in the air
        return SPELL_CAST_OK;
    }

    void Summon(SpellEffIndex /*effIndex*/)
    {
        Player* player = GetCaster()->ToPlayer();
        if (!player)
            return;
        ObjectGuid old;
        {
            std::lock_guard<std::mutex> guard(s_chestLock);
            old = s_chests[player->GetGUID()];
        }
        if (Creature* earlier = ObjectAccessor::GetCreature(*player, old))
            earlier->DespawnOrUnsummon();
        Position const spot = player->GetFirstCollisionPosition(SENTIENT_CHEST_DISTANCE, 0.f);
        TempSummon* chest = player->SummonCreature(NPC_SENTIENT_CHEST, spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ(),
            Position::NormalizeOrientation(player->GetOrientation() + float(M_PI)), TEMPSUMMON_TIMED_DESPAWN, SENTIENT_CHEST_MS);
        if (!chest)
            return;
        std::lock_guard<std::mutex> guard(s_chestLock);
        s_chests[player->GetGUID()] = chest->GetGUID();
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_nikocraft_summon_sentient_chest::CheckCast);
        OnEffectHit += SpellEffectFn(spell_nikocraft_summon_sentient_chest::Summon, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// every character knows Summon Sentient Chest (a new one too: it logs in); the chest's memory goes at logout
class NikoCraft_BankPlayer : public PlayerScript
{
public:
    NikoCraft_BankPlayer() : PlayerScript("NikoCraft_BankPlayer", { PLAYERHOOK_ON_LOGIN, PLAYERHOOK_ON_LOGOUT }) { }

    void OnPlayerLogin(Player* player) override
    {
        if (!player->HasSpell(SPELL_SUMMON_SENTIENT_CHEST))
            player->learnSpell(SPELL_SUMMON_SENTIENT_CHEST);
    }

    void OnPlayerLogout(Player* player) override
    {
        std::lock_guard<std::mutex> guard(s_chestLock);
        s_chests.erase(player->GetGUID());
    }
};

void AddSC_nikocraft_bank()
{
    new NikoCraft_BankCommands();
    RegisterSpellScript(spell_nikocraft_summon_sentient_chest);
    new NikoCraft_BankPlayer();
}
