/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Classless - see nikocraft_classless.h and docs/CLASSLESS.md in the repack.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_classless.h"
#include "nikocraft_deathknight.h"
#include "nikocraft_perks.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "AccountMgr.h"
#include "Config.h"
#include "Creature.h"
#include "DBCStores.h"
#include "DatabaseEnv.h"
#include "Item.h"
#include "Log.h"
#include "Player.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "Tokenize.h"
#include "World.h"
#include "WorldSession.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// DBCStores.cpp keeps it out of DBCStores.h (lookups go through GetSkillRaceClassInfo); every row is needed here
extern DBCStorage<SkillRaceClassInfoEntry> sSkillRaceClassInfoStore;

namespace
{
    constexpr uint32 DK_MASK = 1 << (CLASS_DEATH_KNIGHT - 1);
    constexpr uint8 CASTER_CLASS = CLASS_PALADIN; // every mana class has the same rows in the caster tables

    // armor, shields, relics, every weapon type, Dual Wield, and the ranged attacks - from level 1 ("no restriction":
    // how well you use them is the skill's and the perks' business)
    constexpr uint32 PROFICIENCIES[] = {
        9078, 9077, 8737, 750, 9116,                    // Cloth, Leather, Mail, Plate Mail, Shield
        27762, 27763, 27764,                            // Libram, Totem, Idol
        196, 197, 198, 199, 200, 201, 202, 227, 1180,   // axes, maces, polearms, swords, staves, daggers
        15590, 264, 266, 5011, 2567, 5009,              // fist weapons, bows, guns, crossbows, thrown, wands
        674,                                            // Dual Wield
        3018, 2764, 5019,                               // Shoot (bow, gun, crossbow), Throw, Shoot (wand) - not Auto
    };                                                  // Shot: a hunter's, from its trainer
    constexpr uint32 SIGIL = 52665;                     // Death Knights only
    // the Classless spells: every classless character knows them (a new one from its creation: playercreateinfo_spell_custom)
    constexpr uint32 CLASSLESS_SPELLS[] = { NikoCraftClassless::ARMLESS_STRIKE, NikoCraftClassless::ROCK_THROW,
        NikoCraftClassless::AUTO_THROW };
    constexpr uint32 SKILL_LINE_MARKSMANSHIP = 163;     // Auto Shot's line
    constexpr uint32 HUNTER_MASK = 1 << (CLASS_HUNTER - 1);
    constexpr uint8 POWER_BIT_MANA = 1 << POWER_MANA, POWER_BIT_RAGE = 1 << POWER_RAGE, POWER_BIT_ENERGY = 1 << POWER_ENERGY;
    constexpr uint8 ALL_POWERS = POWER_BIT_MANA | POWER_BIT_RAGE | POWER_BIT_ENERGY;
    // a druid's forms (they cost mana): what they fight with
    constexpr uint32 BEAR_FORMS[] = { 5487, 9634 };     // Bear Form, Dire Bear Form: rage
    constexpr uint32 CAT_FORM = 768;                    // energy

    // encumbrance: the armor slots that weigh (a cloak is cloth for everyone), what the slowed spells are, the
    // stealth auras heavy armor ends
    constexpr uint8 ARMOR_SLOTS[] = { EQUIPMENT_SLOT_HEAD, EQUIPMENT_SLOT_SHOULDERS, EQUIPMENT_SLOT_CHEST,
        EQUIPMENT_SLOT_WRISTS, EQUIPMENT_SLOT_HANDS, EQUIPMENT_SLOT_WAIST, EQUIPMENT_SLOT_LEGS, EQUIPMENT_SLOT_FEET };
    constexpr uint32 SHIELD_WEIGHT = 2, LEATHER_SET_WEIGHT = 8, ARMORED_RANKS = 8;
    constexpr uint32 SLOWED_SCHOOLS = SPELL_SCHOOL_MASK_ARCANE | SPELL_SCHOOL_MASK_FIRE | SPELL_SCHOOL_MASK_FROST |
        SPELL_SCHOOL_MASK_SHADOW;
    constexpr uint32 STEALTH_AURAS[] = { 1784, 1785, 1786, 1787, 5215, 6783, 9913, 11327, 11329, 26888 };

    uint32 PieceWeight(Item const* item)
    {
        if (!item || item->GetTemplate()->Class != ITEM_CLASS_ARMOR)
            return 0;
        switch (item->GetTemplate()->SubClass)
        {
            case ITEM_SUBCLASS_ARMOR_LEATHER: return 1;
            case ITEM_SUBCLASS_ARMOR_MAIL: return 2;
            case ITEM_SUBCLASS_ARMOR_PLATE: return 3;
            case ITEM_SUBCLASS_ARMOR_SHIELD: return SHIELD_WEIGHT;
            default: return 0;
        }
    }

    // the share of a penalty left after a perk's ranks (an eighth off a rank), rounded
    uint32 AfterPerk(uint32 penalty, uint8 rank)
    {
        uint32 const left = ARMORED_RANKS - std::min<uint32>(rank, ARMORED_RANKS);
        return (penalty * left + ARMORED_RANKS / 2) / ARMORED_RANKS;
    }

    bool Encumbers(Player const* player)
    {
        return player->getClass() != CLASS_DEATH_KNIGHT && NikoCraftClassless::Is(player);
    }

    void SetStacks(Player* player, uint32 spellId, uint32 stacks)
    {
        Aura* aura = player->GetAura(spellId);
        if (!stacks)
        {
            if (aura)
                player->RemoveAura(aura);
            return;
        }
        if (!aura)
            aura = player->AddAura(spellId, player);
        if (aura && aura->GetStackAmount() != std::min<uint32>(stacks, 255))
            aura->SetStackAmount(uint8(std::min<uint32>(stacks, 255)));
    }

    // the resources each classless character has unlocked (worked out at its login, added to as it learns); a
    // character not in here (being loaded, the self test's switch) counts as having all - hooks read it from map threads
    std::unordered_map<uint32, uint8> s_unlocked;
    std::mutex s_unlockLock;

    // the settings are read on every class check, from map threads, and .reload config (a chat command, run on a
    // map thread too) can change them meanwhile: atomics, and a set that is never changed once published - a reload
    // makes a new one (the old one stays: a reader may still hold it, and reloads are rare)
    std::atomic<bool> s_enabled{ true };
    std::atomic<uint32> s_talentPoints{ 100 };
    std::atomic<uint32> s_talentLevel{ 0 };  // 0: the level cap (MaxPlayerLevel)
    std::atomic<std::set<uint32> const*> s_excludedAccounts{ new std::set<uint32>() };

    // skills that belong to classes: weapons, armor, the class spell lines (SkillLine categories 6, 7, 8) - not
    // racials, languages or professions
    std::unordered_set<uint32> s_classBound;
    // a SkillRaceClassInfo row for each class-bound skill some class but the Death Knight has, ignoring the race
    std::unordered_map<uint32, SkillRaceClassInfoEntry const*> s_anyRow;
    std::unordered_map<uint32, SkillRaceClassInfoEntry const*> s_anyRowDK;
    // the starting skills of every class (playercreateinfo_skills): class spell lines (their rank 1 spells come
    // with them), weapon and armor skills
    struct StartSkill { uint32 raceMask, classMask, skill; uint16 rank; };
    std::vector<StartSkill> s_startSkills;
    // the class spell lines among them (SkillLine category 7: Arms, Holy, Fire, ...): no longer handed out at the
    // start - they come with their spells; and the classes each belongs to
    std::unordered_set<uint32> s_classLines;
    std::unordered_map<uint32, uint32> s_lineClasses;

    void LoadData()
    {
        s_classBound.clear();
        s_anyRow.clear();
        s_anyRowDK.clear();
        for (uint32 i = 0; i < sSkillLineStore.GetNumRows(); ++i)
            if (SkillLineEntry const* line = sSkillLineStore.LookupEntry(i))
                if (line->categoryId == SKILL_CATEGORY_WEAPON || line->categoryId == SKILL_CATEGORY_CLASS ||
                    line->categoryId == SKILL_CATEGORY_ARMOR)
                    s_classBound.insert(line->id);

        for (uint32 i = 0; i < sSkillRaceClassInfoStore.GetNumRows(); ++i)
            if (SkillRaceClassInfoEntry const* row = sSkillRaceClassInfoStore.LookupEntry(i))
                if (s_classBound.count(row->SkillID) && (row->ClassMask & CLASSMASK_ALL_PLAYABLE))
                {
                    if (row->ClassMask & CLASSMASK_ALL_PLAYABLE & ~DK_MASK)
                        s_anyRow.emplace(row->SkillID, row);
                    s_anyRowDK.emplace(row->SkillID, row);
                }

        s_startSkills.clear();
        s_classLines.clear();
        s_lineClasses.clear();
        if (QueryResult result = WorldDatabase.Query("SELECT raceMask, classMask, skill, `rank` FROM playercreateinfo_skills"))
        {
            do
            {
                Field* f = result->Fetch();
                s_startSkills.push_back({ f[0].Get<uint32>(), f[1].Get<uint32>(), f[2].Get<uint16>(), f[3].Get<uint16>() });
                if (SkillLineEntry const* line = sSkillLineStore.LookupEntry(s_startSkills.back().skill))
                    if (line->categoryId == SKILL_CATEGORY_CLASS)
                    {
                        s_classLines.insert(line->id);
                        s_lineClasses[line->id] |= s_startSkills.back().classMask;
                    }
            } while (result->NextRow());
        }
        LOG_INFO("server.loading", ">> NikoCraft classless: {} ({} class-bound skills, {} starting skills)",
            s_enabled.load() ? "on" : "off", s_classBound.size(), s_startSkills.size());
    }
}

namespace NikoCraftClassless
{
    void LoadConfig()
    {
        s_enabled = sConfigMgr->GetOption<bool>("NikoCraft.Classless.Enable", true);
        s_talentPoints = sConfigMgr->GetOption<uint32>("NikoCraft.Classless.TalentPoints", 100);
        s_talentLevel = sConfigMgr->GetOption<uint32>("NikoCraft.Classless.TalentPointsLevel", 0);
        auto* excluded = new std::set<uint32>();
        std::string const names = sConfigMgr->GetOption<std::string>("NikoCraft.Classless.ExcludeAccounts", "");
        for (std::string_view name : Acore::Tokenize(names, ',', false))
        {
            std::string n(name);
            n.erase(0, n.find_first_not_of(" \t"));
            n.erase(n.find_last_not_of(" \t") + 1);
            if (n.empty())
                continue;
            if (uint32 id = AccountMgr::GetId(n))
                excluded->insert(id);
        }
        s_excludedAccounts.store(excluded);
    }

    void OnStartup()
    {
        LoadData();
    }

    uint32 ConvertCharacters()
    {
        if (!s_enabled)
            return 0;
        std::string where = "class NOT IN (1, 6)";
        std::set<uint32> const& excluded = *s_excludedAccounts.load();
        if (!excluded.empty())
        {
            where += " AND account NOT IN (";
            for (auto it = excluded.begin(); it != excluded.end(); ++it)
                where += (it == excluded.begin() ? "" : ",") + std::to_string(*it);
            where += ")";
        }
        QueryResult result = CharacterDatabase.Query("SELECT guid, name, class FROM characters WHERE " + where);
        if (!result)
            return 0;
        std::string guids;
        uint32 count = 0;
        do
        {
            Field* f = result->Fetch();
            LOG_INFO("server.loading", ">> NikoCraft classless: {} (class {}) is an Adventurer now", f[1].Get<std::string>(), f[2].Get<uint32>());
            guids += (count++ ? "," : "") + std::to_string(f[0].Get<uint32>());
        } while (result->NextRow());
        CharacterDatabase.DirectExecute("UPDATE characters SET class = 1 WHERE guid IN (" + guids + ")");
        return count;
    }

    bool Enabled()
    {
        return s_enabled;
    }

    bool Is(Player const* player)
    {
        if (!player)
            return false;
        if (!s_enabled)
            return false;
        WorldSession const* session = player->GetSession();
        if (!session)
            return false;
        return !s_excludedAccounts.load(std::memory_order_acquire)->count(session->GetAccountId());
    }

    uint32 ClassMask(Player const* player)
    {
        if (!Is(player))
            return player ? player->getClassMask() : 0;
        return player->getClass() == CLASS_DEATH_KNIGHT ? CLASSMASK_ALL_PLAYABLE : (CLASSMASK_ALL_PLAYABLE & ~DK_MASK);
    }

    uint32 SkillClassMask(Player const* player, uint32 skillId)
    {
        return s_classBound.count(skillId) ? ClassMask(player) : player->getClassMask();
    }

    SkillRaceClassInfoEntry const* SkillInfo(Player const* player, uint32 skillId)
    {
        SkillRaceClassInfoEntry const* own = GetSkillRaceClassInfo(skillId, player->getRace(), player->getClass());
        if (own || !s_classBound.count(skillId) || !Is(player))
            return own;
        uint32 const mask = ClassMask(player);
        for (uint8 c = CLASS_WARRIOR; c < MAX_CLASSES; ++c)
            if (mask & (1 << (c - 1)))
                if (SkillRaceClassInfoEntry const* row = GetSkillRaceClassInfo(skillId, player->getRace(), c))
                    return row;
        // no class of this race has it (a weapon only some races' hunters start with): any row will do
        auto const& rows = (mask & DK_MASK) ? s_anyRowDK : s_anyRow;
        auto const it = rows.find(skillId);
        return it != rows.end() ? it->second : nullptr;
    }

    uint8 CasterClass(Player const* player)
    {
        return Is(player) ? CASTER_CLASS : player->getClass();
    }

    bool WandUser(Unit const* unit)
    {
        if (!unit)
            return false;
        if (Player const* player = unit->ToPlayer())
            if (Is(player))
            {
                Item const* ranged = player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_RANGED);
                return ranged && ranged->GetTemplate()->Class == ITEM_CLASS_WEAPON &&
                    ranged->GetTemplate()->SubClass == ITEM_SUBCLASS_WEAPON_WAND;
            }
        return (unit->getClassMask() & CLASSMASK_WAND_USERS) != 0;
    }

    uint32 TrainerGossipClassMask(Player const* player, WorldObject const* trainer)
    {
        if (!trainer || !Is(player))
            return 0;
        Creature const* creature = trainer->ToCreature();
        if (!creature)
            return 0;
        CreatureTemplate const* info = creature->GetCreatureTemplate();
        // a pet trainer (no class of its own) or a stable master: a hunter's pet business - the character counts as a
        // Hunter there, as it does for taming and its pet
        if ((creature->IsTrainer() && info->trainer_type == TRAINER_TYPE_PETS) || creature->HasNpcFlag(UNIT_NPC_FLAG_STABLEMASTER))
            return player->IsClass(CLASS_HUNTER, CLASS_CONTEXT_PET) ? 1u << (CLASS_HUNTER - 1) : 0u;
        if (!creature->IsTrainer())
            return 0;
        if ((info->trainer_type != TRAINER_TYPE_CLASS && info->trainer_type != TRAINER_TYPE_PETS) || !info->trainer_class ||
            info->trainer_class >= MAX_CLASSES || !player->IsClass(Classes(info->trainer_class), CLASS_CONTEXT_CLASS_TRAINER))
            return 0;
        return 1 << (info->trainer_class - 1);
    }

    Optional<bool> IsClass(Player const* player, Classes playerClass, ClassContext context)
    {
        if (!Is(player))
            return {};
        bool const dk = playerClass == CLASS_DEATH_KNIGHT;
        switch (context)
        {
            // every trainer, every pet (the Death Knight's ghoul: Death Knights)
            case CLASS_CONTEXT_CLASS_TRAINER:
            case CLASS_CONTEXT_PET:
            case CLASS_CONTEXT_PET_CHARM:
                if (dk)
                    return {};
                return true;
            // any relic, shield and armor
            case CLASS_CONTEXT_EQUIP_RELIC:
            case CLASS_CONTEXT_EQUIP_SHIELDS:
            case CLASS_CONTEXT_EQUIP_ARMOR_CLASS:
                return true;
            // class mechanics that are safe to share: Pick Pocket loot, Rockbiter, Spirit of Redemption, druid
            // forms (leaving one puts the main bar back - see DisplayPower), Righteous Fury at a spec switch
            case CLASS_CONTEXT_ABILITY:
                switch (playerClass)
                {
                    case CLASS_DRUID:
                    case CLASS_PALADIN:
                    case CLASS_PRIEST:
                    case CLASS_ROGUE:
                    case CLASS_SHAMAN:
                        return true;
                    default:
                        return {};
                }
            default:
                return {};  // stats, reactive abilities, Death Knight places: the class as stored
        }
    }

    bool HasActivePowerType(Player const* player, Powers power)
    {
        return (power == POWER_MANA || power == POWER_RAGE || power == POWER_ENERGY) && Is(player) &&
            (UnlockedPowers(player) & (1 << power));
    }

    uint32 TalentPointsAt(uint8 level)
    {
        if (level < 10)
            return 0;
        uint32 const points = s_talentPoints.load();
        uint32 const top = std::max<uint32>(10, s_talentLevel.load() ? s_talentLevel.load() : sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL));
        return std::min<uint32>(points, (uint32(level) - 9) * points / std::max<uint32>(1, top - 9));
    }

    void TalentPoints(Player const* player, uint32& points)
    {
        if (!Is(player))
            return;
        // a Death Knight in Acherus earns its points from the starting quests - as before; not one that came through
        // the conversion (nikocraft_deathknight.h): its talents would be taken back the moment it logs in there
        if (player->getClass() == CLASS_DEATH_KNIGHT && player->GetMapId() == 609 && !NikoCraftDeathKnight::Converted(player))
            return;
        uint8 const level = player->GetLevel();
        uint32 const stock = level < 10 ? 0 : level - 9;
        points = points - std::min(points, stock) + TalentPointsAt(level);
    }

    Powers DisplayPower(Player const* player, uint8 form)
    {
        switch (form)
        {
            case FORM_BATTLESTANCE:
            case FORM_DEFENSIVESTANCE:
            case FORM_BERSERKERSTANCE:
            case FORM_BEAR:
            case FORM_DIREBEAR:
                return POWER_RAGE;
            case FORM_CAT:
            case FORM_STEALTH:
            case FORM_GHOUL:
                return POWER_ENERGY;
            default:
            {
                if (player->getClass() == CLASS_DEATH_KNIGHT)
                    return POWER_RUNIC_POWER;
                // outside forms the first resource it has unlocked (nothing yet: mana - with no maximum, its bar hides)
                uint8 const unlocked = UnlockedPowers(player);
                for (Powers power : { POWER_MANA, POWER_RAGE, POWER_ENERGY })
                    if (unlocked & (1 << power))
                        return power;
                return POWER_MANA;
            }
        }
    }

    // the resources a spell brings (a bit per power): its class lines' classes
    uint8 PowersOf(uint32 spellId)
    {
        uint8 powers = 0;
        SkillLineAbilityMapBounds const bounds = sSpellMgr->GetSkillLineAbilityMapBounds(spellId);
        for (auto itr = bounds.first; itr != bounds.second; ++itr)
        {
            auto const line = s_lineClasses.find(itr->second->SkillLine);
            if (line == s_lineClasses.end())
                continue;
            uint32 const classes = line->second;
            if (classes & (1 << (CLASS_WARRIOR - 1)))
                powers |= POWER_BIT_RAGE;
            if (classes & (1 << (CLASS_ROGUE - 1)))
                powers |= POWER_BIT_ENERGY;
            if (classes & (1 << (CLASS_DRUID - 1)))
            {
                // a druid: its bear spells rage, its cat spells energy, the rest mana
                SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
                bool const costs = info && (info->ManaCost || info->ManaCostPercentage);
                if (std::find(std::begin(BEAR_FORMS), std::end(BEAR_FORMS), spellId) != std::end(BEAR_FORMS) ||
                    (costs && info->PowerType == POWER_RAGE))
                    powers |= POWER_BIT_RAGE;
                else if (spellId == CAT_FORM || (costs && info->PowerType == POWER_ENERGY))
                    powers |= POWER_BIT_ENERGY;
                else
                    powers |= POWER_BIT_MANA;
            }
            if (classes & (CLASSMASK_ALL_PLAYABLE & ~((1 << (CLASS_WARRIOR - 1)) | (1 << (CLASS_ROGUE - 1)) |
                (1 << (CLASS_DRUID - 1)) | DK_MASK)))
                powers |= POWER_BIT_MANA;   // paladin, hunter, priest, shaman, mage, warlock
        }
        return powers;
    }

    // a spell of the class's lines it knows, but `except`
    bool KnowsClassSpell(Player const* player, uint32 classMask, uint32 except)
    {
        for (auto const& [id, spell] : player->GetSpellMap())
        {
            if (id == except || spell->State == PLAYERSPELL_REMOVED || !spell->Active)
                continue;
            SkillLineAbilityMapBounds const bounds = sSpellMgr->GetSkillLineAbilityMapBounds(id);
            for (auto itr = bounds.first; itr != bounds.second; ++itr)
            {
                auto const line = s_lineClasses.find(itr->second->SkillLine);
                if (line != s_lineClasses.end() && (line->second & classMask))
                    return true;
            }
        }
        return false;
    }

    // the unlocked resources changed: their maximums (a locked one: none), a newly unlocked one filled (rage starts
    // empty), and the main bar's resource
    void ApplyPowers(Player* player, uint8 before, uint8 now)
    {
        for (Powers power : { POWER_MANA, POWER_RAGE, POWER_ENERGY })
        {
            player->UpdateMaxPower(power);
            if ((now & (1 << power)) && !(before & (1 << power)))
                player->SetPower(power, power == POWER_RAGE ? 0 : player->GetMaxPower(power));
        }
        Powers const display = DisplayPower(player, player->GetShapeshiftForm());
        if (player->getPowerType() != display)
            player->setPowerType(display);
    }

    void SetUnlocked(Player* player, uint8 now)
    {
        uint8 before = ALL_POWERS;
        {
            std::lock_guard lock(s_unlockLock);
            auto const it = s_unlocked.find(player->GetGUID().GetCounter());
            if (it != s_unlocked.end())
                before = it->second;
            s_unlocked[player->GetGUID().GetCounter()] = now;
        }
        ApplyPowers(player, before, now);
    }

    void OnLogin(Player* player)
    {
        if (!Is(player))
            return;
        // every class's weapon and armor skills, then every proficiency, then the Classless spells. Not the classes'
        // spell lines: a class's line comes with the first spell of it learned - rank 1 of its basics is bought at its
        // trainer (OnLearnSpell, SkipsLineSpell); a Death Knight still gets its own lines here (it is one after the
        // conversion, with no trainer visit)
        uint32 const raceMask = player->getRaceMask();
        uint32 const classMask = ClassMask(player);
        bool const dk = player->getClass() == CLASS_DEATH_KNIGHT;
        for (StartSkill const& s : s_startSkills)
        {
            if ((s.raceMask && !(s.raceMask & raceMask)) || !s.classMask || !(s.classMask & classMask) ||
                !s_classBound.count(s.skill) || player->HasSkill(s.skill))
                continue;
            if (s_classLines.count(s.skill) && !(dk && (s.classMask & DK_MASK)))
                continue;
            player->LearnDefaultSkill(s.skill, s.rank);
        }
        for (uint32 spell : PROFICIENCIES)
            if (!player->HasSpell(spell))
                player->learnSpell(spell);
        for (uint32 spell : CLASSLESS_SPELLS)
            if (!player->HasSpell(spell))
                player->learnSpell(spell);
        if (dk && !player->HasSpell(SIGIL))
            player->learnSpell(SIGIL);
        // Auto Shot came with the proficiencies once: without a hunter's spell it goes (and the hunter line it
        // brought) - the Auto Throw is a classless character's automatic ranged attack, a hunter trainer teaches Auto Shot
        if (player->HasSpell(AUTO_SHOT) && !KnowsClassSpell(player, HUNTER_MASK, AUTO_SHOT))
        {
            player->removeSpell(AUTO_SHOT, SPEC_MASK_ALL, false);
            if (player->HasSkill(SKILL_LINE_MARKSMANSHIP))
                player->SetSkill(SKILL_LINE_MARKSMANSHIP, 0, 0, 0);
        }
        // a warrior's stance it doesn't know (the game put every new warrior in Battle Stance at its first login -
        // playercreateinfo_cast_spell, no longer for the Adventurer): it leaves it
        for (uint32 stance : { 2457u, 71u, 2458u })     // Battle, Defensive, Berserker Stance
            if (!dk && player->HasAura(stance) && !player->HasSpell(stance))
                player->RemoveAurasDueToSpell(stance);
        // the resources its spells unlock
        uint8 unlocked = 0;
        for (auto const& [id, spell] : player->GetSpellMap())
            if (spell->State != PLAYERSPELL_REMOVED && spell->Active)
                unlocked |= PowersOf(id);
        SetUnlocked(player, unlocked);
        UpdateEncumbrance(player);
    }

    void OnLearnSpell(Player* player, uint32 spellId)
    {
        if (!Is(player))
            return;
        uint32 const classMask = ClassMask(player);
        SkillLineAbilityMapBounds const bounds = sSpellMgr->GetSkillLineAbilityMapBounds(spellId);
        for (auto itr = bounds.first; itr != bounds.second; ++itr)
        {
            SkillLineAbilityEntry const* row = itr->second;
            if (!s_classLines.count(row->SkillLine) || player->HasSkill(row->SkillLine))
                continue;
            // a row meant for another class (one Holy spell is the Priest's), a line of a class this character
            // doesn't count as (an Adventurer and the Death Knight's): no line
            if ((row->ClassMask && !(row->ClassMask & classMask)) || !SkillInfo(player, row->SkillLine))
                continue;
            player->LearnDefaultSkill(row->SkillLine, 0);   // and its passives (learnSkillRewardedSpells)
        }
        // a resource it brings
        if (uint8 const powers = PowersOf(spellId))
        {
            uint8 const now = UnlockedPowers(player);
            if ((powers & now) != powers)
                SetUnlocked(player, now | powers);
        }
    }

    uint8 UnlockedPowers(Player const* player)
    {
        std::lock_guard lock(s_unlockLock);
        auto const it = s_unlocked.find(player->GetGUID().GetCounter());
        return it != s_unlocked.end() ? it->second : ALL_POWERS;
    }

    void OnAfterUpdateMaxPower(Player* player, Powers power, float& value)
    {
        if ((power == POWER_MANA || power == POWER_RAGE || power == POWER_ENERGY) && Is(player) &&
            !(UnlockedPowers(player) & (1 << power)))
            value = 0.f;
    }

    void OnLogout(Player* player)
    {
        std::lock_guard lock(s_unlockLock);
        s_unlocked.erase(player->GetGUID().GetCounter());
    }

    uint32 ArmorWeight(Player const* player)
    {
        uint32 weight = 0;
        for (uint8 slot : ARMOR_SLOTS)
            weight += PieceWeight(player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
        Item const* offhand = player->GetItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_OFFHAND);
        if (offhand && offhand->GetTemplate()->Class == ITEM_CLASS_ARMOR && offhand->GetTemplate()->SubClass == ITEM_SUBCLASS_ARMOR_SHIELD)
            weight += SHIELD_WEIGHT;
        return weight;
    }

    bool WearsHeavyArmor(Player const* player)
    {
        for (uint8 slot : ARMOR_SLOTS)
            if (Item const* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
                if (item->GetTemplate()->Class == ITEM_CLASS_ARMOR && (item->GetTemplate()->SubClass == ITEM_SUBCLASS_ARMOR_MAIL ||
                    item->GetTemplate()->SubClass == ITEM_SUBCLASS_ARMOR_PLATE))
                    return true;
        return false;
    }

    uint32 EncumbranceCastPct(Player const* player)
    {
        if (!Encumbers(player))
            return 0;
        return AfterPerk(ArmorWeight(player), NikoCraftPerks::Rank(player, PERK_ARMORED_CASTING));
    }

    uint32 EncumbranceSneakPct(Player const* player)
    {
        if (!Encumbers(player))
            return 0;
        uint32 const weight = ArmorWeight(player);
        return AfterPerk(weight > LEATHER_SET_WEIGHT ? weight - LEATHER_SET_WEIGHT : 0, NikoCraftPerks::Rank(player, PERK_ARMORED_SNEAKING));
    }

    bool StealthBlocked(Player const* player)
    {
        return Encumbers(player) && WearsHeavyArmor(player) && !NikoCraftPerks::Rank(player, PERK_ARMORED_SNEAKING);
    }

    void UpdateEncumbrance(Player* player)
    {
        if (!player || !player->IsInWorld())
            return;
        SetStacks(player, ENCUMBERED, EncumbranceCastPct(player));
        SetStacks(player, CLANKING_ARMOR, EncumbranceSneakPct(player));
        if (StealthBlocked(player))
            for (uint32 aura : STEALTH_AURAS)
                player->RemoveAurasDueToSpell(aura);
    }

    namespace
    {
        // the spells armor weighs on: a class's spells whose (first) school is Arcane, Fire, Frost or Shadow - Holy
        // Fire counts as Holy, Frostfire as Fire; not a hunter's (shots, stings, traps, Volley), not abilities (melee
        // and ranged attacks), not what items, professions or mounts cast
        bool Weighed(SpellInfo const* spellInfo, Spell const* spell)
        {
            return spellInfo && ((1u << GetFirstSchoolInMask(spellInfo->GetSchoolMask())) & SLOWED_SCHOOLS) &&
                spellInfo->SpellFamilyName && spellInfo->SpellFamilyName != SPELLFAMILY_HUNTER &&
                spellInfo->DmgClass != SPELL_DAMAGE_CLASS_MELEE && spellInfo->DmgClass != SPELL_DAMAGE_CLASS_RANGED &&
                !(spell && spell->m_CastItem);
        }

        // the caster's Encumbered stacks: its penalty in percent (0: not an encumbered player)
        uint32 CasterPct(Unit const* caster)
        {
            Player const* player = caster ? caster->ToPlayer() : nullptr;
            Aura const* encumbered = player ? player->GetAura(ENCUMBERED) : nullptr;
            return encumbered ? encumbered->GetStackAmount() : 0;
        }

        // whole numbers: a channel's duration and its tick period grow by the same factor and the duration (a whole
        // number of periods) never rounds below its last tick
        int32 Stretched(int32 time, uint32 pct)
        {
            return int32(int64(time) * (100 + pct) / 100);
        }
    }

    void ModCastTime(Unit const* caster, SpellInfo const* spellInfo, Spell const* spell, int32& castTime)
    {
        if (castTime <= 0 || !Weighed(spellInfo, spell))
            return;
        if (uint32 const pct = CasterPct(caster))
            castTime = Stretched(castTime, pct);
    }

    void StretchChannel(Unit const* caster, SpellInfo const* spellInfo, int32& time)
    {
        if (time <= 0 || !spellInfo || !spellInfo->IsChanneled() || !Weighed(spellInfo, nullptr))
            return;
        bool ticks = false;
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
            if (spellInfo->Effects[i].Amplitude > 0)
                ticks = true;
        if (!ticks)
            return;
        if (uint32 const pct = CasterPct(caster))
            time = Stretched(time, pct);
    }

    float CostRelief(Unit const* caster, SpellInfo const* spellInfo, Spell const* spell, uint8 school)
    {
        // the aura only raised the slowed schools' costs; a spell it should weigh on keeps paying - in mana (energy and
        // rage costs are never raised)
        if (!spellInfo || school >= MAX_SPELL_SCHOOL || !((1u << school) & SLOWED_SCHOOLS) ||
            (Weighed(spellInfo, spell) && spellInfo->PowerType == POWER_MANA))
            return 0.0f;
        return CasterPct(caster) / 100.0f;
    }

    bool SkipsLineSpell(Player const* player, uint32 skillId, SpellInfo const* spell)
    {
        return s_classLines.count(skillId) && spell && !spell->IsPassive() && player->getClass() != CLASS_DEATH_KNIGHT &&
            Is(player);
    }

    uint32 AutoRangedSpell(Player const* player, uint32 spellId)
    {
        if (spellId != AUTO_THROW || !Is(player))
            return spellId;
        Item const* ranged = player->GetWeaponForAttack(RANGED_ATTACK, true);
        if (!ranged || ranged->GetTemplate()->Class != ITEM_CLASS_WEAPON)
            return spellId;
        auto const known = [player](uint32 id) { return player->HasSpell(id); };
        switch (ranged->GetTemplate()->SubClass)
        {
            case ITEM_SUBCLASS_WEAPON_BOW:
            case ITEM_SUBCLASS_WEAPON_GUN:
            case ITEM_SUBCLASS_WEAPON_CROSSBOW:
                return known(AUTO_SHOT) ? AUTO_SHOT : known(3018) ? 3018u : spellId;
            case ITEM_SUBCLASS_WEAPON_THROWN:
                return known(2764) ? 2764u : spellId;
            case ITEM_SUBCLASS_WEAPON_WAND:
                return known(5019) ? 5019u : spellId;
            default:
                return spellId;
        }
    }

    bool SkipsStartSkill(Player const* player, uint32 skillId)
    {
        return s_classLines.count(skillId) && player->getClass() != CLASS_DEATH_KNIGHT && Is(player);
    }

    bool Undead(Unit const* unit)
    {
        if (!unit)
            return false;
        if (Player const* player = unit->ToPlayer())
            return player->getRace(true) == RACE_UNDEAD_PLAYER || player->getClass() == CLASS_DEATH_KNIGHT;
        if (unit->IsNPCBot())
            return unit->GetRace() == RACE_UNDEAD_PLAYER || unit->ToCreature()->GetBotClass() == CLASS_DEATH_KNIGHT;
        return false;
    }

    void SyncUndeath(Player* player)
    {
        bool const undead = Undead(player);
        if (undead && !player->HasSpell(UNDEATH))
            player->learnSpell(UNDEATH);
        else if (!undead && player->HasSpell(UNDEATH))
            player->removeSpell(UNDEATH, SPEC_MASK_ALL, false);
    }
}
