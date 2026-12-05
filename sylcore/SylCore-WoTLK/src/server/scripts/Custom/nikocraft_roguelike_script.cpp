/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The roguelike: its hooks and the .rogue command - the rules are in game/AI/NpcBots/nikocraft_roguelike.cpp.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Chat.h"
#include "CommandScript.h"
#include "Player.h"
#include "PlayerScript.h"
#include "ScriptMgr.h"
#include "WorldScript.h"
#include "WorldSession.h"
#include "nikocraft_roguelike.h"

using namespace Acore::ChatCommands;

class NikoCraft_RoguelikeWorld : public WorldScript
{
public:
    NikoCraft_RoguelikeWorld() : WorldScript("NikoCraft_RoguelikeWorld", { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_STARTUP }) { }

    void OnAfterConfigLoad(bool /*reload*/) override { NikoCraftRoguelike::LoadConfig(); }
    void OnStartup() override { NikoCraftRoguelike::OnStartup(); }
};

class NikoCraft_RoguelikePlayer : public PlayerScript
{
public:
    NikoCraft_RoguelikePlayer() : PlayerScript("NikoCraft_RoguelikePlayer", { PLAYERHOOK_ON_PLAYER_JUST_DIED, PLAYERHOOK_ON_LOGIN,
        PLAYERHOOK_ON_GOSSIP_SELECT }) { }

    void OnPlayerJustDied(Player* player) override { NikoCraftRoguelike::OnDeath(player); }
    void OnPlayerLogin(Player* player) override { NikoCraftRoguelike::OnLogin(player); }

    // the boons on offer: a menu of your own (no creature in it)
    void OnPlayerGossipSelect(Player* player, uint32 menuId, uint32 /*sender*/, uint32 action) override
    {
        NikoCraftRoguelike::OnGossip(player, menuId, action);
    }
};

class NikoCraft_RoguelikeCommands : public CommandScript
{
public:
    NikoCraft_RoguelikeCommands() : CommandScript("NikoCraft_RoguelikeCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "rogue", HandleRogue, SEC_PLAYER, Console::No },
        };
        return commandTable;
    }

    static bool HandleRogue(ChatHandler* handler, Optional<std::string> sub, Optional<std::string> arg)
    {
        Player* player = handler->GetSession() ? handler->GetSession()->GetPlayer() : nullptr;
        if (!player)
            return false;
        NikoCraftRoguelike::HandleCommand(handler, player, sub ? *sub : std::string(), arg ? *arg : std::string());
        return true;
    }
};

void AddSC_nikocraft_roguelike()
{
    new NikoCraft_RoguelikeWorld();
    new NikoCraft_RoguelikePlayer();
    new NikoCraft_RoguelikeCommands();
}
