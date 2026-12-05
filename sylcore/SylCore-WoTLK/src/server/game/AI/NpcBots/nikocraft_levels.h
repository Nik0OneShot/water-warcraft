/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The level cap (docs/LEVELS.md in the repack): NikoCraft.Levels.Cap is the highest level a character reaches.
 * Everything up to the cap keeps its level; everything above it is brought down to the cap and rebalanced:
 *
 * - characters: MaxPlayerLevel becomes the cap; characters above it are set to it at startup;
 * - creatures: a creature above the cap becomes the cap (a boss keeps its lead over its expansion's top level, up to
 *   3) with the stats of its new level - the game's classic column of base stats at 60, its own multipliers on top.
 *   Its spells' numbers are scaled by the same step its weapon damage took: a spell only creatures brought down cast
 *   (found in their spell lists, SmartAI, C++ scripts - tools/levels/script_spells.py - and the fights seen before) in
 *   its data, by the middle of their steps, so its tooltip shows it too (the client patch); a shared one (a classic
 *   creature's too, a player's) as it is cast, by its caster's step - the client gets a copy of it (COPY_OFFSET +
 *   spell) with the numbers of the middle step, which the server names on the auras those creatures put on; a spell
 *   without such numbers (a script's damage) as its damage and heals land;
 * - quests, instance doors, the Dungeon Finder, battleground brackets: levels above the cap become the cap;
 * - items: a level requirement above the cap becomes the cap, and the item's stats are scaled so it gives the
 *   share of strength it gave at its own level (the gear of that level against the gear at the cap);
 * - gems, socket bonuses and enchants made for levels above the cap (a gem's item level; the level of the item or
 *   the profession rank that grants an enchant - the lowest of them) are scaled the same way, the buffs, procs and
 *   damage of the spells they cast too. Their new numbers go to nikocraft_enchants.txt for the client patch, which
 *   rewrites the tooltips;
 * - what items above the cap cast - trinkets, potions, flasks, food, equip effects, weapon procs - and their sets'
 *   bonuses: the spells' strength numbers scaled like the items (what items at or below the cap cast stays). The
 *   spells changed go to nikocraft_spells.txt for the client patch (their tooltips);
 * - random-stat greens ("of the Bear"): an item above the cap gets its suffix points scaled like its stats (the client
 *   works its tooltip out from the points the server sends);
 * - trainers: professions, riding and the Death Knight's runes above the cap are taught at the
 *   cap; class spell ranks above it stay out of
 *   reach (they belong to the strength of the levels that are gone);
 * - XP: kills give the XP of classic content (the content above the cap is now level cap content).
 *
 * 0 or the game's own top (80) is the game as it was. Above 80 isn't supported yet.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_LEVELS_H
#define NIKOCRAFT_LEVELS_H

#include "Define.h"
#include <utility>
#include <vector>

class Player;
class Unit;
class SpellInfo;
struct CreatureTemplate;
struct ItemTemplate;

namespace NikoCraftLevels
{
    // reads NikoCraft.Levels.Cap at the first config load (MaxPlayerLevel is set to it; a change takes a restart)
    void LoadConfig();
    // the first config load, before the character cache: characters above the cap are set to it. Returns how many
    uint32 ConvertCharacters();
    // once the game's tables are loaded: instance doors, battleground brackets, trainers, the creatures' spell factors
    void OnStartup();

    bool Enabled();
    // the highest level a character reaches (the game's top while off)
    uint8 Cap();
    // the game's own top level (80)
    uint8 Top();

    // a creature's level (its template's): up to the cap as it is; above it the cap, plus a boss's lead over the top
    // level of its expansion (up to 3)
    uint8 CreatureLevel(uint32 level, uint32 expansion);
    // a level a quest, door or dungeon asks for, or a quest's own level: at most the cap
    uint32 Requirement(uint32 level);
    // the share of strength an item designed for a level keeps at the cap (1 up to the cap)
    float ItemFactor(uint32 designLevel);
    // what a creature's spell's damage and heals are multiplied by as they land: its step for a creature brought down
    // casting a spell without strength numbers (its damage comes from a script); 1 otherwise (a creature that kept its
    // level, anything a player or bot controls, a spell scaled in its data or as it was cast). Notes a creature's spell
    // that wasn't scaled in its data - written at shutdown, scaled in its data (or copied) from the next start
    float SpellFactor(Unit const* caster, SpellInfo const* spellInfo);
    // SpellEffectInfo::CalcValue: a creature brought down casting a spell not scaled in its data - a strength effect's
    // base points (a script's own too) and dice scaled by its step, as the spell's data would be
    void CastValues(Unit const* caster, SpellInfo const* spellInfo, uint8 effIndex, int32& basePoints, int32& dieSides);
    // the client's copies of the shared spells: COPY_OFFSET + the spell (Spell.dbc ends at 80864, spell_dbc at 100102)
    constexpr uint32 COPY_OFFSET = 200000;
    // the spell an aura is shown as (Aura keeps it): its copy when a creature brought down put it on
    uint32 ClientSpellId(uint32 spellId, Unit const* caster);
    // a spell the client names (cancelling an aura): the spell itself for a copy
    uint32 ServerSpellId(uint32 clientSpellId);
    // a shared spell's copy (0: none) - the self test
    // a spell scaled in its data (an item's, an enchant's, a creature's)
    // the step a creature (template) was brought down by (1: it kept its level)
    float CreatureFactor(uint32 entry);
    // a creature's spell seen as it landed, not scaled in its data
    bool Seen(uint32 spellId);
    // shutdown: the spells seen to nikocraft_creature_spells.txt
    void OnShutdown();
    // a character's login or new level: at the cap its XP is off (PLAYER_FLAGS_NO_XP_GAIN), so the client takes the XP
    // bar away as at its own top level (80) - the reputation bar in its place. Below the cap (a cap raised later) the
    // flag goes again, if the cap set it
    void OnPlayerLevel(Player* player);
    // the XP bar taken away by the cap - the self test
    // a spell whose damage comes from the caster's weapon (already scaled with the creature's stats)
    bool WeaponBased(SpellInfo const* spellInfo);
    // a spell scaled as it is cast (strength numbers), by a share of health, or with the caster's weapon - the challenge
    // (scale to you, Mythic+) scales the rest as it lands
    bool CastScaled(SpellInfo const* spellInfo);

    // load hooks
    void OnCreatureTemplates(std::vector<CreatureTemplate*> const& templates);  // DatabaseScript
    void OnItemTemplate(ItemTemplate& item);                                       // ObjectMgr::LoadItemTemplates
    // a random-suffix item's stat points (RandPropPoints by its item level, quality and slot): scaled like the item's
    // stats when it was brought down to the cap (GenerateEnchSuffixFactor)
    uint32 SuffixPoints(ItemTemplate const* item, uint32 points);
    // a roaming bot's level (NPCBots wanderers choose theirs from the world's stock levels)
    uint8 BotLevel(uint8 level);
    // a roaming bots' travel spot's levels (NPCBots wander nodes): above the cap at the cap, as the creatures there -
    // never below 60 (Death Knight and hero class bots start at 55 and 60)
    std::pair<uint8, uint8> NodeLevels(uint8 minLevel, uint8 maxLevel);
    // a level bracket (tens) bots are made for: above the cap's the cap's (no spot is above it)
    uint8 NodeBracket(uint8 bracket);

    // the level an enchant was made for (0: nothing above the cap grants it) - the self test
    // the level a profession's recipe belongs to, from its skill rank (300: 60, 375: 70, 450: 80)
    uint32 SkillDesign(uint32 skillRank);
}

#endif
