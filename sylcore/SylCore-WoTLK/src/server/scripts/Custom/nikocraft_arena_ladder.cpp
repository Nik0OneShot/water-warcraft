/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Arena teams & seasons: hooks and the .ladder command. The logic lives in
 * src/server/game/AI/NpcBots/nikocraft_arena_teams.cpp.
 *
 *   .ladder                  your skirmish ratings and the current season
 *   .ladder 2v2|3v3|5v5      the standings of a bracket (bot teams and players)
 *   .ladder endseason        end the current season now (GM)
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
#include "nikocraft_arena_teams.h"

using namespace Acore::ChatCommands;

class NikoCraft_ArenaLadderBG : public AllBattlegroundScript
{
public:
    NikoCraft_ArenaLadderBG() : AllBattlegroundScript("NikoCraft_ArenaLadderBG", { ALLBATTLEGROUNDHOOK_ON_BATTLEGROUND_START, ALLBATTLEGROUNDHOOK_ON_BATTLEGROUND_END }) { }

    void OnBattlegroundStart(Battleground* bg) override { NikoCraftArenaTeams::OnArenaStart(bg); }
    void OnBattlegroundEnd(Battleground* bg, TeamId winnerTeam) override { NikoCraftArenaTeams::OnArenaEnd(bg, winnerTeam); }
};

class NikoCraft_ArenaLadderWorld : public WorldScript
{
public:
    NikoCraft_ArenaLadderWorld() : WorldScript("NikoCraft_ArenaLadderWorld", { WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE, WORLDHOOK_ON_SHUTDOWN }) { }

    void OnStartup() override { NikoCraftArenaTeams::Load(); }
    void OnUpdate(uint32 diff) override { NikoCraftArenaTeams::Update(diff); }
    void OnShutdown() override { NikoCraftArenaTeams::Flush(true); }
};

class NikoCraft_ArenaLadderPlayer : public PlayerScript
{
public:
    NikoCraft_ArenaLadderPlayer() : PlayerScript("NikoCraft_ArenaLadderPlayer", { PLAYERHOOK_ON_LOGIN }) { }

    void OnPlayerLogin(Player* player) override { NikoCraftArenaTeams::OnLogin(player); }
};

class NikoCraft_ArenaLadderCommands : public CommandScript
{
public:
    NikoCraft_ArenaLadderCommands() : CommandScript("NikoCraft_ArenaLadderCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "ladder", HandleLadderCommand, SEC_PLAYER, Console::No },
        };
        return commandTable;
    }

    static bool HandleLadderCommand(ChatHandler* handler, Optional<std::string> arg)
    {
        Player* player = handler->GetSession() ? handler->GetSession()->GetPlayer() : nullptr;
        if (!player)
            return false;

        if (!arg || arg->empty())
        {
            NikoCraftArenaTeams::ShowPlayer(handler, player);
            return true;
        }

        std::string const& a = *arg;
        if (a == "endseason")
        {
            if (handler->GetSession()->GetSecurity() < SEC_GAMEMASTER)
                return false;
            NikoCraftArenaTeams::EndSeasonNow();
            return true;
        }

        uint8 bracket = 0;
        if (a == "2" || a == "2v2")
            bracket = 2;
        else if (a == "3" || a == "3v3")
            bracket = 3;
        else if (a == "5" || a == "5v5")
            bracket = 5;
        if (!bracket)
        {
            handler->SendSysMessage("Usage: .ladder  |  .ladder 2v2 | 3v3 | 5v5");
            return true;
        }
        NikoCraftArenaTeams::ShowLadder(handler, player, bracket);
        return true;
    }
};

void AddSC_nikocraft_arena_ladder()
{
    new NikoCraft_ArenaLadderBG();
    new NikoCraft_ArenaLadderWorld();
    new NikoCraft_ArenaLadderPlayer();
    new NikoCraft_ArenaLadderCommands();
}
