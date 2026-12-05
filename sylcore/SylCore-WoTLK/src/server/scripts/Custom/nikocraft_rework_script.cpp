/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The talent rework: the script hooks (the rules are in game/AI/NpcBots/nikocraft_rework.cpp).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_rework.h"
#include "Creature.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"

// damage taken and done, auras going on
class NikoCraft_ReworkUnit : public UnitScript
{
public:
    NikoCraft_ReworkUnit() : UnitScript("NikoCraft_ReworkUnit", true, { UNITHOOK_MODIFY_MELEE_DAMAGE, UNITHOOK_MODIFY_SPELL_DAMAGE_TAKEN,
        UNITHOOK_MODIFY_PERIODIC_DAMAGE_AURAS_TICK, UNITHOOK_ON_AURA_APPLY, UNITHOOK_ON_AURA_REMOVE, UNITHOOK_MODIFY_HEAL_RECEIVED }) { }

    // Unit::HealBySpell calls it on the healer: the first unit is the one healing, the second the one healed
    void ModifyHealReceived(Unit* healer, Unit* target, uint32& heal, SpellInfo const* spellInfo) override
    {
        NikoCraftRework::ModifyHealDone(healer, target, spellInfo, heal);
    }

    void ModifyMeleeDamage(Unit* target, Unit* attacker, uint32& damage) override
    {
        NikoCraftRework::ModifyMeleeDamageDone(attacker, target, damage);
        NikoCraftRework::ModifyDamageTaken(target, nullptr, damage, attacker);
    }

    void ModifySpellDamageTaken(Unit* target, Unit* attacker, int32& damage, SpellInfo const* spellInfo) override
    {
        NikoCraftRework::ModifySpellDamageDone(attacker, target, spellInfo, damage);
        if (damage > 0)
        {
            uint32 taken = uint32(damage);
            NikoCraftRework::ModifyDamageTaken(target, spellInfo, taken, attacker);
            damage = int32(taken);
        }
    }

    // periodic damage (periodic heals come through here too: left alone)
    void ModifyPeriodicDamageAurasTick(Unit* target, Unit* attacker, uint32& damage, SpellInfo const* spellInfo) override
    {
        if (spellInfo && (spellInfo->HasAura(SPELL_AURA_PERIODIC_HEAL) || spellInfo->HasAura(SPELL_AURA_OBS_MOD_HEALTH)))
            return;
        NikoCraftRework::ModifyPeriodicDamageDone(attacker, target, spellInfo, damage);
        NikoCraftRework::ModifyDamageTaken(target, spellInfo, damage, attacker);
    }

    void OnAuraApply(Unit* unit, Aura* aura) override
    {
        NikoCraftRework::OnAuraApply(unit, aura);
    }

    void OnAuraRemove(Unit* unit, AuraApplication* aurApp, AuraRemoveMode /*mode*/) override
    {
        if (aurApp)
            NikoCraftRework::OnAuraRemove(unit, aurApp->GetBase());
    }
};

// kills, updates, casts
class NikoCraft_ReworkPlayer : public PlayerScript
{
public:
    NikoCraft_ReworkPlayer() : PlayerScript("NikoCraft_ReworkPlayer", { PLAYERHOOK_ON_CREATURE_KILL, PLAYERHOOK_ON_PVP_KILL,
        PLAYERHOOK_ON_UPDATE, PLAYERHOOK_ON_SPELL_CAST, PLAYERHOOK_ON_LOGOUT }) { }

    void OnPlayerCreatureKill(Player* killer, Creature* killed) override
    {
        NikoCraftRework::OnKill(killer, killed && killer->isHonorOrXPTarget(killed));
    }

    void OnPlayerPVPKill(Player* killer, Player* /*killed*/) override
    {
        NikoCraftRework::OnKill(killer, true);
    }

    void OnPlayerLogout(Player* player) override
    {
        NikoCraftRework::OnLogout(player);
    }

    void OnPlayerUpdate(Player* player, uint32 /*diff*/) override
    {
        NikoCraftRework::OnUpdate(player);
    }

    void OnPlayerSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override
    {
        if (spell)
            NikoCraftRework::OnSpellCast(player, spell->GetSpellInfo(), spell->m_targets.GetUnitTarget());
    }
};

// the Paladin and Priest in tandem: Sacred Shield's shield - Reflective Shield and Rapture from the paladin's Priest talents
class spell_nikocraft_sacred_ward_tandem : public AuraScript
{
    PrepareAuraScript(spell_nikocraft_sacred_ward_tandem);

    void Absorbed(AuraEffect* aurEff, DamageInfo& dmgInfo, uint32& absorbAmount)
    {
        NikoCraftRework::SacredWardAbsorbed(GetTarget(), dmgInfo.GetAttacker(), dmgInfo.GetSpellInfo(), absorbAmount, aurEff);
    }

    void Removed(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (GetTargetApplication() && GetTargetApplication()->GetRemoveMode() == AURA_REMOVE_BY_ENEMY_SPELL)
            NikoCraftRework::SacredWardBroken(GetTarget());
    }

    void Register() override
    {
        AfterEffectAbsorb += AuraEffectAbsorbFn(spell_nikocraft_sacred_ward_tandem::Absorbed, EFFECT_0);
        AfterEffectRemove += AuraEffectRemoveFn(spell_nikocraft_sacred_ward_tandem::Removed, EFFECT_0, SPELL_AURA_SCHOOL_ABSORB, AURA_EFFECT_HANDLE_REAL);
    }
};

// ... and Power Word: Shield (every rank): what it absorbs on a paladin gives Spiritual Attunement's mana
class spell_nikocraft_pw_shield_tandem : public AuraScript
{
    PrepareAuraScript(spell_nikocraft_pw_shield_tandem);

    void Absorbed(AuraEffect* /*aurEff*/, DamageInfo& /*dmgInfo*/, uint32& absorbAmount)
    {
        NikoCraftRework::ShieldAbsorbedOn(GetTarget(), absorbAmount);
    }

    void Register() override
    {
        AfterEffectAbsorb += AuraEffectAbsorbFn(spell_nikocraft_pw_shield_tandem::Absorbed, EFFECT_0);
    }
};

// NikoCraft.Talents.OpenClassWide: read at startup and on `.reload config`; the open talents' table built at startup
class NikoCraft_ReworkWorld : public WorldScript
{
public:
    NikoCraft_ReworkWorld() : WorldScript("NikoCraft_ReworkWorld", { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP }) { }

    void OnAfterConfigLoad(bool /*reload*/) override
    {
        NikoCraftRework::LoadConfig();
    }

    void OnStartup() override
    {
        NikoCraftRework::LoadOpenTalents();
    }
};

void AddSC_nikocraft_rework()
{
    RegisterSpellScript(spell_nikocraft_sacred_ward_tandem);
    RegisterSpellScript(spell_nikocraft_pw_shield_tandem);
    new NikoCraft_ReworkUnit();
    new NikoCraft_ReworkPlayer();
    new NikoCraft_ReworkWorld();
}
