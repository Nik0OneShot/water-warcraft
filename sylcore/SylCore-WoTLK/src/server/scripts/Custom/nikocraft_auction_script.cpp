/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The living auction house: hooks and command. The logic lives in
 * src/server/game/AI/NpcBots/nikocraft_auction.cpp.
 *
 *   .ahbots          what the regulars carry and have up at the auction houses
 *   .ahbots post     everybody lists what they carry right now (GM)
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Chat.h"
#include "CommandScript.h"
#include "Creature.h"
#include "ScriptMgr.h"
#include "WorldSession.h"
#include "nikocraft_auction.h"

using namespace Acore::ChatCommands;

class NikoCraft_AuctionWorld : public WorldScript
{
public:
    NikoCraft_AuctionWorld() : WorldScript("NikoCraft_AuctionWorld", { WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE }) { }

    void OnStartup() override { NikoCraftAuction::Load(); }
    void OnUpdate(uint32 diff) override { NikoCraftAuction::Update(diff); }
};

class NikoCraft_AuctionBot : public NpcBotScript
{
public:
    NikoCraft_AuctionBot() : NpcBotScript("NikoCraft_AuctionBot", { NPCBOTHOOK_ON_KILL }) { }

    void OnNpcBotKill(Creature* bot, Unit* victim) override { NikoCraftAuction::OnBotKill(bot, victim); }
};

class NikoCraft_AuctionCommands : public CommandScript
{
public:
    NikoCraft_AuctionCommands() : CommandScript("NikoCraft_AuctionCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "ahbots", HandleAhBotsCommand, SEC_PLAYER, Console::No },
        };
        return commandTable;
    }

    static bool HandleAhBotsCommand(ChatHandler* handler, Optional<std::string> arg)
    {
        if (arg && *arg == "post")
        {
            if (!handler->GetSession() || handler->GetSession()->GetSecurity() < SEC_GAMEMASTER)
                return false;
            NikoCraftAuction::PostAllNow(handler);
        }
        NikoCraftAuction::ShowStats(handler);
        return true;
    }
};

void AddSC_nikocraft_auction()
{
    new NikoCraft_AuctionWorld();
    new NikoCraft_AuctionBot();
    new NikoCraft_AuctionCommands();
}
