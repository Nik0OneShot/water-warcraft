/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Wintergrasp with bots: hooks and commands. The logic lives in
 * src/server/game/AI/NpcBots/nikocraft_wintergrasp.cpp.
 *
 *   .wgbots              the battle and the bots fighting in it
 *   .wgbots deploy       send the bots in now (GM; the battle must be running - .bf start 1)
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Chat.h"
#include "CommandScript.h"
#include "ScriptMgr.h"
#include "WorldSession.h"
#include "nikocraft_wintergrasp.h"

using namespace Acore::ChatCommands;

class NikoCraft_WintergraspWorld : public WorldScript
{
public:
    NikoCraft_WintergraspWorld() : WorldScript("NikoCraft_WintergraspWorld", { WORLDHOOK_ON_UPDATE }) { }

    void OnUpdate(uint32 diff) override { NikoCraftWintergrasp::Update(diff); }
};

class NikoCraft_WintergraspCommands : public CommandScript
{
public:
    NikoCraft_WintergraspCommands() : CommandScript("NikoCraft_WintergraspCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "wgbots", HandleWGBotsCommand, SEC_PLAYER, Console::No },
        };
        return commandTable;
    }

    static bool HandleWGBotsCommand(ChatHandler* handler, Optional<std::string> arg)
    {
        if (arg && *arg == "deploy")
        {
            if (!handler->GetSession() || handler->GetSession()->GetSecurity() < SEC_GAMEMASTER)
                return false;
            return NikoCraftWintergrasp::ForceDeploy(handler);
        }
        NikoCraftWintergrasp::Show(handler);
        return true;
    }
};

void AddSC_nikocraft_wintergrasp()
{
    new NikoCraft_WintergraspWorld();
    new NikoCraft_WintergraspCommands();
}
