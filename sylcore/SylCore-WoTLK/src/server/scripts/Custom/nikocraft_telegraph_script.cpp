/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Telegraphs (game/AI/NpcBots/nikocraft_telegraph.h): the settings, the HUD's messages from a player's update, and the
 * Swing - a creature's swing winding up (SPELL_SWING): when it ends, the swing lands if its target is still in the cone.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_telegraph.h"
#include "nikocraft_tanking.h"
#include "nikocraft_levelgap.h"
#include "nikocraft_vigor.h"
#include "nikocraft_combos.h"
#include "Player.h"
#include "PlayerScript.h"
#include "ScriptMgr.h"
#include "Opcodes.h"
#include "MovementHandlerScript.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "AllCreatureScript.h"

class NikoCraft_TelegraphWorld : public WorldScript
{
public:
    NikoCraft_TelegraphWorld() : WorldScript("NikoCraft_TelegraphWorld", { WORLDHOOK_ON_AFTER_CONFIG_LOAD }) { }

    void OnAfterConfigLoad(bool /*reload*/) override
    {
        NikoCraftTelegraph::LoadConfig();
        NikoCraftTanking::LoadConfig();
        NikoCraftLevelGap::LoadConfig();
        NikoCraftVigor::LoadConfig();
        NikoCraftCombos::LoadConfig();
    }
};

class NikoCraft_TelegraphPlayer : public PlayerScript
{
public:
    NikoCraft_TelegraphPlayer() : PlayerScript("NikoCraft_TelegraphPlayer", { PLAYERHOOK_ON_UPDATE, PLAYERHOOK_ON_LOGOUT, PLAYERHOOK_ON_LOGIN,
        PLAYERHOOK_ON_SPELL_CAST }) { }

    // every character knows Tumble, the dodge (a new one too: it logs in)
    void OnPlayerLogin(Player* player) override
    {
        if (!player->HasSpell(NikoCraftTelegraph::SPELL_TUMBLE))
            player->learnSpell(NikoCraftTelegraph::SPELL_TUMBLE);
    }

    void OnPlayerUpdate(Player* player, uint32 diff) override
    {
        NikoCraftTelegraph::OnPlayerUpdate(player, diff);
        NikoCraftTanking::OnPlayerUpdate(player, diff);
        NikoCraftVigor::OnPlayerUpdate(player, diff);
    }

    // a potion drunk: Vigor back
    void OnPlayerSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override
    {
        NikoCraftVigor::OnSpellCast(player, spell);
    }

    void OnPlayerLogout(Player* player) override
    {
        NikoCraftTelegraph::OnLogout(player);
        NikoCraftTanking::OnLogout(player);
        NikoCraftVigor::OnLogout(player);
    }
};

// a Running Lunge's harder first hit: the buff goes once it has landed one (nikocraft_vigor.cpp)
class NikoCraft_VigorHits : public UnitScript
{
public:
    NikoCraft_VigorHits() : UnitScript("NikoCraft_VigorHits", true, { UNITHOOK_MODIFY_MELEE_DAMAGE, UNITHOOK_MODIFY_SPELL_DAMAGE_TAKEN }) { }

    void ModifyMeleeDamage(Unit* target, Unit* attacker, uint32& damage) override
    {
        if (!damage || !attacker)
            return;
        if (attacker->IsPlayer())
            NikoCraftVigor::OnHitDone(attacker);
        else if (attacker->IsNPCBot())
        {
            // a bot's swing: its combo chain (nikocraft_combos.cpp)
            int32 dealt = int32(std::min<uint32>(damage, uint32(INT32_MAX)));
            NikoCraftCombos::OnMeleeHit(attacker, target, dealt, nullptr);
            damage = uint32(std::max<int32>(dealt, 0));
        }
    }

    void ModifySpellDamageTaken(Unit* target, Unit* attacker, int32& damage, SpellInfo const* spellInfo) override
    {
        if (damage <= 0 || !attacker || !spellInfo || spellInfo->DmgClass != SPELL_DAMAGE_CLASS_MELEE)
            return;
        if (attacker->IsPlayer())
            NikoCraftVigor::OnHitDone(attacker);
        // a melee ability: the combo chain - the third is a finisher
        NikoCraftCombos::OnMeleeHit(attacker, target, damage, spellInfo);
    }
};

class spell_nikocraft_swing : public SpellScript
{
    PrepareSpellScript(spell_nikocraft_swing);

    void Resolve(SpellEffIndex /*effIndex*/)
    {
        NikoCraftTelegraph::ResolveSwing(GetCaster());
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_nikocraft_swing::Resolve, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// the moves that carry their creature (a leap, a charge, a dive onto your spot; a caster's hop away): when the wind-up
// ends and the move goes off
class spell_nikocraft_move : public SpellScript
{
    PrepareSpellScript(spell_nikocraft_move);

    void Carry()
    {
        NikoCraftTelegraph::MoveLanded(GetCaster(), GetSpellInfo()->Id, GetExplTargetDest());
    }

    void Register() override
    {
        AfterCast += SpellCastFn(spell_nikocraft_move::Carry);
    }
};

// a creature in a fight uses its move by creature type (nikocraft_telegraph.cpp OnCreatureUpdate)
class NikoCraft_TelegraphCreatures : public AllCreatureScript
{
public:
    NikoCraft_TelegraphCreatures() : AllCreatureScript("NikoCraft_TelegraphCreatures") { }

    void OnAllCreatureUpdate(Creature* creature, uint32 diff) override
    {
        NikoCraftTelegraph::OnCreatureUpdate(creature, diff);
    }
};

// Tumble: the roll (the immunity is the spell's own aura); not rooted, not on a flight path
class spell_nikocraft_tumble : public SpellScript
{
    PrepareSpellScript(spell_nikocraft_tumble);

    SpellCastResult CheckCast()
    {
        Unit* caster = GetCaster();
        if (caster->HasUnitState(UNIT_STATE_ROOT))
            return SPELL_FAILED_ROOTED;
        if (caster->IsInFlight())
            return SPELL_FAILED_NOT_ON_TAXI;
        return SPELL_CAST_OK;
    }

    void Roll(SpellEffIndex /*effIndex*/)
    {
        NikoCraftTelegraph::Tumble(GetCaster());
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_nikocraft_tumble::CheckCast);
        OnEffectHitTarget += SpellEffectFn(spell_nikocraft_tumble::Roll, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

void AddSC_nikocraft_telegraph()
{
    new NikoCraft_TelegraphWorld();
    new NikoCraft_TelegraphPlayer();
    new NikoCraft_VigorHits();
    RegisterSpellScript(spell_nikocraft_swing);
    RegisterSpellScript(spell_nikocraft_move);
    new NikoCraft_TelegraphCreatures();
    RegisterSpellScript(spell_nikocraft_tumble);
}
