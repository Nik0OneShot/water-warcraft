/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Scale to Me and the window at the portal: the hooks and the spell - the rules are in
 * game/AI/NpcBots/nikocraft_scale.cpp and nikocraft_portal.cpp.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Player.h"
#include "PlayerScript.h"
#include "MiscScript.h"
#include "ScriptMgr.h"
#include "SpellAuraEffects.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "WorldScript.h"
#include "nikocraft_challenge.h"
#include "nikocraft_loot.h"
#include "nikocraft_portal.h"
#include "nikocraft_roguelike.h"
#include "nikocraft_scale.h"

class NikoCraft_ScaleWorld : public WorldScript
{
public:
    NikoCraft_ScaleWorld() : WorldScript("NikoCraft_ScaleWorld", { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP }) { }

    void OnAfterConfigLoad(bool /*reload*/) override
    {
        NikoCraftScale::LoadConfig();
        NikoCraftPortal::LoadConfig();
        NikoCraftLoot::LoadConfig();
    }

    void OnStartup() override
    {
        NikoCraftScale::OnStartup();
        NikoCraftLoot::OnStartup();
    }
};

// loot filled for a character with Scale to Me on: its equipment made for the character's level
class NikoCraft_ScaleLoot : public MiscScript
{
public:
    NikoCraft_ScaleLoot() : MiscScript("NikoCraft_ScaleLoot", { MISCHOOK_ON_AFTER_LOOT_TEMPLATE_PROCESS }) { }

    void OnAfterLootTemplateProcess(Loot* loot, LootTemplate const* /*tab*/, LootStore const& /*store*/, Player* lootOwner, bool /*personal*/,
        bool /*noEmptyError*/, uint16 /*lootMode*/) override
    {
        NikoCraftLoot::OnLootFilled(loot, lootOwner);
    }
};

class NikoCraft_ScalePlayer : public PlayerScript
{
public:
    NikoCraft_ScalePlayer() : PlayerScript("NikoCraft_ScalePlayer", { PLAYERHOOK_ON_LOGIN, PLAYERHOOK_ON_UPDATE, PLAYERHOOK_ON_LEVEL_CHANGED,
        PLAYERHOOK_ON_MAP_CHANGED }) { }

    // every character knows Scale to Me (a new one too: it logs in); the panels where it stands
    void OnPlayerLogin(Player* player) override
    {
        NikoCraftScale::OnLogin(player);
        NikoCraftChallenge::SendPanels(player);
    }

    // the creatures around follow Scale to Me
    void OnPlayerUpdate(Player* player, uint32 diff) override { NikoCraftScale::OnUpdate(player, diff); }

    void OnPlayerLevelChanged(Player* player, uint8 /*oldLevel*/) override { NikoCraftScale::OnToggled(player); }

    // in or out of an instance: the Mythic+ panel shows or goes, the run panel stays up to date
    void OnPlayerMapChanged(Player* player) override
    {
        NikoCraftChallenge::SendPanels(player);
        NikoCraftRoguelike::SendPanel(player);
        NikoCraftScale::OnToggled(player);
    }
};

// Scale to Me (111200): cast it to turn it on - its buff; cast it again (or cancel the buff) to turn it off
class spell_nikocraft_scale_to_me : public SpellScript
{
    PrepareSpellScript(spell_nikocraft_scale_to_me);

    SpellCastResult CheckCast()
    {
        Player* player = GetCaster() ? GetCaster()->ToPlayer() : nullptr;
        if (!player)
            return SPELL_FAILED_DONT_REPORT;
        if (NikoCraftScale::OnCast(player))
            return SPELL_FAILED_DONT_REPORT;    // it was on: now it's off, nothing to cast
        return SPELL_CAST_OK;
    }

    void Register() override
    {
        OnCheckCast += SpellCheckCastFn(spell_nikocraft_scale_to_me::CheckCast);
    }
};

class spell_nikocraft_scale_to_me_aura : public AuraScript
{
    PrepareAuraScript(spell_nikocraft_scale_to_me_aura);

    void Toggled(AuraEffect const* /*aurEff*/, AuraEffectHandleModes /*mode*/)
    {
        if (Player* player = GetTarget() ? GetTarget()->ToPlayer() : nullptr)
            NikoCraftScale::OnToggled(player);
    }

    void Register() override
    {
        AfterEffectApply += AuraEffectApplyFn(spell_nikocraft_scale_to_me_aura::Toggled, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
        AfterEffectRemove += AuraEffectRemoveFn(spell_nikocraft_scale_to_me_aura::Toggled, EFFECT_0, SPELL_AURA_DUMMY, AURA_EFFECT_HANDLE_REAL);
    }
};

void AddSC_nikocraft_scale()
{
    new NikoCraft_ScaleWorld();
    new NikoCraft_ScalePlayer();
    new NikoCraft_ScaleLoot();
    RegisterSpellAndAuraScriptPair(spell_nikocraft_scale_to_me, spell_nikocraft_scale_to_me_aura);
}
