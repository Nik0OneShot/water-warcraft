/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The level cap - see nikocraft_levels.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_levels.h"
#include "nikocraft_challenge.h"
#include "Config.h"
#include "Creature.h"
#include "CreatureData.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "World.h"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>

// the battleground brackets (DBCStores.cpp keeps them out of its header: GetBattlegroundBracketByLevel reads them)
extern DBCStorage<PvPDifficultyEntry> sPvPDifficultyStore;

namespace
{
    std::atomic<uint32> s_cap{ 0 };     // 0: off
    std::atomic<uint32> s_top{ 80 };    // the game's own top level (MaxPlayerLevel as configured)

    // creatures brought down to the cap (by template entry): where they were and where they are
    struct Lowered
    {
        uint8 fromLevel = 0;
        uint8 toLevel = 0;
        uint8 fromExpansion = 0;
        uint8 toExpansion = 0;
        uint8 unitClass = 1;
    };
    std::unordered_map<uint32, Lowered> s_lowered;
    // what their spells' damage and heals are multiplied by
    std::unordered_map<uint32, float> s_factor;
    std::shared_mutex s_lock;

    // items brought down: the level they needed (their design level once their requirement became the cap)
    std::unordered_map<uint32, uint32> s_itemRequired;
    // enchants scaled, and the level each was made for
    std::unordered_map<uint32, uint32> s_enchantDesign;

    // every spell scaled in its data (items, enchants, creatures): the runtime factor leaves them alone
    std::unordered_set<uint32> s_scaledSpells;
    // creature spells seen as they landed, not scaled in their data: spell -> the creature (template) that cast it.
    // Those read from the file at startup, and the new ones
    std::unordered_map<uint32, uint32> s_seen;
    std::shared_mutex s_seenLock;
    constexpr char const* SEEN_FILE = "nikocraft_creature_spells.txt";
    constexpr char const* SCRIPT_SPELLS_FILE = "nikocraft_script_spells.txt";

    // the top level of a creature's expansion: a boss's lead is counted from it
    uint32 ExpansionTop(uint32 expansion)
    {
        return expansion == 0 ? 60 : (expansion == 1 ? 70 : 80);
    }

    // the column of base stats a level is read from: the game's classic column up to 63 (a classic boss), its Burning
    // Crusade one up to 73 (the Wrath column has no health for levels 60 - 67)
    uint8 StatsExpansion(uint32 level, uint32 expansion)
    {
        if (level <= 63)
            return 0;
        if (level <= 73)
            return uint8(std::min<uint32>(expansion, 1));
        return uint8(std::min<uint32>(expansion, 2));
    }

    // how far a boss stands above the top level of its content (a level 83 raid boss: 3). The template's expansion
    // names the column of base stats, not always the content (a level 80 creature on the Burning Crusade column), so
    // a lead of more than 3 over it isn't a boss's: then only levels above 80 count
    uint32 BossLead(uint32 level, uint32 expansion)
    {
        uint32 const top = ExpansionTop(expansion);
        if (level > top && level - top <= 3)
            return level - top;
        return level > 80 ? std::min<uint32>(3, level - 80) : 0;
    }

    // the item level of the gear a level is played in (a dungeon blue): the yardstick for how strong an item of a level is
    float GearOf(float level)
    {
        if (level <= 60.f)
            return level + 6.f;
        if (level <= 70.f)
            return 66.f + (level - 60.f) * 4.9f;   // 115 at 70
        return 115.f + (level - 70.f) * 7.2f;      // 187 at 80
    }

    // professions, secondary skills, riding and Runeforging's runes (Rune of the Fallen Crusader was 70): what a
    // trainer teaches above the cap that isn't a class spell's rank - taught at the cap
    bool TaughtAtTheCap(uint32 spellId)
    {
        SkillLineAbilityMapBounds const bounds = sSpellMgr->GetSkillLineAbilityMapBounds(spellId);
        for (auto itr = bounds.first; itr != bounds.second; ++itr)
        {
            if (itr->second->SkillLine == SKILL_RIDING || itr->second->SkillLine == SKILL_RUNEFORGING)
                return true;
            if (SkillLineEntry const* line = sSkillLineStore.LookupEntry(itr->second->SkillLine))
                if (line->categoryId == SKILL_CATEGORY_PROFESSION || line->categoryId == SKILL_CATEGORY_SECONDARY)
                    return true;
        }
        return false;
    }

    // stat values of an item, scaled: never to 0 when there was something
    int32 Scaled(int32 value, float factor)
    {
        if (!value)
            return 0;
        int32 const scaled = int32(std::lround(float(value) * factor));
        if (scaled == 0)
            return value > 0 ? 1 : -1;
        return scaled;
    }

    // the enchants a spell puts on an item
    template <typename Fn>
    void EnchantsOf(SpellInfo const* spell, Fn&& fn)
    {
        if (!spell)
            return;
        for (SpellEffectInfo const& effect : spell->Effects)
            if ((effect.Effect == SPELL_EFFECT_ENCHANT_ITEM || effect.Effect == SPELL_EFFECT_ENCHANT_ITEM_TEMPORARY ||
                effect.Effect == SPELL_EFFECT_ENCHANT_ITEM_PRISMATIC) && effect.MiscValue > 0)
                fn(uint32(effect.MiscValue));
    }

    // the auras and effects whose numbers are strength: stats, ratings, attack and spell power, health, mana, damage,
    // heals, shields. A power aura or effect counts for mana only (rage, energy and runic power don't grow with levels)
    bool StrengthAura(SpellEffectInfo const& effect)
    {
        switch (effect.ApplyAuraName)
        {
            case SPELL_AURA_MOD_STAT:
            case SPELL_AURA_MOD_ATTACK_POWER:
            case SPELL_AURA_MOD_RANGED_ATTACK_POWER:
            case SPELL_AURA_MOD_RATING:
            case SPELL_AURA_MOD_DAMAGE_DONE:
            case SPELL_AURA_MOD_HEALING_DONE:
            case SPELL_AURA_MOD_RESISTANCE:
            case SPELL_AURA_MOD_RESISTANCE_EXCLUSIVE:
            case SPELL_AURA_MOD_INCREASE_HEALTH:
            case SPELL_AURA_MOD_INCREASE_HEALTH_2:
            case SPELL_AURA_MOD_TARGET_RESISTANCE:
            case SPELL_AURA_MOD_SHIELD_BLOCKVALUE:
            case SPELL_AURA_MOD_MELEE_ATTACK_POWER_VERSUS:
            case SPELL_AURA_MOD_RANGED_ATTACK_POWER_VERSUS:
            case SPELL_AURA_MOD_FLAT_SPELL_DAMAGE_VERSUS:
            case SPELL_AURA_MOD_DAMAGE_DONE_CREATURE:
            case SPELL_AURA_MOD_DAMAGE_TAKEN:
            case SPELL_AURA_MOD_HEALING:
            case SPELL_AURA_SCHOOL_ABSORB:
            case SPELL_AURA_DAMAGE_SHIELD:
            case SPELL_AURA_PERIODIC_DAMAGE:
            case SPELL_AURA_PERIODIC_HEAL:
            case SPELL_AURA_PROC_TRIGGER_SPELL_WITH_VALUE:
            case SPELL_AURA_PERIODIC_LEECH:
            case SPELL_AURA_PERIODIC_HEALTH_FUNNEL:
            case SPELL_AURA_MANA_SHIELD:
            case SPELL_AURA_MOD_REGEN:
            case SPELL_AURA_MOD_BASE_RESISTANCE:
                return true;
            case SPELL_AURA_MOD_POWER_REGEN:
            case SPELL_AURA_MOD_INCREASE_ENERGY:
            case SPELL_AURA_PERIODIC_ENERGIZE:
            case SPELL_AURA_PERIODIC_MANA_LEECH:
            case SPELL_AURA_POWER_BURN:
                return effect.MiscValue == POWER_MANA;
            default:
                return false;
        }
    }

    bool StrengthEffect(SpellEffectInfo const& effect)
    {
        switch (effect.Effect)
        {
            case SPELL_EFFECT_SCHOOL_DAMAGE:
            case SPELL_EFFECT_HEAL:
            case SPELL_EFFECT_HEALTH_LEECH:
            case SPELL_EFFECT_WEAPON_DAMAGE:
            case SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL:
            case SPELL_EFFECT_NORMALIZED_WEAPON_DMG:
                return true;
            case SPELL_EFFECT_ENERGIZE:
            case SPELL_EFFECT_POWER_BURN:
            case SPELL_EFFECT_POWER_DRAIN:
                return effect.MiscValue == POWER_MANA;
            default:
                return false;
        }
    }

    bool Strength(SpellEffectInfo const& effect)
    {
        return effect.IsAura() ? StrengthAura(effect) : StrengthEffect(effect);
    }

    // a spell with strength numbers (scaled in its data, or as it is cast)
    bool StrengthNumbers(SpellInfo const* spell)
    {
        return spell && std::any_of(std::begin(spell->Effects), std::end(spell->Effects),
            [](SpellEffectInfo const& effect) { return effect.Effect && Strength(effect); });
    }

    // a spell that heals or hurts by a share of health (the healed creature's own, which came down with it; a target's)
    bool HealthShares(SpellInfo const* spell)
    {
        return spell && std::any_of(std::begin(spell->Effects), std::end(spell->Effects), [](SpellEffectInfo const& effect) {
            return effect.Effect == SPELL_EFFECT_HEAL_PCT || effect.Effect == SPELL_EFFECT_HEAL_MAX_HEALTH ||
                (effect.IsAura() && (effect.ApplyAuraName == SPELL_AURA_PERIODIC_DAMAGE_PERCENT || effect.ApplyAuraName == SPELL_AURA_OBS_MOD_HEALTH));
        });
    }

    // an effect's numbers scaled: the value rolled is BasePoints + 1 .. DieSides (BasePoints itself without dice) - its
    // lowest is scaled, the dice with it
    void ScaledRoll(int32 basePoints, int32 dieSides, float factor, int32& newBase, int32& newDice)
    {
        int32 const roll = dieSides > 0 ? 1 : 0;
        newBase = Scaled(basePoints + roll, factor) - roll;
        newDice = dieSides > 1 ? std::max(1, int32(std::lround(float(dieSides) * factor))) : dieSides;
    }

    // the step a unit's spells are scaled by: a creature brought down, or a summon of one (a totem, a guardian) - not
    // anything a player or bot controls (1). `entry`: the creature whose step it is
    float CasterStep(Unit const* caster, uint32* entry = nullptr)
    {
        Creature const* creature = caster ? caster->ToCreature() : nullptr;
        if (!creature || creature->IsControlledByPlayer() || creature->IsNPCBotOrPet())
            return 1.f;
        uint32 const own = creature->GetCreatureTemplate()->Entry;
        std::shared_lock lock(s_lock);
        auto it = s_factor.find(own);
        if (it != s_factor.end())
        {
            if (entry)
                *entry = own;
            return it->second;
        }
        if (Unit const* owner = creature->GetOwner())
            if (Creature const* summoner = owner->ToCreature())
                if (!summoner->IsControlledByPlayer())
                {
                    it = s_factor.find(summoner->GetCreatureTemplate()->Entry);
                    if (it != s_factor.end())
                    {
                        if (entry)
                            *entry = summoner->GetCreatureTemplate()->Entry;
                        return it->second;
                    }
                }
        return 1.f;
    }

    // procs whose buff the game picks in code (Unit::HandleProcTriggerSpell / HandleDummyAuraProc), not in the
    // spell's data: the proc aura's spell -> the buffs it can give. tools/levels/script_spells.py finds these (and
    // the rest) in the source now; kept for a server without its list
    std::multimap<uint32, uint32> const SCRIPTED_PROCS = {
        { 57345, 60229 }, { 57345, 60233 }, { 57345, 60234 }, { 57345, 60235 },                     // Darkmoon Card: Greatness
        { 71519, 71484 }, { 71519, 71485 }, { 71519, 71486 }, { 71519, 71491 }, { 71519, 71492 },   // Deathbringer's Will
        { 71562, 71556 }, { 71562, 71558 }, { 71562, 71559 }, { 71562, 71560 }, { 71562, 71561 },   // ... heroic
        { 67702, 67703 }, { 67702, 67708 }, { 67771, 67772 }, { 67771, 67773 },                     // Death's Choice / Verdict
    };

    // the spells the C++ casts for a spell (tools/levels/script_spells.py read the source at deploy): Unit.cpp's proc
    // handlers by spell, the spell scripts by name (bound to spells in spell_script_names). With spell_linked_spell,
    // followed from the spells of items and enchants (s_followCode) like the triggers in their data
    constexpr char const* PROC_SPELLS_FILE = "nikocraft_proc_spells.txt";
    std::unordered_map<uint32, std::vector<uint32>> s_procCasts;
    std::unordered_map<std::string, std::vector<uint32>> s_scriptCasts;
    bool s_followCode = false;
    std::set<uint32> s_viaCode;   // the spells reached that way

    void LoadCodeCasts()
    {
        std::string line;
        std::ifstream procs(PROC_SPELLS_FILE);
        while (std::getline(procs, line))
        {
            uint32 spellId = 0, cast = 0;
            if (!line.empty() && line[0] != '#' && std::sscanf(line.c_str(), "%u\t%u", &spellId, &cast) == 2)
                s_procCasts[spellId].push_back(cast);
        }
        std::ifstream scripts(SCRIPT_SPELLS_FILE);
        while (std::getline(scripts, line))
        {
            size_t const tab = line.find('\t');
            if (line.empty() || line[0] == '#' || tab == std::string::npos)
                continue;
            if (uint32 const cast = uint32(std::strtoul(line.c_str() + tab + 1, nullptr, 10)))
                s_scriptCasts[line.substr(0, tab)].push_back(cast);
        }
    }

    // a class or profession spell, or a talent: a player's own, never scaled for an item
    bool PlayerSpell(uint32 spellId)
    {
        SkillLineAbilityMapBounds const bounds = sSpellMgr->GetSkillLineAbilityMapBounds(spellId);
        return bounds.first != bounds.second || GetTalentSpellPos(spellId);
    }

    // the spells the C++ casts for a spell, and those spell_linked_spell links to it (on cast, hit, aura)
    std::vector<uint32> CodeCasts(uint32 spellId)
    {
        std::vector<uint32> casts;
        auto const procs = s_procCasts.find(spellId);
        if (procs != s_procCasts.end())
            casts = procs->second;
        SpellScriptsBounds const bounds = sObjectMgr->GetSpellScriptsBounds(spellId);
        for (auto it = bounds.first; it != bounds.second; ++it)
        {
            auto const script = s_scriptCasts.find(sObjectMgr->GetScriptName(it->second));
            if (script != s_scriptCasts.end())
                casts.insert(casts.end(), script->second.begin(), script->second.end());
        }
        for (int32 link : { int32(spellId), int32(spellId) + SPELL_LINK_HIT, int32(spellId) + SPELL_LINK_AURA })
            if (std::vector<int32> const* linked = sSpellMgr->GetSpellLinked(link))
                for (int32 id : *linked)
                    if (id > 0)
                        casts.push_back(uint32(id));
        casts.erase(std::remove_if(casts.begin(), casts.end(), [spellId](uint32 id) { return id == spellId || PlayerSpell(id); }), casts.end());
        return casts;
    }

    // spell -> effect -> base points, dice
    using SpellChanges = std::map<uint32, std::map<uint8, std::pair<int32, int32>>>;
    // the spells scaled in their data, effect by effect (the client patch gets them: tooltips)
    SpellChanges s_spellChanges;
    // the shared spells creatures brought down cast (a classic creature's too, a player's): their data stays and their
    // numbers are scaled as they are cast, by the caster's step. The client gets a copy of each (COPY_OFFSET + spell)
    // with the numbers of the middle step of those creatures: the tooltip of an aura one of them put on
    SpellChanges s_copyChanges;
    std::unordered_set<uint32> s_copies;
    constexpr char const* COPIES_FILE = "nikocraft_spell_copies.txt";
    constexpr char const* CLIENT_LEVELS_FILE = "nikocraft_client_levels.txt";

    // a spell an enchant or item casts (a proc, a buff, an equip aura, a potion) and the spells it triggers: its
    // strength numbers scaled. `done` holds the spells already handled - and those that must stay (what items at or
    // below the cap cast). old -> new values go to `values` (an enchant's tooltip text). The new numbers go to
    // `changes`; `apply`: into the spell's data too (else only worked out - a copy's: a spell scaled in its data gets
    // none, only the spells it triggers may)
    void ScaleSpell(uint32 spellId, float factor, std::set<uint32>& done, std::map<int32, int32>& values, uint32 depth = 0,
        SpellChanges& changes = s_spellChanges, bool apply = true)
    {
        if (!spellId || depth > 3 || !done.insert(spellId).second)
            return;
        SpellInfo* spell = const_cast<SpellInfo*>(sSpellMgr->GetSpellInfo(spellId));
        if (!spell)
            return;
        bool const scale = apply || !s_spellChanges.count(spellId);
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            SpellEffectInfo& effect = spell->Effects[i];
            if (!effect.Effect)
                continue;
            if (scale && Strength(effect))
            {
                int32 const roll = effect.DieSides > 0 ? 1 : 0;
                int32 const before = effect.BasePoints + roll;
                int32 base = 0, dice = 0;
                ScaledRoll(effect.BasePoints, effect.DieSides, factor, base, dice);
                if (apply)
                {
                    effect.BasePoints = base;
                    effect.DieSides = dice;
                }
                if (before > 0 && dice <= 1)
                    values[before] = base + roll;
                if (before != 0)
                    changes[spellId][i] = { base, dice };
            }
            bool const aura = effect.IsAura();
            if (effect.TriggerSpell && (effect.Effect == SPELL_EFFECT_TRIGGER_SPELL ||
                (aura && (effect.ApplyAuraName == SPELL_AURA_PROC_TRIGGER_SPELL || effect.ApplyAuraName == SPELL_AURA_PROC_TRIGGER_SPELL_WITH_VALUE ||
                effect.ApplyAuraName == SPELL_AURA_PERIODIC_TRIGGER_SPELL))))
                ScaleSpell(effect.TriggerSpell, factor, done, values, depth + 1, changes, apply);
        }
        auto const scripted = SCRIPTED_PROCS.equal_range(spellId);
        for (auto it = scripted.first; it != scripted.second; ++it)
            ScaleSpell(it->second, factor, done, values, depth + 1, changes, apply);
        if (s_followCode)
            for (uint32 cast : CodeCasts(spellId))
            {
                s_viaCode.insert(cast);
                ScaleSpell(cast, factor, done, values, depth + 1, changes, apply);
            }
    }

    // the level an item was made for: a gem's item level (its era); a consumable's item level when that is higher than
    // the level it needs (Runic Healing Potion: 70 / 80; Jillian's Savior Sauce, the same heal: 55 / 65 - classic potions
    // stay at or below 60); else the level it needed (before the cap), else its item level (an enchanting scroll: 61
    // Crusader, 75 Mongoose, 79 Berserking). 0: the game's QA test items (item level 1: "QAEnchant Weapon Mongoose")
    uint32 ItemDesign(uint32 entry, ItemTemplate const& item)
    {
        if (item.ItemLevel <= 1 && !item.RequiredLevel)
            return 0;
        auto const lowered = s_itemRequired.find(entry);
        uint32 const required = lowered != s_itemRequired.end() ? lowered->second : item.RequiredLevel;
        if (item.Class == ITEM_CLASS_GEM)
            return item.ItemLevel;
        if (item.Class == ITEM_CLASS_CONSUMABLE)
            return std::max(required, item.ItemLevel);
        return required ? required : item.ItemLevel;
    }

    // the item spells that count: used, worn, struck with (not learned, not a soulstone)
    bool CastByItem(_Spell const& spell)
    {
        return spell.SpellId > 0 && (spell.SpellTrigger == ITEM_SPELLTRIGGER_ON_USE || spell.SpellTrigger == ITEM_SPELLTRIGGER_ON_EQUIP ||
            spell.SpellTrigger == ITEM_SPELLTRIGGER_CHANCE_ON_HIT || spell.SpellTrigger == ITEM_SPELLTRIGGER_ON_NO_DELAY_USE);
    }

    // what items at or below the cap cast stays as it is: their spells start out "done"
    std::set<uint32> KeptSpells(uint32 cap)
    {
        std::set<uint32> kept;
        for (auto const& [entry, item] : *sObjectMgr->GetItemTemplateStore())
        {
            uint32 const level = ItemDesign(entry, item);
            if (!level || level > cap)
                continue;
            for (_Spell const& spell : item.Spells)
                if (CastByItem(spell))
                    kept.insert(uint32(spell.SpellId));
        }
        return kept;
    }

    // the spells items made for levels above the cap cast - trinkets, potions, flasks, food, equip effects, weapon
    // procs - and their sets' bonuses: scaled like the items. Returns how many items had something scaled
    uint32 ScaleItemSpells(uint32 cap, std::set<uint32>& done)
    {
        std::map<int32, int32> unused;
        std::unordered_map<uint32, uint32> designs;
        // each spell items above the cap cast, at the highest level among them (one spell, one factor - whichever item
        // came first would otherwise decide)
        std::map<uint32, uint32> spellLevels;
        for (auto const& [entry, item] : *sObjectMgr->GetItemTemplateStore())
        {
            uint32 const level = ItemDesign(entry, item);
            if (!level)
                continue;
            designs[entry] = level;
            if (level <= cap)
                continue;
            for (_Spell const& spell : item.Spells)
            {
                if (!CastByItem(spell))
                    continue;
                SpellInfo const* info = sSpellMgr->GetSpellInfo(uint32(spell.SpellId));
                bool enchants = false;
                EnchantsOf(info, [&enchants](uint32) { enchants = true; });
                if (info && !enchants)  // an enchant's own spell: done with the enchants
                {
                    uint32& highest = spellLevels[uint32(spell.SpellId)];
                    highest = std::max(highest, level);
                }
            }
        }
        for (auto const& [spellId, level] : spellLevels)
            ScaleSpell(spellId, NikoCraftLevels::ItemFactor(level), done, unused);
        uint32 items = 0;
        for (auto const& [entry, item] : *sObjectMgr->GetItemTemplateStore())
            if (designs.count(entry) && designs[entry] > cap)
                for (_Spell const& spell : item.Spells)
                    if (CastByItem(spell) && s_spellChanges.count(uint32(spell.SpellId)))
                    {
                        ++items;
                        break;
                    }
        // a set: the level of its lowest item
        for (ItemSetEntry const* set : sItemSetStore)
        {
            uint32 level = 0;
            for (uint32 itemId : set->itemId)
            {
                auto const it = itemId ? designs.find(itemId) : designs.end();
                if (it != designs.end())
                    level = level ? std::min(level, it->second) : it->second;
            }
            if (level <= cap)
                continue;
            for (uint32 spellId : set->spells)
                ScaleSpell(spellId, NikoCraftLevels::ItemFactor(level), done, unused);
        }
        return items;
    }

    // a spell and its versions for the other instance difficulties (25-player, heroic: cast in its place)
    std::vector<uint32> Versions(uint32 spellId)
    {
        std::vector<uint32> versions{ spellId };
        if (uint32 const difficulty = sSpellMgr->GetSpellDifficultyId(spellId))
            if (SpellDifficultyEntry const* entry = sSpellDifficultyStore.LookupEntry(difficulty))
                for (int32 id : entry->SpellID)
                    if (id > 0 && uint32(id) != spellId)
                        versions.push_back(uint32(id));
        return versions;
    }

    // the spells creatures cast - their spell lists, their SmartAI, their C++ scripts (tools/levels/script_spells.py
    // wrote which), the ones seen in fights before - each with the steps of the creatures that cast it (1: one that kept
    // its level). A spell only creatures brought down cast is scaled in its data by the middle of their steps; any
    // other (a classic creature's too, a player's) keeps its data, is scaled as it is cast, and gets a copy for the
    // client (the middle step of the creatures brought down that cast it). Returns how many were scaled in their data
    uint32 ScaleCreatureSpells(std::set<uint32>& done)
    {
        // what players cast (class and profession spells, talents) stays: a creature casting one is scaled as it lands
        for (SkillLineAbilityEntry const* ability : sSkillLineAbilityStore)
            done.insert(ability->Spell);
        for (TalentEntry const* talent : sTalentStore)
            for (uint32 rank : talent->RankID)
                if (rank)
                    done.insert(rank);

        std::map<uint32, std::vector<float>> users;   // in order: one result whatever the tables' order
        auto const add = [&users](uint32 spellId, uint32 entry) {
            if (!spellId || !entry || !sObjectMgr->GetCreatureTemplate(entry) || !sSpellMgr->GetSpellInfo(spellId))
                return;
            float const factor = NikoCraftLevels::CreatureFactor(entry);
            for (uint32 version : Versions(spellId))
                users[version].push_back(factor);
        };
        // their spell lists, and the scripts by name
        std::unordered_map<std::string, std::vector<uint32>> byScript;
        for (auto const& [entry, info] : *sObjectMgr->GetCreatureTemplates())
        {
            for (uint32 spellId : info.spells)
                add(spellId, entry);
            if (info.ScriptID)
            {
                std::string const& name = sObjectMgr->GetScriptName(info.ScriptID);
                if (!name.empty())
                    byScript[name].push_back(entry);
            }
        }
        // SmartAI: cast, cast on self, cross cast, cast on the invoker (by entry, or by spawn)
        if (QueryResult result = WorldDatabase.Query("SELECT entryorguid, action_param1 FROM smart_scripts WHERE source_type = 0 AND action_type IN (11, 85, 86, 134)"))
        {
            do
            {
                Field* fields = result->Fetch();
                int32 const entryOrGuid = fields[0].Get<int32>();
                uint32 entry = entryOrGuid > 0 ? uint32(entryOrGuid) : 0;
                if (entryOrGuid < 0)
                    if (CreatureData const* spawn = sObjectMgr->GetCreatureData(uint32(-entryOrGuid)))
                        entry = spawn->id1;
                add(fields[1].Get<uint32>(), entry);
            } while (result->NextRow());
        }
        // C++ scripts
        std::ifstream scripts(SCRIPT_SPELLS_FILE);
        std::string line;
        while (std::getline(scripts, line))
        {
            if (line.empty() || line[0] == '#')
                continue;
            size_t const tab = line.find('\t');
            if (tab == std::string::npos)
                continue;
            auto const it = byScript.find(line.substr(0, tab));
            if (it != byScript.end())
                for (uint32 entry : it->second)
                    add(uint32(std::strtoul(line.c_str() + tab + 1, nullptr, 10)), entry);
        }
        // the fights seen before
        std::ifstream seen(SEEN_FILE);
        while (std::getline(seen, line))
        {
            if (line.empty() || line[0] == '#')
                continue;
            uint32 spellId = 0, entry = 0;
            if (std::sscanf(line.c_str(), "%u\t%u", &spellId, &entry) == 2)
            {
                add(spellId, entry);
                std::unique_lock lock(s_seenLock);
                s_seen.emplace(spellId, entry);
            }
        }

        // a spell a creature that kept its level casts too keeps its data - where a spell scaled in its data triggers
        // it as well
        for (auto const& [spellId, factors] : users)
            if (std::any_of(factors.begin(), factors.end(), [](float f) { return f >= 1.f; }))
                done.insert(spellId);

        uint32 scaled = 0;
        std::map<int32, int32> unused;
        for (auto& [spellId, factors] : users)
        {
            if (done.count(spellId))
                continue;
            std::sort(factors.begin(), factors.end());
            size_t const before = s_spellChanges.size();
            ScaleSpell(spellId, factors[factors.size() / 2], done, unused);
            if (s_spellChanges.size() != before)
                ++scaled;
        }

        // the shared ones creatures brought down cast: a copy for the client, by the middle of their steps - and the
        // shared spells they trigger, or a spell scaled in its data triggers
        std::set<uint32> copied;
        for (auto const& [spellId, factors] : users)
        {
            std::vector<float> lowered;
            std::copy_if(factors.begin(), factors.end(), std::back_inserter(lowered), [](float f) { return f < 1.f; });
            if (lowered.empty())
                continue;
            std::sort(lowered.begin(), lowered.end());
            ScaleSpell(spellId, lowered[lowered.size() / 2], copied, unused, 0, s_copyChanges, false);
        }
        return scaled;
    }

    // the client's own level displays, for the client patch: the cap (its XP bar stops there - the client's own table
    // says 80); the Dungeon Finder's levels above the cap at the cap, as LFGMgr has them (and its recommended ones);
    // the battleground brackets OnStartup moved (by their ids); the achievements for reaching a level above the cap
    // out of the achievement window (a category that doesn't exist). table, id, field, value
    void WriteClientLevels(uint32 cap, std::vector<std::pair<uint32, uint32>> const& brackets)
    {
        std::ofstream out(CLIENT_LEVELS_FILE, std::ios::trunc);
        out << "# NikoCraft level cap " << cap << ": the client's own level displays (the server writes this at startup;\n"
            << "# tools/client-patch/build.py puts them in the client's tables). cap; table, id, field, value\n"
            << "cap\t" << cap << '\n';
        if (!cap)
            return;
        for (LFGDungeonEntry const* dungeon : sLFGDungeonStore)
        {
            uint32 const levels[] = { dungeon->MinLevel, dungeon->MaxLevel, dungeon->TargetLevel, dungeon->TargetLevelMin, dungeon->TargetLevelMax };
            for (uint32 i = 0; i < 5; ++i)
                if (levels[i] > cap)
                    out << "LFGDungeons.dbc\t" << dungeon->ID << '\t' << 18 + i << '\t' << cap << '\n';
        }
        for (auto const& [id, minLevel] : brackets)
            out << "PvpDifficulty.dbc\t" << id << "\t3\t" << minLevel << '\n';
        std::set<uint32> hidden;
        for (AchievementCriteriaEntry const* criteria : sAchievementCriteriaStore)
            if (criteria->requiredType == ACHIEVEMENT_CRITERIA_TYPE_REACH_LEVEL && criteria->reach_level.level > cap)
                hidden.insert(criteria->referredAchievement);
        for (uint32 achievement : hidden)
            if (sAchievementStore.LookupEntry(achievement))
                out << "Achievement.dbc\t" << achievement << "\t38\t0\n";
    }

    // the spells scaled, for the client patch (their tooltips): spell, effect, base points, dice. And the copies of
    // the shared spells: copy, spell, effect, base points, dice
    void WriteSpells(uint32 cap)
    {
        std::ofstream out("nikocraft_spells.txt", std::ios::trunc);
        out << "# NikoCraft level cap " << cap << ": spells scaled for it (the server writes this at startup;\n"
            << "# tools/client-patch/build.py puts them in the client's Spell.dbc). spell, effect, base points, dice\n";
        for (auto const& [spell, effects] : s_spellChanges)
            for (auto const& [effect, values] : effects)
                out << spell << '\t' << uint32(effect) << '\t' << values.first << '\t' << values.second << '\n';

        std::ofstream copies(COPIES_FILE, std::ios::trunc);
        copies << "# NikoCraft level cap " << cap << ": copies of the shared spells creatures brought down cast, with the numbers\n"
            << "# of their middle step - the tooltips of their auras (the server writes this at startup; tools/client-patch/\n"
            << "# build.py adds them to the client's Spell.dbc). copy, spell, effect, base points, dice\n";
        for (auto const& [spell, effects] : s_copyChanges)
            for (auto const& [effect, values] : effects)
                copies << NikoCraftLevels::COPY_OFFSET + spell << '\t' << spell << '\t' << uint32(effect) << '\t' << values.first
                    << '\t' << values.second << '\n';
    }

    // an enchant's tooltip text with its old numbers swapped for the new ones (whole numbers only)
    std::string Retext(std::string const& text, std::map<int32, int32> const& values)
    {
        std::string out;
        for (size_t i = 0; i < text.size();)
        {
            if (std::isdigit(static_cast<unsigned char>(text[i])) && (i == 0 || !std::isdigit(static_cast<unsigned char>(text[i - 1]))))
            {
                size_t j = i;
                while (j < text.size() && std::isdigit(static_cast<unsigned char>(text[j])))
                    ++j;
                // a decimal (1.5) or a percentage stays as it is
                bool const fraction = (j < text.size() && text[j] == '.') || (i > 0 && text[i - 1] == '.');
                bool const percent = j < text.size() && text[j] == '%';
                int32 const value = std::atoi(text.substr(i, j - i).c_str());
                auto const it = values.find(value);
                out += (it != values.end() && !fraction && !percent) ? std::to_string(it->second) : text.substr(i, j - i);
                i = j;
                continue;
            }
            out += text[i++];
        }
        for (char& c : out)
            if (c == '\t' || c == '\n' || c == '\r')
                c = ' ';
        return out;
    }

    // gems, socket bonuses and enchants made for levels above the cap: scaled like the items, and written out for the
    // client patch (tools/client-patch/build.py rewrites the tooltips from it)
    void ScaleEnchants(uint32 cap, std::set<uint32>& spells, uint32& enchantsScaled)
    {
        // every source of an enchant, with the level it was made for: the lowest wins (an enchant classic content
        // grants too stays as it is)
        std::unordered_map<uint32, uint32> design;
        std::set<SpellInfo*> enchanters;
        auto note = [&design](uint32 enchant, uint32 level) {
            if (!enchant || !level)
                return;
            auto const [it, inserted] = design.emplace(enchant, level);
            if (!inserted)
                it->second = std::min(it->second, level);
        };

        for (auto const& [entry, item] : *sObjectMgr->GetItemTemplateStore())
        {
            uint32 const level = ItemDesign(entry, item);
            if (!level)
                continue;
            if (item.GemProperties)
                if (GemPropertiesEntry const* gem = sGemPropertiesStore.LookupEntry(item.GemProperties))
                    note(gem->spellitemenchantement, level);
            note(item.socketBonus, level);
            for (_Spell const& spell : item.Spells)
                if (spell.SpellId > 0)
                    if (SpellInfo const* info = sSpellMgr->GetSpellInfo(uint32(spell.SpellId)))
                        EnchantsOf(info, [&](uint32 enchant) {
                            note(enchant, level);
                            enchanters.insert(const_cast<SpellInfo*>(info));
                        });
        }

        // profession recipes (enchanting, tinkers, embroideries, linings, inscriptions, chains, buckles): their rank
        for (SkillLineAbilityEntry const* ability : sSkillLineAbilityStore)
        {
            SkillLineEntry const* line = sSkillLineStore.LookupEntry(ability->SkillLine);
            if (!line || (line->categoryId != SKILL_CATEGORY_PROFESSION && line->categoryId != SKILL_CATEGORY_SECONDARY))
                continue;
            SpellInfo const* info = sSpellMgr->GetSpellInfo(ability->Spell);
            // the rank it is learned at: just below where it turns yellow
            uint32 const rank = ability->TrivialSkillLineRankLow > 10 ? ability->TrivialSkillLineRankLow - 10 : 0;
            EnchantsOf(info, [&](uint32 enchant) {
                note(enchant, NikoCraftLevels::SkillDesign(rank));
                enchanters.insert(const_cast<SpellInfo*>(info));
            });
        }

        // what puts an enchant on an item can't ask more of the item than the cap
        for (SpellInfo* info : enchanters)
            if (info->BaseLevel > cap)
                info->BaseLevel = cap;

        std::ofstream out("nikocraft_enchants.txt", std::ios::trunc);
        out << "# NikoCraft level cap " << cap << ": enchants scaled for it (the server writes this at startup;\n"
            << "# tools/client-patch/build.py puts them in the client's SpellItemEnchantment.dbc). id, amounts, tooltip\n";
        for (auto const& [id, level] : design)
        {
            if (level <= cap)
                continue;
            SpellItemEnchantmentEntry* enchant = const_cast<SpellItemEnchantmentEntry*>(sSpellItemEnchantmentStore.LookupEntry(id));
            if (!enchant)
                continue;
            float const factor = NikoCraftLevels::ItemFactor(level);
            std::map<int32, int32> values;
            bool changed = false;
            for (uint32 s = 0; s < MAX_SPELL_ITEM_ENCHANTMENT_EFFECTS; ++s)
            {
                switch (enchant->type[s])
                {
                    case ITEM_ENCHANTMENT_TYPE_STAT:
                    case ITEM_ENCHANTMENT_TYPE_DAMAGE:
                    case ITEM_ENCHANTMENT_TYPE_RESISTANCE:
                    case ITEM_ENCHANTMENT_TYPE_TOTEM:
                        if (enchant->amount[s])
                        {
                            uint32 const after = uint32(Scaled(int32(enchant->amount[s]), factor));
                            values[int32(enchant->amount[s])] = int32(after);
                            enchant->amount[s] = after;
                            changed = true;
                        }
                        break;
                    case ITEM_ENCHANTMENT_TYPE_COMBAT_SPELL:
                    case ITEM_ENCHANTMENT_TYPE_EQUIP_SPELL:
                    case ITEM_ENCHANTMENT_TYPE_USE_SPELL:
                    {
                        size_t const before = s_spellChanges.size();
                        ScaleSpell(enchant->spellid[s], factor, spells, values);
                        changed = changed || s_spellChanges.size() != before;
                        break;
                    }
                    default:
                        break;
                }
            }
            if (enchant->requiredLevel > cap)
                enchant->requiredLevel = cap;
            if (!changed)
                continue;
            s_enchantDesign[id] = level;
            ++enchantsScaled;
            std::string const text = enchant->description[LOCALE_enUS] ? enchant->description[LOCALE_enUS] : "";
            out << id << '\t' << enchant->amount[0] << '\t' << enchant->amount[1] << '\t' << enchant->amount[2] << '\t' << Retext(text, values) << '\n';
        }
    }
}

namespace NikoCraftLevels
{
    void LoadConfig()
    {
        static bool loaded = false;
        static uint32 setting = 0;
        uint32 cap = sConfigMgr->GetOption<uint32>("NikoCraft.Levels.Cap", 0);
        if (!loaded)
        {
            loaded = true;
            setting = cap;
            s_top = std::max<uint32>(10, sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL));
            if (cap && cap < 10)
            {
                LOG_ERROR("server.loading", "NikoCraft.Levels.Cap = {}: use 10 or more (0 = off) - the level cap stays off", cap);
                cap = 0;
            }
            if (cap > s_top.load())
            {
                LOG_ERROR("server.loading", "NikoCraft.Levels.Cap = {}: above the game's top level ({}) isn't supported yet - the level cap stays off",
                    cap, s_top.load());
                cap = 0;
            }
            if (cap == s_top.load())
                cap = 0;
            s_cap = cap;
            if (cap)
                LOG_INFO("server.loading", ">> NikoCraft levels: the level cap is {} - everything above it is brought down to it", cap);
        }
        else if (cap != setting)
            LOG_ERROR("server.loading", "NikoCraft.Levels.Cap changed - that takes a restart (the cap stays {})", Cap());

        // the cap is the highest level (MaxPlayerLevel can't change after startup, so this holds on a reload too), and
        // the settings that name a level above it come down to it
        if (uint32 const c = s_cap.load())
        {
            if (sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL) > c)
                sWorld->setIntConfig(CONFIG_MAX_PLAYER_LEVEL, c);
            for (WorldIntConfigs index : { CONFIG_START_PLAYER_LEVEL, CONFIG_START_HEROIC_PLAYER_LEVEL, CONFIG_WINTERGRASP_PLR_MIN_LVL })
                if (sWorld->getIntConfig(index) > c)
                    sWorld->setIntConfig(index, c);
        }
    }

    uint32 ConvertCharacters()
    {
        uint32 const cap = s_cap.load();
        if (!cap)
            return 0;
        uint32 count = 0;
        if (QueryResult result = CharacterDatabase.Query("SELECT COUNT(*) FROM characters WHERE level > {}", cap))
            count = (*result)[0].Get<uint32>();
        if (count)
            CharacterDatabase.DirectExecute("UPDATE characters SET level = {}, xp = 0 WHERE level > {}", cap, cap);
        CharacterDatabase.DirectExecute("UPDATE character_pet SET level = {}, exp = 0 WHERE level > {}", cap, cap);
        return count;
    }

    bool Enabled()
    {
        return s_cap.load() != 0;
    }

    uint8 Cap()
    {
        uint32 const cap = s_cap.load();
        return uint8(cap ? cap : s_top.load());
    }

    uint8 Top()
    {
        return uint8(s_top.load());
    }

    uint8 CreatureLevel(uint32 level, uint32 expansion)
    {
        uint32 const cap = s_cap.load();
        if (!cap || level <= cap)
            return uint8(level);
        return uint8(cap + BossLead(level, expansion));
    }

    uint32 Requirement(uint32 level)
    {
        uint32 const cap = s_cap.load();
        return cap ? std::min(level, cap) : level;
    }

    float ItemFactor(uint32 designLevel)
    {
        uint32 const cap = s_cap.load();
        if (!cap || designLevel <= cap)
            return 1.f;
        return GearOf(float(cap)) / GearOf(float(designLevel));
    }

    uint32 SuffixPoints(ItemTemplate const* item, uint32 points)
    {
        if (!item || !points || !s_cap.load())
            return points;
        // only items brought down: their stats were scaled from the level they needed
        auto const it = s_itemRequired.find(item->ItemId);
        if (it == s_itemRequired.end())
            return points;
        return uint32(std::max<long>(1, std::lround(float(points) * ItemFactor(it->second))));
    }

    uint32 SkillDesign(uint32 skillRank)
    {
        if (skillRank <= 300)
            return std::max<uint32>(1, skillRank / 5);
        if (skillRank <= 375)
            return 60 + (skillRank - 300) * 10 / 75;
        return 70 + (skillRank - 375) * 10 / 75;
    }

    uint8 BotLevel(uint8 level)
    {
        uint32 const cap = s_cap.load();
        if (!cap || level <= cap)
            return level;
        uint32 const top = s_top.load();
        return uint8(cap + (level > top ? std::min<uint32>(3, level - top) : 0));
    }

    std::pair<uint8, uint8> NodeLevels(uint8 minLevel, uint8 maxLevel)
    {
        uint32 const cap = s_cap.load();
        if (!cap)
            return { minLevel, maxLevel };
        // never below 60: the bot classes that start at 55 and 60 (Death Knights, the hero classes) need spots
        uint32 const top = std::max<uint32>(cap, 60);
        return { uint8(std::min<uint32>(minLevel, top)), uint8(std::min<uint32>(maxLevel, top)) };
    }

    uint8 NodeBracket(uint8 bracket)
    {
        uint32 const cap = s_cap.load();
        if (!cap)
            return bracket;
        return uint8(std::min<uint32>(bracket, std::max<uint32>(cap, 60) / 10));
    }

    bool CastScaled(SpellInfo const* spellInfo)
    {
        return StrengthNumbers(spellInfo) || HealthShares(spellInfo) || WeaponBased(spellInfo);
    }

    bool WeaponBased(SpellInfo const* spellInfo)
    {
        if (!spellInfo)
            return false;
        for (SpellEffectInfo const& effect : spellInfo->Effects)
            switch (effect.Effect)
            {
                case SPELL_EFFECT_WEAPON_DAMAGE:
                case SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL:
                case SPELL_EFFECT_WEAPON_PERCENT_DAMAGE:
                case SPELL_EFFECT_NORMALIZED_WEAPON_DMG:
                    return true;
                default:
                    break;
            }
        return false;
    }

    float SpellFactor(Unit const* caster, SpellInfo const* spellInfo)
    {
        if (!s_cap.load() || !caster)
            return 1.f;
        if (spellInfo && s_scaledSpells.count(spellInfo->Id))
            return 1.f;
        uint32 entry = 0;
        float const factor = CasterStep(caster, &entry);
        if (factor >= 1.f)
            return 1.f;
        // a creature's spell not scaled in its data: noted, so the next start scales it there (or gives the client a
        // copy: its tooltip)
        if (spellInfo)
        {
            bool known;
            {
                std::shared_lock lock(s_seenLock);
                known = s_seen.count(spellInfo->Id) != 0;
            }
            if (!known)
            {
                std::unique_lock lock(s_seenLock);
                s_seen.emplace(spellInfo->Id, entry);
            }
        }
        // its strength numbers were scaled as it was cast (CastValues): what lands is scaled already. A share of health
        // needs nothing
        if (StrengthNumbers(spellInfo) || HealthShares(spellInfo))
            return 1.f;
        return factor;
    }

    void CastValues(Unit const* caster, SpellInfo const* spellInfo, uint8 effIndex, int32& basePoints, int32& dieSides)
    {
        //NikoCraft: challenge - a creature scaled to you, or of a Mythic+: its spells' strength numbers come with it (on top
        // of the cap's step below - a creature is one or the other in practice)
        if (caster && spellInfo && effIndex < MAX_SPELL_EFFECTS && caster->GetTypeId() == TYPEID_UNIT && Strength(spellInfo->Effects[effIndex]))
        {
            float const extra = NikoCraftChallenge::SpellScale(caster);
            if (extra != 1.f)
            {
                int32 base = 0, dice = 0;
                ScaledRoll(basePoints, dieSides, extra, base, dice);
                basePoints = base;
                dieSides = dice;
            }
        }

        if (!caster || !spellInfo || effIndex >= MAX_SPELL_EFFECTS || caster->GetTypeId() != TYPEID_UNIT || !s_cap.load())
            return;
        if (!Strength(spellInfo->Effects[effIndex]) || s_scaledSpells.count(spellInfo->Id))
            return;
        float const step = CasterStep(caster);
        if (step >= 1.f)
            return;
        int32 base = 0, dice = 0;
        ScaledRoll(basePoints, dieSides, step, base, dice);
        basePoints = base;
        dieSides = dice;
    }

    uint32 ClientSpellId(uint32 spellId, Unit const* caster)
    {
        if (!s_copies.count(spellId) || CasterStep(caster) >= 1.f)
            return spellId;
        return COPY_OFFSET + spellId;
    }

    uint32 ServerSpellId(uint32 clientSpellId)
    {
        if (clientSpellId > COPY_OFFSET && s_copies.count(clientSpellId - COPY_OFFSET))
            return clientSpellId - COPY_OFFSET;
        return clientSpellId;
    }

    float CreatureFactor(uint32 entry)
    {
        std::shared_lock lock(s_lock);
        auto const it = s_factor.find(entry);
        return it != s_factor.end() ? it->second : 1.f;
    }

    bool Seen(uint32 spellId)
    {
        std::shared_lock lock(s_seenLock);
        return s_seen.count(spellId) != 0;
    }

    void OnPlayerLevel(Player* player)
    {
        if (!player)
            return;
        // the per-character setting says the flag is the cap's (not one the Experience Eliminator set below it; saved
        // with EnablePlayerSettings). At the cap the flag is the cap's either way - XP does nothing there, and a cap
        // raised later gives it back
        constexpr char const* SOURCE = "nikocraft_levels";
        uint32 const cap = s_cap.load();
        bool const atCap = cap && player->GetLevel() >= cap;
        bool const ours = player->GetPlayerSetting(SOURCE, 0).IsEnabled();
        if (atCap)
        {
            if (!player->HasPlayerFlag(PLAYER_FLAGS_NO_XP_GAIN))
                player->SetPlayerFlag(PLAYER_FLAGS_NO_XP_GAIN);
            if (!ours)
                player->UpdatePlayerSetting(SOURCE, 0, 1);
        }
        else if (ours)
        {
            player->RemovePlayerFlag(PLAYER_FLAGS_NO_XP_GAIN);
            player->UpdatePlayerSetting(SOURCE, 0, 0);
        }
    }

    void OnShutdown()
    {
        if (!s_cap.load())
            return;
        std::shared_lock lock(s_seenLock);
        std::ofstream out(SEEN_FILE, std::ios::trunc);
        out << "# NikoCraft level cap: creature spells seen as they landed, not scaled in their data - the next start\n"
            << "# scales those only creatures brought down cast in their data (and their tooltips). spell, creature\n";
        for (auto const& [spellId, entry] : s_seen)
            out << spellId << '\t' << entry << '\n';
    }

    void OnCreatureTemplates(std::vector<CreatureTemplate*> const& templates)
    {
        if (!s_cap.load())
            return;
        std::unique_lock lock(s_lock);
        uint32 lowered = 0;
        for (CreatureTemplate* t : templates)
        {
            if (!t || std::max(t->minlevel, t->maxlevel) <= s_cap.load())
                continue;
            Lowered l;
            l.fromLevel = std::max(t->minlevel, t->maxlevel);
            l.fromExpansion = uint8(t->expansion);
            l.unitClass = uint8(t->unit_class ? t->unit_class : 1);
            t->minlevel = CreatureLevel(t->minlevel, t->expansion);
            t->maxlevel = CreatureLevel(t->maxlevel, t->expansion);
            t->expansion = StatsExpansion(t->maxlevel, t->expansion);
            l.toLevel = t->maxlevel;
            l.toExpansion = uint8(t->expansion);
            s_lowered[t->Entry] = l;
            ++lowered;
        }
        LOG_INFO("server.loading", ">> NikoCraft levels: {} creature(s) above the cap brought down to it", lowered);
    }

    void OnItemTemplate(ItemTemplate& item)
    {
        uint32 const cap = s_cap.load();
        if (!cap || item.RequiredLevel <= cap)
            return;
        float const factor = ItemFactor(item.RequiredLevel);
        s_itemRequired[item.ItemId] = item.RequiredLevel;
        item.RequiredLevel = cap;
        for (uint32 i = 0; i < MAX_ITEM_PROTO_STATS; ++i)
            item.ItemStat[i].ItemStatValue = Scaled(item.ItemStat[i].ItemStatValue, factor);
        // the bonus armor (ArmorDamageModifier: the part of Armor that armor percents leave alone) comes down with it, never
        // above the armor - the game takes it off the armor unsigned, and a ring with all its 252 armor bonus, scaled to 145,
        // wrapped round to 4 billion armor: its wearer had 0
        if (item.ArmorDamageModifier > 0.f)
            item.ArmorDamageModifier = float(std::min<int32>(Scaled(int32(item.Armor), factor), Scaled(int32(item.ArmorDamageModifier), factor)));
        item.Armor = uint32(Scaled(int32(item.Armor), factor));
        item.Block = uint32(Scaled(int32(item.Block), factor));
        for (uint32 i = 0; i < MAX_ITEM_PROTO_DAMAGES; ++i)
        {
            item.Damage[i].DamageMin = std::floor(item.Damage[i].DamageMin * factor);
            item.Damage[i].DamageMax = std::ceil(item.Damage[i].DamageMax * factor);
        }
    }

    void OnStartup()
    {
        uint32 const cap = s_cap.load();
        if (!cap)
        {
            // no cap: an empty list, so the client patch takes its tooltips back
            std::ofstream out("nikocraft_enchants.txt", std::ios::trunc);
            out << "# NikoCraft level cap off: no enchants scaled\n";
            WriteSpells(0);
            WriteClientLevels(0, {});
            return;
        }

        // instance doors
        uint32 doors = 0;
        for (MapEntry const* map : sMapStore)
            for (uint8 difficulty = 0; difficulty < MAX_DIFFICULTY; ++difficulty)
                if (DungeonProgressionRequirements const* ar = sObjectMgr->GetAccessRequirement(map->MapID, Difficulty(difficulty)))
                    if (ar->levelMin > cap)
                    {
                        const_cast<DungeonProgressionRequirements*>(ar)->levelMin = uint8(cap);
                        ++doors;
                    }

        // battleground brackets: a battleground with none at the cap gets its lowest one from the cap up
        // (by id: the client patch moves the same rows)
        std::map<uint32, std::vector<std::pair<uint32, PvPDifficultyEntry const*>>> brackets;
        for (uint32 id = 0; id < sPvPDifficultyStore.GetNumRows(); ++id)
            if (PvPDifficultyEntry const* entry = sPvPDifficultyStore.LookupEntry(id))
                brackets[entry->mapId].emplace_back(id, entry);
        uint32 battlegrounds = 0;
        std::vector<std::pair<uint32, uint32>> moved;
        for (auto const& [mapId, entries] : brackets)
        {
            bool fits = false;
            std::pair<uint32, PvPDifficultyEntry const*> lowestAbove{ 0, nullptr };
            for (auto const& [id, entry] : entries)
            {
                if (entry->minLevel <= cap && entry->maxLevel >= cap)
                    fits = true;
                if (entry->minLevel > cap && (!lowestAbove.second || entry->minLevel < lowestAbove.second->minLevel))
                    lowestAbove = { id, entry };
            }
            if (!fits && lowestAbove.second)
            {
                const_cast<PvPDifficultyEntry*>(lowestAbove.second)->minLevel = cap;
                moved.emplace_back(lowestAbove.first, cap);
                ++battlegrounds;
            }
        }
        WriteClientLevels(cap, moved);

        // trainers: professions, riding and runes above the cap at the cap
        uint32 taught = 0;
        for (auto const& [entry, info] : *sObjectMgr->GetCreatureTemplates())
        {
            if (!(info.npcflag & UNIT_NPC_FLAG_TRAINER))
                continue;
            TrainerSpellData const* spells = sObjectMgr->GetNpcTrainerSpells(entry);
            if (!spells)
                continue;
            for (auto const& [id, spell] : spells->spellList)
                if (spell.reqLevel > cap && TaughtAtTheCap(spell.learnedSpell[0] ? spell.learnedSpell[0] : spell.spell))
                {
                    const_cast<TrainerSpell&>(spell).reqLevel = cap;
                    ++taught;
                }
        }

        // what the spells of the creatures brought down are multiplied by: the step their weapon damage took
        {
            std::unique_lock lock(s_lock);
            s_factor.clear();
            for (auto const& [entry, l] : s_lowered)
            {
                CreatureBaseStats const* from = sObjectMgr->GetCreatureBaseStats(l.fromLevel, l.unitClass);
                CreatureBaseStats const* to = sObjectMgr->GetCreatureBaseStats(l.toLevel, l.unitClass);
                if (!from || !to || from->BaseDamage[l.fromExpansion] <= 0.f)
                    continue;
                s_factor[entry] = std::clamp(to->BaseDamage[l.toExpansion] / from->BaseDamage[l.fromExpansion], 0.02f, 1.f);
            }
        }

        // gems, socket bonuses and enchants; then what items cast (trinkets, potions, procs) and set bonuses. The spells
        // items at or below the cap cast stay as they are
        std::set<uint32> spells = KeptSpells(cap);
        uint32 enchantsScaled = 0;
        LoadCodeCasts();
        s_followCode = true;    // the procs items and enchants cast in code too
        ScaleEnchants(cap, spells, enchantsScaled);
        uint32 const itemsScaled = ScaleItemSpells(cap, spells);
        s_followCode = false;
        uint32 const viaCode = uint32(std::count_if(s_viaCode.begin(), s_viaCode.end(), [](uint32 id) { return s_spellChanges.count(id) != 0; }));
        uint32 const creatureSpells = ScaleCreatureSpells(spells);
        WriteSpells(cap);
        for (auto const& [spellId, effects] : s_spellChanges)
            s_scaledSpells.insert(spellId);
        for (auto const& [spellId, effects] : s_copyChanges)
            s_copies.insert(spellId);
        uint32 const spellsScaled = uint32(s_spellChanges.size());

        LOG_INFO("server.loading", ">> NikoCraft levels: cap {} - {} instance door(s), {} battleground(s) and {} trainer spell(s) brought down to it",
            cap, doors, battlegrounds, taught);
        LOG_INFO("server.loading", ">> NikoCraft levels: {} spell(s) items and enchants cast in code (procs) scaled with them", viaCode);
        LOG_INFO("server.loading", ">> NikoCraft levels: {} gem, socket bonus and enchant(s), {} item(s) with spells (trinkets, potions, "
            "procs) and {} creature spell(s) scaled to the cap - {} spell(s) in all; {} shared creature spell(s) scaled as they are "
            "cast, with a copy for the client; nikocraft_enchants.txt, nikocraft_spells.txt and {} written for the client patch",
            enchantsScaled, itemsScaled, creatureSpells, spellsScaled, s_copies.size(), COPIES_FILE);
    }
}
