/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * .bgroles - shows your battleground team's plan and every generated bot's role
 * (see src/server/game/AI/NpcBots/nikocraft_bg_brain.h).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Battleground.h"
#include "Chat.h"
#include "CommandScript.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "WorldSession.h"
#include "nikocraft_bg_brain.h"

using namespace Acore::ChatCommands;

class NikoCraft_BGRolesCommands : public CommandScript
{
public:
    NikoCraft_BGRolesCommands() : CommandScript("NikoCraft_BGRolesCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "bgroles", HandleBGRolesCommand, SEC_PLAYER, Console::No },
        };
        return commandTable;
    }

    static bool HandleBGRolesCommand(ChatHandler* handler)
    {
        Player* player = handler->GetSession() ? handler->GetSession()->GetPlayer() : nullptr;
        Battleground* bg = player ? player->GetBattleground() : nullptr;
        if (!bg || bg->isArena())
        {
            handler->SendSysMessage("|cffff8000[BG]|r You're not in a battleground.");
            return true;
        }
        if (!NikoCraftBGBrain::Enabled())
        {
            handler->SendSysMessage("|cffff8000[BG]|r Battleground roles are turned off (NpcBot.NikoCraft.BGRoles.Enable).");
            return true;
        }
        for (std::string const& line : NikoCraftBGBrain::Describe(bg, player->GetBgTeamId()))
            handler->PSendSysMessage("|cffff8000[BG]|r {}", line);
        return true;
    }
};

void AddSC_nikocraft_bg_roles()
{
    new NikoCraft_BGRolesCommands();
}
