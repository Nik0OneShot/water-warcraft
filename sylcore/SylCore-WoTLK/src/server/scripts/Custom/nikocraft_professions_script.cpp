/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Professions for hired bots: loading and commands (select one of your bots first). The logic lives in
 * src/server/game/AI/NpcBots/nikocraft_professions.cpp.
 *
 *   .botprof                                  its professions and skill
 *   .botprof set <gathering> <crafting>       choose them (mining|herbalism|skinning, alchemy|blacksmithing|...)
 *   .botprof gather on|off                    gathering for you on or off
 *   .botcraft [search]                        the recipes it knows (and what you have of the materials)
 *   .botcraft make <name|id|item link> [n]    craft from your materials
 *   .botcraft learn                           teach it the recipes in your bags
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
#include "nikocraft_professions.h"

#include <algorithm>
#include <cctype>

using namespace Acore::ChatCommands;

class NikoCraft_ProfessionsWorld : public WorldScript
{
public:
    NikoCraft_ProfessionsWorld() : WorldScript("NikoCraft_ProfessionsWorld", { WORLDHOOK_ON_STARTUP }) { }

    void OnStartup() override { NikoCraftProfessions::Load(); }
};

class NikoCraft_ProfessionsCommands : public CommandScript
{
public:
    NikoCraft_ProfessionsCommands() : CommandScript("NikoCraft_ProfessionsCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "botprof",  HandleBotProfCommand,  SEC_PLAYER, Console::No },
            { "botcraft", HandleBotCraftCommand, SEC_PLAYER, Console::No },
        };
        return commandTable;
    }

    // the player's own hired bot under the cursor
    static Creature* MyBot(ChatHandler* handler, Player*& player)
    {
        player = handler->GetSession() ? handler->GetSession()->GetPlayer() : nullptr;
        Creature* bot = handler->getSelectedCreature();
        if (!player || !bot || !bot->IsNPCBot() || bot->IsFreeBot() || bot->GetBotOwner() != player)
        {
            handler->SendSysMessage("Select one of your own bots first.");
            return nullptr;
        }
        return bot;
    }

    static std::vector<std::string> Words(std::string_view text)
    {
        std::vector<std::string> out;
        std::string cur;
        for (char c : text)
        {
            if (std::isspace(static_cast<unsigned char>(c)))
            {
                if (!cur.empty())
                    out.push_back(cur);
                cur.clear();
            }
            else
                cur += c;
        }
        if (!cur.empty())
            out.push_back(cur);
        return out;
    }

    static bool HandleBotProfCommand(ChatHandler* handler, Tail args)
    {
        Player* player;
        Creature* bot = MyBot(handler, player);
        if (!bot)
            return true;
        std::vector<std::string> const w = Words(args);
        if (w.size() >= 3 && w[0] == "set")
            NikoCraftProfessions::SetProfessions(handler, bot, w[1], w[2]);
        else if (w.size() >= 2 && w[0] == "gather")
            NikoCraftProfessions::SetGathering(handler, bot, w[1] != "off");
        else
            NikoCraftProfessions::ShowProfessions(handler, bot);
        return true;
    }

    static bool HandleBotCraftCommand(ChatHandler* handler, Tail args)
    {
        Player* player;
        Creature* bot = MyBot(handler, player);
        if (!bot)
            return true;
        std::string text(args);
        text.erase(0, text.find_first_not_of(' '));
        if (text.rfind("learn", 0) == 0)
        {
            NikoCraftProfessions::LearnRecipes(handler, player, bot);
            return true;
        }
        if (text.rfind("make", 0) == 0)
        {
            std::string what = text.substr(4);
            what.erase(0, what.find_first_not_of(' '));
            uint32 count = 1;
            // a trailing number after the recipe is the count
            size_t const lastSpace = what.find_last_of(' ');
            if (lastSpace != std::string::npos)
            {
                std::string const tail = what.substr(lastSpace + 1);
                if (!tail.empty() && std::all_of(tail.begin(), tail.end(), [](unsigned char c) { return std::isdigit(c); }))
                {
                    count = uint32(std::strtoul(tail.c_str(), nullptr, 10));
                    what = what.substr(0, lastSpace);
                }
            }
            while (!what.empty() && what.back() == ' ')
                what.pop_back();
            if (what.empty())
            {
                handler->SendSysMessage("Usage: .botcraft make <name|recipe id|item link> [count]");
                return true;
            }
            NikoCraftProfessions::Craft(handler, player, bot, what, count);
            return true;
        }
        NikoCraftProfessions::ListRecipes(handler, player, bot, text);
        return true;
    }
};

void AddSC_nikocraft_professions()
{
    new NikoCraft_ProfessionsWorld();
    new NikoCraft_ProfessionsCommands();
}
