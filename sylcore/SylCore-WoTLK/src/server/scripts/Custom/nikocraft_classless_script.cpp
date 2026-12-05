/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Classless: the script hooks (the rules are in game/AI/NpcBots/nikocraft_classless.cpp).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_classless.h"
#include "nikocraft_treasure.h"
#include "nikocraft_perks.h"
#include "nikocraft_vigor.h"
#include "Log.h"
#include "Pet.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "ScriptedCreature.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "WorldSession.h"

class NikoCraft_ClasslessPlayer : public PlayerScript
{
public:
    NikoCraft_ClasslessPlayer() : PlayerScript("NikoCraft_ClasslessPlayer", {
        PLAYERHOOK_ON_PLAYER_IS_CLASS, PLAYERHOOK_ON_PLAYER_HAS_ACTIVE_POWER_TYPE, PLAYERHOOK_ON_CALCULATE_TALENTS_POINTS,
        PLAYERHOOK_ON_LOGIN, PLAYERHOOK_ON_BEFORE_GUARDIAN_INIT_STATS_FOR_LEVEL, PLAYERHOOK_ON_LOGOUT,
        PLAYERHOOK_ON_LEARN_SPELL, PLAYERHOOK_ON_DELETE_FROM_DB, PLAYERHOOK_ON_AFTER_UPDATE_MAX_POWER,
        PLAYERHOOK_ON_AFTER_SET_VISIBLE_ITEM_SLOT }) { }

    Optional<bool> OnPlayerIsClass(Player const* player, Classes playerClass, ClassContext context) override
    {
        return NikoCraftClassless::IsClass(player, playerClass, context);
    }

    bool OnPlayerHasActivePowerType(Player const* player, Powers power) override
    {
        return NikoCraftClassless::HasActivePowerType(player, power);
    }

    void OnPlayerCalculateTalentsPoints(Player const* player, uint32& points) override
    {
        NikoCraftClassless::TalentPoints(player, points);
        points += NikoCraftTreasure::BoughtTalentPoints(player);   // any character: points bought with Glimmershards
    }

    void OnPlayerLogin(Player* player) override
    {
        NikoCraftClassless::SyncUndeath(player);        // any character: Forsaken and Death Knights are undead
        NikoCraftClassless::OnLogin(player);
        NikoCraftPerks::OnLogin(player);
        NikoCraftClassless::UpdateEncumbrance(player);  // with its perks loaded
    }

    // a piece of equipment on or off: what its armor weighs
    void OnPlayerAfterSetVisibleItemSlot(Player* player, uint8 /*slot*/, Item* /*item*/) override
    {
        NikoCraftClassless::UpdateEncumbrance(player);
    }

    void OnPlayerLogout(Player* player) override
    {
        NikoCraftClassless::OnLogout(player);
        NikoCraftPerks::OnLogout(player);
    }

    // a resource a classless character hasn't unlocked has no maximum (its bar hides)
    void OnPlayerAfterUpdateMaxPower(Player* player, Powers& power, float& value) override
    {
        NikoCraftClassless::OnAfterUpdateMaxPower(player, power, value);
        NikoCraftVigor::OnAfterUpdateMaxPower(player, uint8(power), value);   // the Focus power: the Vigor bar
    }

    // a spell learned: its class's spell line comes with it; a profession or weapon learned: its perk bonus goes on
    void OnPlayerLearnSpell(Player* player, uint32 spellID) override
    {
        NikoCraftClassless::OnLearnSpell(player, spellID);
        NikoCraftPerks::OnSkillsChanged(player);
    }

    void OnPlayerDeleteFromDB(CharacterDatabaseTransaction /*trans*/, uint32 guid) override
    {
        NikoCraftPerks::OnDelete(guid);
    }

    // a classless character counts as every pet class, so the pet's own kind decides: a tamed beast is a hunter
    // pet, a demon, elemental or ghoul a summoned one
    void OnPlayerBeforeGuardianInitStatsForLevel(Player* player, Guardian* guardian, CreatureTemplate const* /*cinfo*/, PetType& petType) override
    {
        if (guardian->IsPet() && NikoCraftClassless::Is(player))
            petType = guardian->ToPet()->getPetType();
    }
};

class NikoCraft_ClasslessWorld : public WorldScript
{
public:
    NikoCraft_ClasslessWorld() : WorldScript("NikoCraft_ClasslessWorld", { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP }) { }

    void OnAfterConfigLoad(bool reload) override
    {
        NikoCraftClassless::LoadConfig();
        NikoCraftPerks::LoadConfig();
        // the first load runs before the character cache: characters of the other classes become Adventurers
        if (!reload)
            if (uint32 converted = NikoCraftClassless::ConvertCharacters())
                LOG_INFO("server.loading", ">> NikoCraft classless: {} character(s) converted", converted);
    }

    void OnStartup() override
    {
        NikoCraftClassless::OnStartup();
    }
};

// Stealth, Prowl and Vanish: not in mail or plate before a rank of Armored Sneaking (encumbrance)
class spell_nikocraft_armored_stealth : public SpellScript
{
    PrepareSpellScript(spell_nikocraft_armored_stealth);

    SpellCastResult CheckCast()
    {
        if (Player* player = GetCaster()->ToPlayer())
            if (NikoCraftClassless::StealthBlocked(player))
            {
                if (WorldSession* session = player->GetSession())
                    session->SendAreaTriggerMessage("Your mail and plate are too loud to sneak in - the Armored Sneaking perk changes that.");
                return SPELL_FAILED_DONT_REPORT;
            }
        return SPELL_CAST_OK;
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_nikocraft_armored_stealth::CheckCast);
    }
};

// Help Tavara (9586, the Draenei priest's first quest): any heal you put on her counts - a classless character
// heals with whatever class it learned; the game counted Lesser Heal, Renew and Gift of the Naaru alone (her
// SmartAI, replaced: 2026_11_27_02_nikocraft_quest_fixes.sql)
class npc_nikocraft_tavara : public CreatureScript
{
public:
    npc_nikocraft_tavara() : CreatureScript("npc_nikocraft_tavara") { }

    enum { CREDIT_TAVARA = 17551 };

    // a spell that heals: a direct heal or a heal over time (a bandage too)
    static bool Heals(SpellInfo const* spell)
    {
        for (SpellEffectInfo const& effect : spell->Effects)
            switch (effect.Effect)
            {
                case SPELL_EFFECT_HEAL:
                case SPELL_EFFECT_HEAL_PCT:
                case SPELL_EFFECT_HEAL_MECHANICAL:
                case SPELL_EFFECT_HEAL_MAX_HEALTH:
                    return true;
                case SPELL_EFFECT_APPLY_AURA:
                    if (effect.ApplyAuraName == SPELL_AURA_PERIODIC_HEAL || effect.ApplyAuraName == SPELL_AURA_OBS_MOD_HEALTH)
                        return true;
                    break;
                default:
                    break;
            }
        return false;
    }

    struct npc_nikocraft_tavaraAI : public ScriptedAI
    {
        explicit npc_nikocraft_tavaraAI(Creature* creature) : ScriptedAI(creature) { }

        void SpellHit(Unit* caster, SpellInfo const* spell) override
        {
            if (!caster || !spell || !Heals(spell))
                return;
            if (Player* player = caster->GetCharmerOrOwnerPlayerOrPlayerItself())
                player->KilledMonsterCredit(CREDIT_TAVARA);
        }
    };

    CreatureAI* GetAI(Creature* creature) const override
    {
        return new npc_nikocraft_tavaraAI(creature);
    }
};

void AddSC_nikocraft_classless()
{
    new npc_nikocraft_tavara();
    new NikoCraft_ClasslessPlayer();
    new NikoCraft_ClasslessWorld();
    RegisterSpellScript(spell_nikocraft_armored_stealth);
}
