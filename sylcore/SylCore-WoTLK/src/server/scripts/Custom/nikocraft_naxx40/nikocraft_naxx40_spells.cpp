/*
 * This file is part of the AzerothCore Project. See AUTHORS file for Copyright information
 *
 * NikoCraft's 40-player Naxxramas (docs/NAXX40.md): the vanilla numbers of spells both versions cast. Ported from
 * mod-individual-progression's naxx40Scripts/custom_spells_40.cpp (Sogladev's Naxx 40 scripts; MIT, copyright (c) 2021
 * AzerothCore). Each one changes a spell only in the vanilla instance (map 533, 10-player heroic) and leaves the Wrath
 * fight as it is - their bindings are added beside the Wrath ones (2026_11_28_20_nikocraft_naxx40_instance.sql).
 *
 * NikoCraft's changes: in namespace NikoCraftNaxx40; Consumption's vanilla damage is in the shared script
 * (spell_generic.cpp spell_gen_consumption); the radius mods are gone where they made a circle bigger or smaller than the
 * one drawn on the ground (upstream's 3000 / 3500 were shares in 1/10000s: Locust Swarm 7.5 yards, the Plaguebringer's
 * wrath 5.25 - the spells' own 25 and 15 yards now); Corrupted Mind takes hired bots and a classless character too
 * (upstream: the healing classes only), and its "no heals" check holds for bots as for players. The check's script name
 * is spell_naxx40_corrupted_mind_check (upstream: isAllowedToCastSpell).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "Creature.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "SpellAuraDefines.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "bot_ai.h"
#include "nikocraft_classless.h"
#include "nikocraft_naxx40.h"

namespace NikoCraftNaxx40
{
namespace
{
    bool InVanilla(Unit const* unit)
    {
        return unit && IsVanilla(unit->FindMap());
    }

// 28785 - Locust Swarm: ~1500 damage to ~1000 (the swarm keeps its 25 yards - the circle its cast shows)
enum LocustSwarm
{
    SPELL_LOCUST_SWARM_TRIGGER      = 28786, // periodic effect
};

class spell_anub_locust_swarm_aura_40 : public AuraScript
{
    PrepareAuraScript(spell_anub_locust_swarm_aura_40);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_LOCUST_SWARM_TRIGGER });
    }

    void HandleTriggerSpell(AuraEffect const* /*aurEff*/)
    {
        Unit* caster = GetCaster();
        if (!InVanilla(caster))
            return;
        PreventDefaultAction();
        int32 modifiedLocustSwarmDamage = 812;
        CustomSpellValues values;
        values.AddSpellMod(SPELLVALUE_BASE_POINT0, modifiedLocustSwarmDamage);
        caster->CastCustomSpell(SPELL_LOCUST_SWARM_TRIGGER, values, caster, TRIGGERED_FULL_MASK, nullptr, nullptr, GetCasterGUID());
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_anub_locust_swarm_aura_40::HandleTriggerSpell, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL);
    }
};

// 28241 - Poison Cloud: ~3k to ~1k
class spell_grobbulus_poison_cloud_poison_damage_40 : public SpellScript
{
    PrepareSpellScript(spell_grobbulus_poison_cloud_poison_damage_40);

    void HandleDamageCalc(SpellEffIndex /*effIndex*/)
    {
        if (!InVanilla(GetCaster()))
            return;
        SetEffectValue(urand(1110, 1290));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_grobbulus_poison_cloud_poison_damage_40::HandleDamageCalc, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// 29350 - Plague Cloud
enum PlagueCloud
{
    SPELL_PLAGUE_CLOUD_TRIGGER      = 30122,
};

class spell_heigan_plague_cloud_aura_40 : public AuraScript
{
    PrepareAuraScript(spell_heigan_plague_cloud_aura_40);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_PLAGUE_CLOUD_TRIGGER });
    }

    void HandleTriggerSpell(AuraEffect const* /*aurEff*/)
    {
        Unit* caster = GetCaster();
        if (!InVanilla(caster))
            return;
        PreventDefaultAction();
        int32 bp0 = 4000;
        caster->CastCustomSpell(caster, SPELL_PLAGUE_CLOUD_TRIGGER, &bp0, 0, 0, true);
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_heigan_plague_cloud_aura_40::HandleTriggerSpell, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL);
    }
};

// 29371 - Eruption
class spell_heigan_eruption_40 : public SpellScript
{
    PrepareSpellScript(spell_heigan_eruption_40);

    void HandleDamageCalc(SpellEffIndex /*effIndex*/)
    {
        if (!InVanilla(GetCaster()))
            return;
        SetEffectValue(urand(3500, 4500));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_heigan_eruption_40::HandleDamageCalc, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// 26234, 28819 - Submerge Visual (the Stoneskin Gargoyles, the Eye Stalks)
class spell_submerge_visual_aura : public AuraScript
{
    PrepareAuraScript(spell_submerge_visual_aura);

    void OnApply(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->SetStandState(UNIT_STAND_STATE_SUBMERGED);
    }

    void OnRemove(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        GetTarget()->SetStandState(UNIT_STAND_STATE_STAND);
    }

    void Register() override
    {
        OnEffectApply += AuraEffectApplyFn(spell_submerge_visual_aura::OnApply, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        OnEffectRemove += AuraEffectRemoveFn(spell_submerge_visual_aura::OnRemove, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

// 28457 - Dark Blast
class spell_kelthuzad_dark_blast_40 : public SpellScript
{
    PrepareSpellScript(spell_kelthuzad_dark_blast_40);

    void CalculateDamage(SpellEffIndex /*effIndex*/)
    {
        if (!InVanilla(GetCaster()))
            return;
        SetEffectValue(urand(1750, 2250));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_kelthuzad_dark_blast_40::CalculateDamage, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// 28479 - Frostbolt
class spell_kelthuzad_frostbolt_40 : public SpellScript
{
    PrepareSpellScript(spell_kelthuzad_frostbolt_40);

    void CalculateDamage(SpellEffIndex /*effIndex*/)
    {
        if (!InVanilla(GetCaster()))
            return;
        SetEffectValue(urand(2550, 3450));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_kelthuzad_frostbolt_40::CalculateDamage, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// 28547 - Chill (Blizzard)
class spell_sapphiron_chill_40 : public AuraScript
{
    PrepareAuraScript(spell_sapphiron_chill_40);

    void CalculateAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& /*canBeRecalculated*/)
    {
        if (!InVanilla(GetCaster()))
            return;
        amount = urand(3063, 3937);
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_sapphiron_chill_40::CalculateAmount, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE);
    }
};

// 28522 - Icebolt
class spell_sapphiron_icebolt_40 : public SpellScript
{
    PrepareSpellScript(spell_sapphiron_icebolt_40);

    void CalculateDamage(SpellEffIndex /*effIndex*/)
    {
        if (!InVanilla(GetCaster()))
            return;
        SetEffectValue(urand(2625, 3375));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_sapphiron_icebolt_40::CalculateDamage, EFFECT_1, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// 28531 - Frost Aura
class spell_sapphiron_frost_aura_40 : public AuraScript
{
    PrepareAuraScript(spell_sapphiron_frost_aura_40);

    void CalculateAmount(AuraEffect const* /*aurEff*/, int32& amount, bool& /*canBeRecalculated*/)
    {
        if (!InVanilla(GetCaster()))
            return;
        if (urand(0, 99) == 0) // 1% chance to receive extra Frost Aura tick
            return;
        amount *= 0.5; // Reduce damage by 50% (1200bp -> 600bp)
    }

    void Register() override
    {
        DoEffectCalcAmount += AuraEffectCalcAmountFn(spell_sapphiron_frost_aura_40::CalculateAmount, EFFECT_0, SPELL_AURA_PERIODIC_DAMAGE);
    }
};

// 60960 - War Stomp - Patchwork Golem
class spell_patchwork_golem_war_stomp_40 : public SpellScript
{
    PrepareSpellScript(spell_patchwork_golem_war_stomp_40);

    void CalculateDamage(SpellEffIndex /*effIndex*/)
    {
        if (!InVanilla(GetCaster()))
            return;
        SetHitDamage(urand(936, 1064));
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_patchwork_golem_war_stomp_40::CalculateDamage, EFFECT_2, SPELL_EFFECT_WEAPON_DAMAGE);
    }
};

// 29213 - Curse of the Plaguebringer
enum CurseOfThePlaguebringer
{
    SPELL_REVENGE_OF_THE_PLAGUEBRINGER = 29214,
};

class spell_noth_curse_of_the_plaguebringer_aura_40 : public AuraScript
{
    PrepareAuraScript(spell_noth_curse_of_the_plaguebringer_aura_40);

    bool Validate(SpellInfo const* /*spellInfo*/) override
    {
        return ValidateSpellInfo({ SPELL_REVENGE_OF_THE_PLAGUEBRINGER }); // Revenge of the Plaguebringer
    }

    void HandleTriggerSpell(AuraEffect const* /*aurEff*/)
    {
        if (!InVanilla(GetCaster()))
            return;
        PreventDefaultAction();
        CustomSpellValues values;
        int32 bp0 = 1757; // instant damage
        int32 bp1 = 874; // periodic damage
        values.AddSpellMod(SPELLVALUE_BASE_POINT0, bp0);
        values.AddSpellMod(SPELLVALUE_BASE_POINT1, bp1);
        GetTarget()->CastCustomSpell(SPELL_REVENGE_OF_THE_PLAGUEBRINGER, values, GetTarget(), TRIGGERED_NONE, nullptr, nullptr, GetCasterGUID());
    }

    void Register() override
    {
        OnEffectPeriodic += AuraEffectPeriodicFn(spell_noth_curse_of_the_plaguebringer_aura_40::HandleTriggerSpell, EFFECT_0, SPELL_AURA_PERIODIC_TRIGGER_SPELL);
    }
};

// 26046 - Razuvious - Mana Burn - Alternative for Disrupting Shout
class spell_razuvious_disrupting_shout_40 : public SpellScript
{
    PrepareSpellScript(spell_razuvious_disrupting_shout_40);

    void CalculateDamage(SpellEffIndex /*effIndex*/)
    {
        if (!InVanilla(GetCaster()))
            return;
        SetEffectValue(urand(4050, 4950));
    }

    void Register() override
    {
        OnEffectHitTarget += SpellEffectFn(spell_razuvious_disrupting_shout_40::CalculateDamage, EFFECT_0, SPELL_EFFECT_POWER_BURN);
    }
};

// 28450 Unholy Staff
class spell_unholy_staff_arcane_explosion_40 : public SpellScript
{
    PrepareSpellScript(spell_unholy_staff_arcane_explosion_40);

    void PreventLaunchHit(SpellEffIndex effIndex)
    {
        Unit* caster = GetCaster();
        if (!InVanilla(caster))
            return;
        if (Unit* target = GetHitUnit())
        {
            if (target->IsWithinDist2d(caster, 20.0f))
                SetEffectValue(urand(1838, 2361));
            else
                PreventHitDefaultEffect(effIndex);
        }
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_unholy_staff_arcane_explosion_40::PreventLaunchHit, EFFECT_1, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// 28153 Disease cloud, Sewage Slime
class spell_disease_cloud_damage_40 : public SpellScript
{
    PrepareSpellScript(spell_disease_cloud_damage_40);

    void HandleDamageCalc(SpellEffIndex /*effIndex*/)
    {
        if (!InVanilla(GetCaster()))
            return;
        SetEffectValue(urand(278, 322));
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_disease_cloud_damage_40::HandleDamageCalc, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// 28135 Static Field
class spell_feugen_static_field_40 : public SpellScript
{
    PrepareSpellScript(spell_feugen_static_field_40);

    void HandleDamageCalc(SpellEffIndex /*effIndex*/)
    {
        if (!InVanilla(GetCaster()))
            return;
        if (Unit* target = GetHitUnit())
        {
            int32 drainedAmount = -target->ModifyPower(POWER_MANA, -500);
            SetEffectValue(drainedAmount);
        }
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_feugen_static_field_40::HandleDamageCalc, EFFECT_0, SPELL_EFFECT_SCHOOL_DAMAGE);
    }
};

// 29201 - Corrupted Mind (Loatheb): a healer's heals are held back for a while (the class's own aura)
enum CorruptedMind
{
    SPELL_CORRUPTED_MIND_DRUID      = 29194, // priests should be getting 29185, but it triggers on dmg effects as well
    SPELL_CORRUPTED_MIND_PALADIN    = 29196,
    SPELL_CORRUPTED_MIND_SHAMAN     = 29198,
    CORRUPTED_MIND_CLASS_SCRIPT     = 4327
};

class spell_loatheb_corrupted_mind_40 : public SpellScript
{
    PrepareSpellScript(spell_loatheb_corrupted_mind_40);

    void HandleEffect(SpellEffIndex /*effIndex*/)
    {
        Unit* caster = GetCaster();
        Unit* target = GetHitUnit();
        if (!caster || !target)
            return;

        uint8 cls = 0;
        if (Player* player = target->ToPlayer())
        {
            //NikoCraft: a classless character heals with any class's spells - the druid's aura holds them all back
            cls = NikoCraftClassless::Is(player) ? uint8(CLASS_DRUID) : player->getClass();
        }
        else if (target->IsNPCBot())
        {
            //NikoCraft: a hired bot heals too
            if (bot_ai const* ai = target->ToCreature()->GetBotAI())
                cls = ai->GetBotClass();
        }
        else
            return;

        uint32 spellId = 0;
        switch (cls)
        {
            case CLASS_PRIEST:
            case CLASS_DRUID:
                spellId = SPELL_CORRUPTED_MIND_DRUID;
                break;
            case CLASS_PALADIN:
                spellId = SPELL_CORRUPTED_MIND_PALADIN;
                break;
            case CLASS_SHAMAN:
                spellId = SPELL_CORRUPTED_MIND_SHAMAN;
                break;
            default:
                return; // ignore for non-healing classes
        }

        caster->CastSpell(target, spellId, TRIGGERED_FULL_MASK);
    }

    void Register() override
    {
        OnEffectLaunchTarget += SpellEffectFn(spell_loatheb_corrupted_mind_40::HandleEffect, EFFECT_0, SPELL_EFFECT_DUMMY);
    }
};

// the healing spells under Corrupted Mind: they fizzle in the vanilla instance while it holds (upstream:
// isAllowedToCastSpell - players only; NikoCraft: hired bots too)
class spell_naxx40_corrupted_mind_check : public SpellScript
{
    PrepareSpellScript(spell_naxx40_corrupted_mind_check);

    SpellCastResult CheckCorruptedMind()
    {
        Unit* caster = GetCaster();
        if (!caster || (!caster->IsPlayer() && !caster->IsNPCBot()))
            return SPELL_CAST_OK;

        // Only enforce the check in the vanilla Naxxramas
        if (!InVanilla(caster))
            return SPELL_CAST_OK;

        // Check class override auras (Corrupted Mind)
        for (AuraEffect const* auraEff : caster->GetAuraEffectsByType(SPELL_AURA_OVERRIDE_CLASS_SCRIPTS))
            if (auraEff && auraEff->GetSpellInfo() && auraEff->GetSpellInfo()->Effects[EFFECT_0].MiscValue == CORRUPTED_MIND_CLASS_SCRIPT)
                return SPELL_FAILED_FIZZLE;

        return SPELL_CAST_OK;
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_naxx40_corrupted_mind_check::CheckCorruptedMind);
    }
};
}
}

void AddSC_nikocraft_naxx40_spells()
{
    using namespace NikoCraftNaxx40;
    RegisterSpellScript(spell_anub_locust_swarm_aura_40);
    RegisterSpellScript(spell_grobbulus_poison_cloud_poison_damage_40);
    RegisterSpellScript(spell_heigan_plague_cloud_aura_40);
    RegisterSpellScript(spell_heigan_eruption_40);
    RegisterSpellScript(spell_submerge_visual_aura);
    RegisterSpellScript(spell_kelthuzad_dark_blast_40);
    RegisterSpellScript(spell_kelthuzad_frostbolt_40);
    RegisterSpellScript(spell_sapphiron_icebolt_40);
    RegisterSpellScript(spell_sapphiron_frost_aura_40);
    RegisterSpellScript(spell_sapphiron_chill_40);
    RegisterSpellScript(spell_patchwork_golem_war_stomp_40);
    RegisterSpellScript(spell_noth_curse_of_the_plaguebringer_aura_40);
    RegisterSpellScript(spell_razuvious_disrupting_shout_40);
    RegisterSpellScript(spell_unholy_staff_arcane_explosion_40);
    RegisterSpellScript(spell_disease_cloud_damage_40);
    RegisterSpellScript(spell_feugen_static_field_40);
    RegisterSpellScript(spell_loatheb_corrupted_mind_40);
    RegisterSpellScript(spell_naxx40_corrupted_mind_check);
}
