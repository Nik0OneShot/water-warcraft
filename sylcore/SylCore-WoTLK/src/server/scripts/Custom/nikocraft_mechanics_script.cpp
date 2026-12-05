/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Boss mechanics for hired bots: loading, the fight recorder's hooks and the command. The logic lives in
 * src/server/game/AI/NpcBots/nikocraft_mechanics.cpp; the rules in the world table nikocraft_bot_mechanic.
 *
 *   .botmech                  what's handled on this map, recorder on/off
 *   .botmech list             the rules for this map
 *   .botmech log on|off       the fight recorder (what hits you and your bots in instances / at world bosses)
 *   .botmech report [all]     the worst things no rule handles yet (this map, or everywhere)
 *   .botmech reload           re-read the table (GM)
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Chat.h"
#include "CommandScript.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "SpellAuras.h"
#include "UnitScript.h"
#include "WorldScript.h"
#include "WorldSession.h"
#include "nikocraft_mechanics.h"
#include "nikocraft_raidjobs.h"

using namespace Acore::ChatCommands;

class NikoCraft_MechanicsWorld : public WorldScript
{
public:
    NikoCraft_MechanicsWorld() : WorldScript("NikoCraft_MechanicsWorld", { WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE,
        }) { }

    void OnStartup() override { NikoCraftMechanics::Load(); }
    void OnUpdate(uint32 diff) override
    {
        NikoCraftMechanics::Update(diff);
    }
};

// the fight recorder: cheap no-ops unless someone has it on
class NikoCraft_MechanicsUnit : public UnitScript
{
public:
    NikoCraft_MechanicsUnit() : UnitScript("NikoCraft_MechanicsUnit", true, { UNITHOOK_MODIFY_SPELL_DAMAGE_TAKEN, UNITHOOK_MODIFY_PERIODIC_DAMAGE_AURAS_TICK,
        UNITHOOK_MODIFY_MELEE_DAMAGE, UNITHOOK_ON_AURA_APPLY, UNITHOOK_ON_UNIT_DEATH,
        }) { }

    void ModifySpellDamageTaken(Unit* target, Unit* attacker, int32& damage, SpellInfo const* spellInfo) override
    {
        if (damage > 0)
            NikoCraftMechanics::RecordDamage(target, attacker, uint32(damage), spellInfo);
    }

    void ModifyPeriodicDamageAurasTick(Unit* target, Unit* attacker, uint32& damage, SpellInfo const* spellInfo) override
    {
        NikoCraftMechanics::RecordDamage(target, attacker, damage, spellInfo);
    }

    void ModifyMeleeDamage(Unit* target, Unit* attacker, uint32& damage) override
    {
        NikoCraftMechanics::RecordDamage(target, attacker, damage, nullptr);
    }

    void OnAuraApply(Unit* unit, Aura* aura) override
    {
        NikoCraftMechanics::RecordAura(unit, aura);
    }

    void OnUnitDeath(Unit* unit, Unit* /*killer*/) override
    {
        NikoCraftMechanics::RecordDeath(unit);
    }
};

class NikoCraft_MechanicsCommands : public CommandScript
{
public:
    NikoCraft_MechanicsCommands() : CommandScript("NikoCraft_MechanicsCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "botmech", HandleBotMechCommand, SEC_PLAYER, Console::No },
        };
        return commandTable;
    }

    static bool HandleBotMechCommand(ChatHandler* handler, Tail args)
    {
        Player* player = handler->GetSession() ? handler->GetSession()->GetPlayer() : nullptr;
        if (!player)
            return true;
        std::string text(args);
        text.erase(0, text.find_first_not_of(' '));
        while (!text.empty() && text.back() == ' ')
            text.pop_back();

        if (text == "list")
            NikoCraftMechanics::ListRules(handler, player);
        else if (text == "jobs")
            NikoCraftRaidJobs::Describe(handler, player);
        else if (text == "log on" || text == "log")
            NikoCraftMechanics::SetLogging(handler, player, true);
        else if (text == "log off")
            NikoCraftMechanics::SetLogging(handler, player, false);
        else if (text == "report all")
            NikoCraftMechanics::Report(handler, player, true);
        else if (text == "report")
            NikoCraftMechanics::Report(handler, player, false);
        else if (text == "reload")
        {
            if (handler->GetSession()->GetSecurity() < SEC_GAMEMASTER)
                handler->SendSysMessage("Only a GM can reload the mechanics table.");
            else
                NikoCraftMechanics::Reload(handler);
        }
        else
            NikoCraftMechanics::ShowStatus(handler, player);
        return true;
    }
};

void AddSC_nikocraft_mechanics()
{
    new NikoCraft_MechanicsWorld();
    new NikoCraft_MechanicsUnit();
    new NikoCraft_MechanicsCommands();
}
