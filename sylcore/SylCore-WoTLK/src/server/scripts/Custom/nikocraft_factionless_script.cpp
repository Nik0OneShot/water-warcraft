/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Factionless: its hooks and the .origin command - the rules are in
 * game/AI/NpcBots/nikocraft_factionless.cpp.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Chat.h"
#include "CommandScript.h"
#include "Creature.h"
#include "Player.h"
#include "PlayerScript.h"
#include "ScriptMgr.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "StringFormat.h"
#include "UnitScript.h"
#include "WorldScript.h"
#include "WorldSession.h"
#include "nikocraft_factionless.h"

using namespace Acore::ChatCommands;
namespace F = NikoCraftFactionless;

class NikoCraft_FactionlessWorld : public WorldScript
{
public:
    NikoCraft_FactionlessWorld() : WorldScript("NikoCraft_FactionlessWorld", { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP }) { }

    void OnAfterConfigLoad(bool /*reload*/) override { F::LoadConfig(); }
    void OnStartup() override { F::OnStartup(); }
};

class NikoCraft_FactionlessPlayer : public PlayerScript
{
public:
    NikoCraft_FactionlessPlayer() : PlayerScript("NikoCraft_FactionlessPlayer", { PLAYERHOOK_ON_LOGIN, PLAYERHOOK_ON_FIRST_LOGIN,
        PLAYERHOOK_ON_MAP_CHANGED, PLAYERHOOK_ON_UPDATE_AREA, PLAYERHOOK_ON_UPDATE_ZONE, PLAYERHOOK_ON_DELETE_FROM_DB,
        PLAYERHOOK_ON_REPUTATION_CHANGE }) { }

    void OnPlayerLogin(Player* player) override { F::OnLogin(player); }
    void OnPlayerMapChanged(Player* player) override { F::OnMapChanged(player); }
    void OnPlayerUpdateArea(Player* player, uint32 /*oldArea*/, uint32 /*newArea*/) override { F::OnArea(player); }
    void OnPlayerUpdateZone(Player* player, uint32 /*newZone*/, uint32 /*newArea*/) override { F::OnArea(player); }
    void OnPlayerDeleteFromDB(CharacterDatabaseTransaction /*trans*/, uint32 guid) override { F::OnDelete(guid); }

    bool OnPlayerReputationChange(Player* player, uint32 factionID, int32& standing, bool /*incremental*/) override
    {
        F::OnReputationChange(player, factionID, standing);
        return true;
    }
};

// a factionless character's kills (its own, its bots', its pets'): the victim's faction thinks less of it
class NikoCraft_FactionlessUnits : public UnitScript
{
public:
    NikoCraft_FactionlessUnits() : UnitScript("NikoCraft_FactionlessUnits", true, { UNITHOOK_ON_UNIT_DEATH }) { }

    void OnUnitDeath(Unit* unit, Unit* killer) override { F::OnKill(unit, killer); }
};

// GM / tests: .origin [info] | choose | reset | set alliance|horde|factionless [people] - on the selected character
class NikoCraft_FactionlessCommands : public CommandScript
{
public:
    NikoCraft_FactionlessCommands() : CommandScript("NikoCraft_FactionlessCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "origin", HandleOrigin, SEC_GAMEMASTER, Console::No },
        };
        return commandTable;
    }

    static bool HandleOrigin(ChatHandler* handler, Optional<std::string> sub, Optional<std::string> arg1, Optional<std::string> arg2)
    {
        Player* target = handler->getSelectedPlayerOrSelf();
        if (!target)
            return false;
        F::HandleCommand(handler, target, sub ? *sub : std::string(), arg1 ? *arg1 : std::string(), arg2 ? *arg2 : std::string());
        return true;
    }
};

void AddSC_nikocraft_factionless()
{
    new NikoCraft_FactionlessWorld();
    new NikoCraft_FactionlessPlayer();
    new NikoCraft_FactionlessUnits();
    new NikoCraft_FactionlessCommands();
}
