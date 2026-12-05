/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * World PvP events: hooks and commands. The logic lives in
 * src/server/game/AI/NpcBots/nikocraft_world_pvp.cpp.
 *
 *   .worldpvp            the current raid (or when the next war party forms)
 *   .worldpvp start      start a raid on a town near you (GM)
 *   .bounty              your current bounty
 *   .bounty new          get a new bounty (GM)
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
#include "ScriptMgr.h"
#include "WorldSession.h"
#include "nikocraft_world_pvp.h"

using namespace Acore::ChatCommands;

class NikoCraft_WorldPvPWorld : public WorldScript
{
public:
    NikoCraft_WorldPvPWorld() : WorldScript("NikoCraft_WorldPvPWorld", { WORLDHOOK_ON_UPDATE }) { }

    void OnUpdate(uint32 diff) override { NikoCraftWorldPvP::Update(diff); }
};

class NikoCraft_WorldPvPBot : public NpcBotScript
{
public:
    NikoCraft_WorldPvPBot() : NpcBotScript("NikoCraft_WorldPvPBot", { NPCBOTHOOK_ON_DEATH }) { }

    void OnNpcBotDeath(Creature* bot, Unit* killer) override { NikoCraftWorldPvP::OnBotDeath(bot, killer); }
};

class NikoCraft_WorldPvPCommands : public CommandScript
{
public:
    NikoCraft_WorldPvPCommands() : CommandScript("NikoCraft_WorldPvPCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "worldpvp", HandleWorldPvPCommand, SEC_PLAYER, Console::No },
            { "bounty",   HandleBountyCommand,   SEC_PLAYER, Console::No },
        };
        return commandTable;
    }

    static Player* PlayerOf(ChatHandler* handler)
    {
        return handler->GetSession() ? handler->GetSession()->GetPlayer() : nullptr;
    }

    static bool IsGM(ChatHandler* handler)
    {
        return handler->GetSession() && handler->GetSession()->GetSecurity() >= SEC_GAMEMASTER;
    }

    static bool HandleWorldPvPCommand(ChatHandler* handler, Optional<std::string> arg)
    {
        Player* player = PlayerOf(handler);
        if (!player)
            return false;
        if (arg && *arg == "start")
            return IsGM(handler) && NikoCraftWorldPvP::StartRaidNear(handler, player);
        NikoCraftWorldPvP::ShowRaid(handler, player);
        return true;
    }

    static bool HandleBountyCommand(ChatHandler* handler, Optional<std::string> arg)
    {
        Player* player = PlayerOf(handler);
        if (!player)
            return false;
        if (arg && *arg == "new")
        {
            if (!IsGM(handler))
                return false;
            NikoCraftWorldPvP::NewBounty(handler, player); // says itself when there's no one to put a bounty on
            return true;
        }
        NikoCraftWorldPvP::ShowBounty(handler, player);
        return true;
    }
};

void AddSC_nikocraft_world_pvp()
{
    new NikoCraft_WorldPvPWorld();
    new NikoCraft_WorldPvPBot();
    new NikoCraft_WorldPvPCommands();
}
