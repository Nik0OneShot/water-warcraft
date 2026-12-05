/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Professions for your hired bots: every bot has a gathering and a crafting profession.
 *
 *   - gathering (mining, herbalism, skinning): out of combat the bot picks the herbs and veins near you and
 *     skins (or herbs / mines) the corpses you leave, and hands you what it gets - straight into your bags,
 *     by mail if they're full;
 *   - crafting (alchemy, blacksmithing, engineering, jewelcrafting, inscription, leatherworking, tailoring,
 *     enchanting, cooking, first aid): .botcraft makes things from your materials - the trainer recipes up
 *     to its skill, plus any recipe you teach it from a recipe item (.botcraft learn);
 *   - skill starts at about 80% of what the bot's level allows and grows with use like a player's, up to
 *     the level cap (75 / 150 / 225 / 300 / 375 / 450 at levels 1 / 10 / 20 / 35 / 50 / 65).
 *
 * The bot carries its own tools and doesn't need a forge or an anvil. Commands: .botprof, .botcraft
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_PROFESSIONS_H
#define NIKOCRAFT_PROFESSIONS_H

#include "Define.h"

#include <string>
#include <vector>

class ChatHandler;
class Creature;
class Player;

namespace NikoCraftProfessions
{
    void LoadConfig();
    bool Enabled();
    void Load();   // startup: saved professions, learned recipes, the recipe book

    struct Skills
    {
        uint16 gatherSkill = 0, gatherValue = 0;
        uint16 craftSkill = 0, craftValue = 0;
        bool gatherOn = true;
    };
    Skills Get(Creature const* bot);                 // assigns defaults the first time
    uint16 SkillCap(uint8 level);
    bool GainSkill(Creature const* bot, bool gathering, uint32 chance); // true if the skill went up
    char const* SkillName(uint16 skill);

    // commands (bot = the player's own hired bot)
    void ShowProfessions(ChatHandler* handler, Creature* bot);
    void SetProfessions(ChatHandler* handler, Creature* bot, std::string const& gather, std::string const& craft);
    void SetGathering(ChatHandler* handler, Creature* bot, bool on);
    void ListRecipes(ChatHandler* handler, Player* player, Creature* bot, std::string const& search);
    void Craft(ChatHandler* handler, Player* player, Creature* bot, std::string const& what, uint32 count);
    void LearnRecipes(ChatHandler* handler, Player* player, Creature* bot);

    // the addon panel: the known recipes whose product matches search (at most max of them);
    // difficulty 0 orange, 1 yellow, 2 green, 3 grey; canMake = how many the player's bags have the materials for
    struct PanelRecipe
    {
        uint32 spellId = 0;
        uint32 product = 0;
        uint8 difficulty = 0;
        uint32 canMake = 0;
    };
    uint32 PanelRecipes(Player* player, Creature* bot, std::string const& search, uint32 max, std::vector<PanelRecipe>& out); // returns all matches

    // shared by the gathering code
    void GiveToPlayer(Player* player, Creature* bot, uint32 itemId, uint32 count, int32 randomPropertyId = 0);
    std::string ItemLink(uint32 itemId);
}

#endif
