/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The level cap: the script hooks (the rules are in game/AI/NpcBots/nikocraft_levels.cpp).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_levels.h"
#include "Log.h"
#include "Player.h"
#include "SpellAuras.h"
#include "ScriptMgr.h"
#include "SpellInfo.h"
#include "Unit.h"
#include <cmath>

class NikoCraft_LevelsWorld : public WorldScript
{
public:
    NikoCraft_LevelsWorld() : WorldScript("NikoCraft_LevelsWorld", { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_SHUTDOWN }) { }

    void OnAfterConfigLoad(bool reload) override
    {
        NikoCraftLevels::LoadConfig();
        // the first load runs before the character cache: characters above the cap come down to it
        if (!reload)
            if (uint32 converted = NikoCraftLevels::ConvertCharacters())
                LOG_INFO("server.loading", ">> NikoCraft levels: {} character(s) above the cap set to level {}", converted, uint32(NikoCraftLevels::Cap()));
    }

    void OnStartup() override
    {
        NikoCraftLevels::OnStartup();
    }

    // the creature spells seen as they landed: their data is scaled from the next start
    void OnShutdown() override
    {
        NikoCraftLevels::OnShutdown();
    }
};

class NikoCraft_LevelsDatabase : public DatabaseScript
{
public:
    NikoCraft_LevelsDatabase() : DatabaseScript("NikoCraft_LevelsDatabase", { DATABASEHOOK_ON_AFTER_DATABASE_LOAD_CREATURETEMPLATES }) { }

    void OnAfterDatabaseLoadCreatureTemplates(std::vector<CreatureTemplate*> creatureTemplates) override
    {
        NikoCraftLevels::OnCreatureTemplates(creatureTemplates);
    }
};

// a creature brought down to the cap: its spells' damage and heals come down with it as they land - for a spell without
// strength numbers (a script's damage); the others are scaled in their data, or as they are cast (CastValues)
class NikoCraft_LevelsUnit : public UnitScript
{
public:
    NikoCraft_LevelsUnit() : UnitScript("NikoCraft_LevelsUnit", true, { UNITHOOK_MODIFY_SPELL_DAMAGE_TAKEN,
        UNITHOOK_MODIFY_PERIODIC_DAMAGE_AURAS_TICK, UNITHOOK_MODIFY_HEAL_RECEIVED, UNITHOOK_ON_AURA_APPLY }) { }

    // an aura a creature brought down puts on (a debuff without damage too): noted for the next start
    void OnAuraApply(Unit* /*unit*/, Aura* aura) override
    {
        if (aura)
            if (Unit* caster = aura->GetCaster())
                NikoCraftLevels::SpellFactor(caster, aura->GetSpellInfo());
    }

    void ModifySpellDamageTaken(Unit* /*target*/, Unit* attacker, int32& damage, SpellInfo const* spellInfo) override
    {
        if (damage <= 0 || NikoCraftLevels::WeaponBased(spellInfo))
            return;
        float const factor = NikoCraftLevels::SpellFactor(attacker, spellInfo);
        if (factor < 1.f)
            damage = std::max<int32>(1, int32(std::lround(float(damage) * factor)));
    }

    // periodic damage (the periodic heals come through here too - ModifyHealReceived takes them)
    void ModifyPeriodicDamageAurasTick(Unit* /*target*/, Unit* attacker, uint32& damage, SpellInfo const* spellInfo) override
    {
        if (!damage || !spellInfo || spellInfo->HasAura(SPELL_AURA_PERIODIC_HEAL) || spellInfo->HasAura(SPELL_AURA_OBS_MOD_HEALTH))
            return;
        float const factor = NikoCraftLevels::SpellFactor(attacker, spellInfo);
        if (factor < 1.f)
            damage = std::max<uint32>(1, uint32(std::lround(float(damage) * factor)));
    }

    // the two callers pass healer and target in different orders: the smaller factor of the two is the creature's
    void ModifyHealReceived(Unit* target, Unit* healer, uint32& heal, SpellInfo const* spellInfo) override
    {
        if (!heal)
            return;
        float const factor = std::min(NikoCraftLevels::SpellFactor(target, spellInfo), NikoCraftLevels::SpellFactor(healer, spellInfo));
        if (factor < 1.f)
            heal = std::max<uint32>(1, uint32(std::lround(float(heal) * factor)));
    }
};

// a character at the cap: its XP bar goes, as at the game's own top level
class NikoCraft_LevelsPlayer : public PlayerScript
{
public:
    NikoCraft_LevelsPlayer() : PlayerScript("NikoCraft_LevelsPlayer", { PLAYERHOOK_ON_LOGIN, PLAYERHOOK_ON_LEVEL_CHANGED }) { }

    void OnPlayerLogin(Player* player) override
    {
        NikoCraftLevels::OnPlayerLevel(player);
    }

    void OnPlayerLevelChanged(Player* player, uint8 /*oldLevel*/) override
    {
        NikoCraftLevels::OnPlayerLevel(player);
    }
};

void AddSC_nikocraft_levels()
{
    new NikoCraft_LevelsWorld();
    new NikoCraft_LevelsPlayer();
    new NikoCraft_LevelsDatabase();
    new NikoCraft_LevelsUnit();
}
