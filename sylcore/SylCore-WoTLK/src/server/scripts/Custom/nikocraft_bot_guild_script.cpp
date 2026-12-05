/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The bot guild: loading, hooks and commands. The logic lives in
 * src/server/game/AI/NpcBots/nikocraft_bot_guild.cpp.
 *
 *   .botguild                   your guild's regulars (or, guildless, the bot guilds of your side)
 *   .botguild join <name>       found / join that bot guild - its regulars join with you
 *   .botguild invite            recruit the regular you have selected
 *   .botguild kick <name>       send a regular off
 *   .botguild meetup            have an officer call a meet-up now
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Chat.h"
#include "CommandScript.h"
#include "Creature.h"
#include "NpcBotScript.h"
#include "Player.h"
#include "PlayerScript.h"
#include "ScriptMgr.h"
#include "WorldScript.h"
#include "WorldSession.h"
#include "nikocraft_bot_guild.h"

using namespace Acore::ChatCommands;

class NikoCraft_BotGuildWorld : public WorldScript
{
public:
    NikoCraft_BotGuildWorld() : WorldScript("NikoCraft_BotGuildWorld", { WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE }) { }

    void OnStartup() override { NikoCraftBotGuild::Load(); }
    void OnUpdate(uint32 diff) override { NikoCraftBotGuild::Update(diff); }
};

class NikoCraft_BotGuildPlayer : public PlayerScript
{
public:
    NikoCraft_BotGuildPlayer() : PlayerScript("NikoCraft_BotGuildPlayer",
        { PLAYERHOOK_ON_LOGIN, PLAYERHOOK_ON_LEVEL_CHANGED, PLAYERHOOK_ON_ACHI_COMPLETE, PLAYERHOOK_ON_CHAT_WITH_GUILD }) { }

    void OnPlayerLogin(Player* player) override { NikoCraftBotGuild::OnPlayerLogin(player); }

    void OnPlayerLevelChanged(Player* player, uint8 oldLevel) override
    {
        if (player->GetLevel() > oldLevel)
            NikoCraftBotGuild::OnPlayerLevelUp(player);
    }

    void OnPlayerAchievementComplete(Player* player, AchievementEntry const* /*achievement*/) override
    {
        NikoCraftBotGuild::OnPlayerAchievement(player);
    }

    void OnPlayerChat(Player* player, uint32 type, uint32 /*lang*/, std::string& msg, Guild* /*guild*/) override
    {
        if (type == CHAT_MSG_GUILD)
            NikoCraftBotGuild::OnPlayerGuildChat(player, msg);
    }
};

class NikoCraft_BotGuildBot : public NpcBotScript
{
public:
    NikoCraft_BotGuildBot() : NpcBotScript("NikoCraft_BotGuildBot", { NPCBOTHOOK_ON_LEVEL_CHANGE }) { }

    void OnNpcBotLevelChange(Creature* bot, uint8 oldLevel, uint8 newLevel) override
    {
        if (newLevel > oldLevel)
            NikoCraftBotGuild::OnBotLevelUp(bot, newLevel);
    }
};

class NikoCraft_BotGuildCommands : public CommandScript
{
public:
    NikoCraft_BotGuildCommands() : CommandScript("NikoCraft_BotGuildCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "botguild", HandleBotGuildCommand, SEC_PLAYER, Console::No },
        };
        return commandTable;
    }

    static bool HandleBotGuildCommand(ChatHandler* handler, Tail args)
    {
        Player* player = handler->GetSession() ? handler->GetSession()->GetPlayer() : nullptr;
        if (!player)
            return true;
        std::string text(args);
        text.erase(0, text.find_first_not_of(' '));
        while (!text.empty() && text.back() == ' ')
            text.pop_back();
        auto rest = [&text](size_t len) {
            std::string r = text.substr(std::min(len, text.size()));
            r.erase(0, r.find_first_not_of(' '));
            return r;
        };

        if (text.rfind("join", 0) == 0)
        {
            std::string const name = rest(4);
            if (name.empty())
                handler->SendSysMessage("Usage: .botguild join <guild name> (.botguild lists them)");
            else
                NikoCraftBotGuild::Join(handler, player, name);
        }
        else if (text.rfind("invite", 0) == 0)
        {
            Creature* bot = handler->getSelectedCreature();
            if (!bot || !bot->IsNPCBot())
                handler->SendSysMessage("Select a roaming regular of your side first.");
            else
                NikoCraftBotGuild::Invite(handler, player, bot);
        }
        else if (text.rfind("kick", 0) == 0)
        {
            std::string name = rest(4);
            if (name.empty())
                if (Creature* bot = handler->getSelectedCreature())
                    name = bot->GetName();
            if (name.empty())
                handler->SendSysMessage("Usage: .botguild kick <name> (or select the regular)");
            else
                NikoCraftBotGuild::Kick(handler, player, name);
        }
        else if (text.rfind("meetup", 0) == 0)
            NikoCraftBotGuild::MeetUpNow(handler, player);
        else
            NikoCraftBotGuild::Show(handler, player);
        return true;
    }
};

void AddSC_nikocraft_bot_guild()
{
    new NikoCraft_BotGuildWorld();
    new NikoCraft_BotGuildPlayer();
    new NikoCraft_BotGuildBot();
    new NikoCraft_BotGuildCommands();
}
