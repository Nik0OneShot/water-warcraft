/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Challenge (scale to you, Mythic+, the wind-up by difficulty): the hooks and the .mythic command - the rules are in
 * game/AI/NpcBots/nikocraft_challenge.cpp.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "AllCreatureScript.h"
#include "AllMapScript.h"
#include "Chat.h"
#include "CommandScript.h"
#include "Creature.h"
#include "GlobalScript.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "UnitScript.h"
#include "WorldScript.h"
#include "WorldSession.h"
#include "nikocraft_challenge.h"
#include "nikocraft_levels.h"

using namespace Acore::ChatCommands;

class NikoCraft_ChallengeWorld : public WorldScript
{
public:
    NikoCraft_ChallengeWorld() : WorldScript("NikoCraft_ChallengeWorld", { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP }) { }

    void OnAfterConfigLoad(bool /*reload*/) override { NikoCraftChallenge::LoadConfig(); }
    void OnStartup() override { NikoCraftChallenge::OnStartup(); }
};

// every creature as it gets its level (made, respawned): scaled to the instance's group, Mythic+'s health and damage
class NikoCraft_ChallengeCreatures : public AllCreatureScript
{
public:
    NikoCraft_ChallengeCreatures() : AllCreatureScript("NikoCraft_ChallengeCreatures") { }

    void OnBeforeCreatureSelectLevel(CreatureTemplate const* /*cinfo*/, Creature* creature, uint8& level) override
    {
        NikoCraftChallenge::OnBeforeSelectLevel(creature, level);
    }

    void Creature_SelectLevel(CreatureTemplate const* /*cinfo*/, Creature* creature) override
    {
        NikoCraftChallenge::OnSelectLevel(creature);
    }

    void OnCreatureRemoveWorld(Creature* creature) override
    {
        NikoCraftChallenge::OnRemove(creature);
    }
};

class NikoCraft_ChallengeMaps : public AllMapScript
{
public:
    NikoCraft_ChallengeMaps() : AllMapScript("NikoCraft_ChallengeMaps", { ALLMAPHOOK_ON_MAP_UPDATE }) { }

    void OnMapUpdate(Map* map, uint32 diff) override { NikoCraftChallenge::OnMapUpdate(map, diff); }
};

class NikoCraft_ChallengeGlobal : public GlobalScript
{
public:
    NikoCraft_ChallengeGlobal() : GlobalScript("NikoCraft_ChallengeGlobal", { GLOBALHOOK_ON_AFTER_UPDATE_ENCOUNTER_STATE }) { }

    void OnAfterUpdateEncounterState(Map* map, EncounterCreditType /*type*/, uint32 /*creditEntry*/, Unit* source, Difficulty /*difficulty_fixed*/,
        std::list<DungeonEncounter const*> const* /*encounters*/, uint32 dungeonCompleted, bool /*updated*/) override
    {
        NikoCraftChallenge::OnEncounter(map, source, dungeonCompleted);
    }
};

// Raging, Bolstering, the party's deaths; and a scaled creature's spells without strength numbers as they land
class NikoCraft_ChallengeUnits : public UnitScript
{
public:
    NikoCraft_ChallengeUnits() : UnitScript("NikoCraft_ChallengeUnits", true, { UNITHOOK_ON_DAMAGE, UNITHOOK_ON_UNIT_DEATH,
        UNITHOOK_MODIFY_SPELL_DAMAGE_TAKEN, UNITHOOK_MODIFY_PERIODIC_DAMAGE_AURAS_TICK, UNITHOOK_MODIFY_HEAL_RECEIVED }) { }

    void OnDamage(Unit* attacker, Unit* victim, uint32& damage) override { NikoCraftChallenge::OnDamage(attacker, victim, damage); }
    void OnUnitDeath(Unit* unit, Unit* /*killer*/) override { NikoCraftChallenge::OnDeath(unit); }

    void ModifySpellDamageTaken(Unit* /*target*/, Unit* attacker, int32& damage, SpellInfo const* spellInfo) override
    {
        if (damage <= 0)
            return;
        float const factor = NikoCraftChallenge::LandScale(attacker, spellInfo);
        if (factor != 1.f)
            damage = std::max<int32>(1, int32(std::lround(float(damage) * factor)));
    }

    void ModifyPeriodicDamageAurasTick(Unit* /*target*/, Unit* attacker, uint32& damage, SpellInfo const* spellInfo) override
    {
        if (!damage || !spellInfo || spellInfo->HasAura(SPELL_AURA_PERIODIC_HEAL) || spellInfo->HasAura(SPELL_AURA_OBS_MOD_HEALTH))
            return;
        float const factor = NikoCraftChallenge::LandScale(attacker, spellInfo);
        if (factor != 1.f)
            damage = std::max<uint32>(1, uint32(std::lround(float(damage) * factor)));
    }

    // the two callers pass healer and target in different orders: the healer is the creature casting
    void ModifyHealReceived(Unit* target, Unit* healer, uint32& heal, SpellInfo const* spellInfo) override
    {
        if (!heal)
            return;
        float const factor = std::max(NikoCraftChallenge::LandScale(target, spellInfo), NikoCraftChallenge::LandScale(healer, spellInfo));
        if (factor != 1.f)
            heal = std::max<uint32>(1, uint32(std::lround(float(heal) * factor)));
    }
};

class NikoCraft_ChallengeCommands : public CommandScript
{
public:
    NikoCraft_ChallengeCommands() : CommandScript("NikoCraft_ChallengeCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "mythic", HandleMythic, SEC_PLAYER, Console::No },
        };
        return commandTable;
    }

    static bool HandleMythic(ChatHandler* handler, Optional<std::string> sub, Optional<std::string> arg1, Optional<std::string> arg2)
    {
        Player* player = handler->GetSession() ? handler->GetSession()->GetPlayer() : nullptr;
        if (!player)
            return false;
        NikoCraftChallenge::HandleCommand(handler, player, sub ? *sub : std::string(), arg1 ? *arg1 : std::string(), arg2 ? *arg2 : std::string());
        return true;
    }
};

void AddSC_nikocraft_challenge()
{
    new NikoCraft_ChallengeWorld();
    new NikoCraft_ChallengeCreatures();
    new NikoCraft_ChallengeMaps();
    new NikoCraft_ChallengeGlobal();
    new NikoCraft_ChallengeUnits();
    new NikoCraft_ChallengeCommands();
}
