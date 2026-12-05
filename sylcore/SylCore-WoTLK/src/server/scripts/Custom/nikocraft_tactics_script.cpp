/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Formations & tactics presets for hired bots: loading and commands. The logic lives in
 * src/server/game/AI/NpcBots/nikocraft_tactics.cpp.
 *
 *   .formation [default|line|column|wedge|circle|spread]
 *   .tactics [balanced|focus|protect|passive]
 *   .tactics spread|kite [on|off]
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
#include "WorldSession.h"
#include "nikocraft_tactics.h"

using namespace Acore::ChatCommands;

class NikoCraft_TacticsWorld : public WorldScript
{
public:
    NikoCraft_TacticsWorld() : WorldScript("NikoCraft_TacticsWorld", { WORLDHOOK_ON_STARTUP }) { }

    void OnStartup() override { NikoCraftTactics::Load(); }
};

class NikoCraft_TacticsCommands : public CommandScript
{
public:
    NikoCraft_TacticsCommands() : CommandScript("NikoCraft_TacticsCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "formation", HandleFormationCommand, SEC_PLAYER, Console::No },
            { "tactics",   HandleTacticsCommand,   SEC_PLAYER, Console::No },
        };
        return commandTable;
    }

    static bool HandleFormationCommand(ChatHandler* handler, Optional<std::string> arg)
    {
        Player* player = handler->GetSession() ? handler->GetSession()->GetPlayer() : nullptr;
        if (!player)
            return false;
        NikoCraftTactics::HandleFormation(handler, player, arg ? *arg : std::string());
        return true;
    }

    static bool HandleTacticsCommand(ChatHandler* handler, Optional<std::string> arg, Optional<std::string> value)
    {
        Player* player = handler->GetSession() ? handler->GetSession()->GetPlayer() : nullptr;
        if (!player)
            return false;
        NikoCraftTactics::HandleTactics(handler, player, arg ? *arg : std::string(), value ? *value : std::string());
        return true;
    }
};

void AddSC_nikocraft_tactics()
{
    new NikoCraft_TacticsWorld();
    new NikoCraft_TacticsCommands();
}
