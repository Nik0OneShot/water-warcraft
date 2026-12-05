/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Loot made at your level - see nikocraft_loot.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_loot.h"
#include "nikocraft_levels.h"
#include "nikocraft_scale.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "ItemEnchantmentMgr.h"
#include "ItemTemplate.h"
#include "Log.h"
#include "LootMgr.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QuestDef.h"
#include "StringFormat.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <memory>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
    bool s_enabled = true;
    uint32 s_step = 1;                          // copies at every level (2: every other level ...)
    constexpr char const* COPIES_FILE = "nikocraft_item_copies.txt";

    std::vector<uint32> s_bases;                            // slot -> the item
    std::unordered_map<uint32, uint32> s_slotOf;            // item -> slot
    std::shared_mutex s_madeLock;
    std::unordered_map<uint32, std::unique_ptr<ItemTemplate>> s_made;

    uint32 Cap()
    {
        return std::min<uint32>(NikoCraftLevels::Cap(), NikoCraftLoot::STRIDE);
    }

    // equipment worth a copy: a weapon or armor worn in a slot, common to epic, not a shirt or tabard, not already
    // scaling (heirlooms), not tied to a profession or a reputation
    bool Eligible(ItemTemplate const* t)
    {
        if (!t || (t->Class != ITEM_CLASS_WEAPON && t->Class != ITEM_CLASS_ARMOR) || !t->InventoryType)
            return false;
        if (t->InventoryType == INVTYPE_BODY || t->InventoryType == INVTYPE_TABARD || t->InventoryType == INVTYPE_BAG ||
            t->InventoryType == INVTYPE_AMMO || t->InventoryType == INVTYPE_QUIVER)
            return false;
        if (t->Quality < ITEM_QUALITY_NORMAL || t->Quality > ITEM_QUALITY_EPIC)
            return false;
        if (t->ScalingStatDistribution || t->RequiredSkill || t->RequiredReputationFaction || t->StartQuest)
            return false;
        return t->ItemId < NikoCraftLoot::COPY_BASE;
    }

    // the stat budget of an item level (RandPropPoints - the game's own points for random stats; the first column)
    double Budget(uint32 itemLevel, uint32 quality)
    {
        RandomPropertiesPointsEntry const* e = sRandomPropertiesPointsStore.LookupEntry(std::clamp<uint32>(itemLevel, 1, 300));
        if (!e)
            return double(std::max<uint32>(itemLevel, 1));
        uint32 const points = quality >= ITEM_QUALITY_EPIC ? e->EpicPropertiesPoints[0] : quality == ITEM_QUALITY_RARE ?
            e->RarePropertiesPoints[0] : e->UncommonPropertiesPoints[0];
        return points ? double(points) : double(std::max<uint32>(itemLevel, 1));
    }

    // the item level an item of this quality has when made for the level cap (what the level cap's rebalancing makes
    // an item from above the cap worth)
    uint32 CapItemLevel(uint32 quality)
    {
        static uint32 const lead[] = { 0, 0, 5, 10, 20, 20, 20, 20 };
        return Cap() + lead[std::min<uint32>(quality, 7)];
    }

    // the copy of `base` for `level`
    std::unique_ptr<ItemTemplate> Make(ItemTemplate const& base, uint32 entry, uint8 level)
    {
        auto t = std::make_unique<ItemTemplate>(base);
        t->ItemId = entry;
        uint32 const cap = Cap();
        // the levels the item was made for: an item from above the cap counts as one made for the cap (its stats were
        // brought down to that share by the level cap - nikocraft_levels.cpp)
        bool const aboveCap = base.RequiredLevel >= cap && base.ItemLevel > cap + 25;
        uint32 const baseItemLevel = aboveCap ? CapItemLevel(base.Quality) : std::max<uint32>(base.ItemLevel, 1);
        uint32 baseRequired = aboveCap ? cap : base.RequiredLevel;
        if (!baseRequired)
            baseRequired = uint32(std::max<int32>(1, int32(baseItemLevel) - 5));
        int32 const lead = std::clamp<int32>(int32(baseItemLevel) - int32(baseRequired), 0, 40);
        uint32 const itemLevel = uint32(std::max<int32>(1, int32(level) + lead));
        t->ItemLevel = itemLevel;
        t->RequiredLevel = level > 1 ? level : 0;
        // stats and damage by the stat budget, armor and block by the item level
        double const stat = std::clamp(Budget(itemLevel, base.Quality) / Budget(baseItemLevel, base.Quality), 0.02, 50.0);
        double const armor = std::clamp(double(itemLevel) / double(baseItemLevel), 0.02, 50.0);
        auto const scaled = [](int32 value, double by) -> int32 {
            if (!value)
                return 0;
            int32 const v = int32(std::lround(double(value) * by));
            return value > 0 ? std::max(1, v) : std::min(-1, v);
        };
        for (uint32 i = 0; i < MAX_ITEM_PROTO_STATS; ++i)
            t->ItemStat[i].ItemStatValue = scaled(base.ItemStat[i].ItemStatValue, stat);
        for (uint32 i = 0; i < MAX_ITEM_PROTO_DAMAGES; ++i)
        {
            t->Damage[i].DamageMin = std::max(base.Damage[i].DamageMin > 0.f ? 1.f : 0.f, float(base.Damage[i].DamageMin * stat));
            t->Damage[i].DamageMax = std::max(t->Damage[i].DamageMin, float(base.Damage[i].DamageMax * stat));
        }
        t->Armor = uint32(std::max<int32>(0, scaled(int32(base.Armor), armor)));
        // the bonus armor (ArmorDamageModifier, the part of Armor that armor percents leave alone) by the same share, never
        // above the armor: the game takes it off the armor unsigned - a copy's 145 armor less its base's 252 bonus wrapped
        // round to 4 billion, and its wearer had 0 armor (2026-12-02)
        if (base.ArmorDamageModifier > 0.f)
            t->ArmorDamageModifier = float(std::min<int32>(int32(t->Armor), scaled(int32(base.ArmorDamageModifier), armor)));
        t->Block = uint32(std::max<int32>(0, scaled(int32(base.Block), armor)));
        t->HolyRes = scaled(base.HolyRes, stat);
        t->FireRes = scaled(base.FireRes, stat);
        t->NatureRes = scaled(base.NatureRes, stat);
        t->FrostRes = scaled(base.FrostRes, stat);
        t->ShadowRes = scaled(base.ShadowRes, stat);
        t->ArcaneRes = scaled(base.ArcaneRes, stat);
        // its price at its new level (the money curve - nikocraft_scale.cpp)
        t->SellPrice = NikoCraftScale::MoneyAt(base.SellPrice, baseRequired, level);
        t->BuyPrice = int32(std::min<uint32>(NikoCraftScale::MoneyAt(uint32(std::max(0, base.BuyPrice)), baseRequired, level), INT32_MAX));
        t->InitializeQueryData();
        return t;
    }

    // the items that can drop or be a quest reward
    std::unordered_set<uint32> Droppable()
    {
        std::unordered_set<uint32> out;
        auto const add = [&out](char const* sql) {
            if (QueryResult result = WorldDatabase.Query(sql))
                do
                    out.insert((*result)[0].Get<uint32>());
                while (result->NextRow());
        };
        add("SELECT DISTINCT `Item` FROM `creature_loot_template` WHERE `Reference` = 0");
        add("SELECT DISTINCT `Item` FROM `reference_loot_template` WHERE `Reference` = 0");
        add("SELECT DISTINCT `Item` FROM `gameobject_loot_template` WHERE `Reference` = 0");
        add("SELECT DISTINCT `Item` FROM `item_loot_template` WHERE `Reference` = 0");
        // fishing, pickpocketing, loot a spell makes, mail sent with items, skinning: a few pieces of gear come only from these
        add("SELECT DISTINCT `Item` FROM `fishing_loot_template` WHERE `Reference` = 0");
        add("SELECT DISTINCT `Item` FROM `pickpocketing_loot_template` WHERE `Reference` = 0");
        add("SELECT DISTINCT `Item` FROM `spell_loot_template` WHERE `Reference` = 0");
        add("SELECT DISTINCT `Item` FROM `mail_loot_template` WHERE `Reference` = 0");
        add("SELECT DISTINCT `Item` FROM `skinning_loot_template` WHERE `Reference` = 0");
        for (auto const& [id, quest] : sObjectMgr->GetQuestTemplates())
        {
            for (uint32 i = 0; i < QUEST_REWARDS_COUNT; ++i)
                if (quest->RewardItemId[i])
                    out.insert(quest->RewardItemId[i]);
            for (uint32 i = 0; i < QUEST_REWARD_CHOICES_COUNT; ++i)
                if (quest->RewardChoiceItemId[i])
                    out.insert(quest->RewardChoiceItemId[i]);
        }
        return out;
    }
}

namespace NikoCraftLoot
{
    void LoadConfig()
    {
        s_enabled = sConfigMgr->GetOption<bool>("NikoCraft.Loot.Scale", true);
        s_step = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Loot.LevelStep", 1), 1, 10);
    }

    void OnStartup()
    {
        // the slots kept (a slot never changes: copies in bags, banks and mail keep meaning the same item)
        s_bases.clear();
        s_slotOf.clear();
        if (QueryResult result = WorldDatabase.Query("SELECT `base`, `slot` FROM `nikocraft_item_copies` ORDER BY `slot`"))
            do
            {
                uint32 const base = (*result)[0].Get<uint32>(), slot = (*result)[1].Get<uint32>();
                if (s_bases.size() <= slot)
                    s_bases.resize(slot + 1, 0);
                s_bases[slot] = base;
                s_slotOf[base] = slot;
            } while (result->NextRow());
        // new equipment that can drop: new slots
        std::unordered_set<uint32> const droppable = Droppable();
        std::vector<uint32> fresh;
        for (uint32 id : droppable)
            if (!s_slotOf.count(id) && Eligible(sObjectMgr->GetItemTemplate(id)))
                fresh.push_back(id);
        std::sort(fresh.begin(), fresh.end());
        if (!fresh.empty())
        {
            WorldDatabaseTransaction trans = WorldDatabase.BeginTransaction();
            std::string values;
            uint32 inBatch = 0;
            for (uint32 id : fresh)
            {
                uint32 const slot = uint32(s_bases.size());
                s_bases.push_back(id);
                s_slotOf[id] = slot;
                values += Acore::StringFormat("{}({}, {})", values.empty() ? "" : ", ", id, slot);
                if (++inBatch == 500)
                {
                    trans->Append("INSERT INTO `nikocraft_item_copies` (`base`, `slot`) VALUES " + values);
                    values.clear();
                    inBatch = 0;
                }
            }
            if (!values.empty())
                trans->Append("INSERT INTO `nikocraft_item_copies` (`base`, `slot`) VALUES " + values);
            WorldDatabase.CommitTransaction(trans);
        }
        // for the client patch: which item each slot copies, and the levels copies are made at
        std::ofstream out(COPIES_FILE, std::ios::trunc);
        if (out)
        {
            out << "# NikoCraft loot made at your level (sylcore nikocraft_loot.cpp): a copy of each item for each level, id = "
                << COPY_BASE << " + slot * " << STRIDE << " + level - 1. tools/client-patch/build.py adds them to Item.dbc.\n";
            out << "levels";
            for (uint32 level = 1; level <= Cap(); ++level)
                if (level == 1 || level % s_step == 0)
                    out << '\t' << level;
            out << '\n';
            for (uint32 slot = 0; slot < s_bases.size(); ++slot)
                if (s_bases[slot])
                    out << s_bases[slot] << '\t' << slot << '\n';
        }
        LOG_INFO("server.loading", ">> NikoCraft loot at your level: {} items with copies ({} new), up to level {}, {} written",
            s_bases.size(), fresh.size(), Cap(), COPIES_FILE);
    }

    bool Enabled() { return s_enabled; }

    bool IsCopy(uint32 entry)
    {
        return entry >= COPY_BASE && (entry - COPY_BASE) / STRIDE < s_bases.size();
    }

    uint32 BaseOf(uint32 entry)
    {
        return IsCopy(entry) ? s_bases[(entry - COPY_BASE) / STRIDE] : entry;
    }

    uint8 LevelOf(uint32 entry)
    {
        return IsCopy(entry) ? uint8((entry - COPY_BASE) % STRIDE + 1) : 0;
    }

    uint32 CopyFor(uint32 itemId, uint8 level)
    {
        if (!s_enabled || !level)
            return 0;
        uint32 const base = BaseOf(itemId);
        auto const it = s_slotOf.find(base);
        if (it == s_slotOf.end())
            return 0;
        uint32 l = std::min<uint32>(level, Cap());
        if (s_step > 1 && l > 1)
            l = std::max<uint32>(1, l - l % s_step);
        return COPY_BASE + it->second * STRIDE + l - 1;
    }

    uint32 ForPlayer(Player const* player, uint32 itemId)
    {
        if (!itemId || !s_enabled || !NikoCraftScale::Scaled(player))
            return itemId;
        uint32 const copy = CopyFor(itemId, player->GetLevel());
        return copy ? copy : itemId;
    }

    ItemTemplate const* CopyTemplate(uint32 entry)
    {
        if (!IsCopy(entry))
            return nullptr;
        {
            std::shared_lock lock(s_madeLock);
            auto const it = s_made.find(entry);
            if (it != s_made.end())
                return it->second.get();
        }
        uint8 const level = LevelOf(entry);
        ItemTemplate const* base = sObjectMgr->GetItemTemplate(BaseOf(entry));
        if (!base || !level || level > Cap())
            return nullptr;
        std::unique_ptr<ItemTemplate> made = Make(*base, entry, level);
        std::unique_lock lock(s_madeLock);
        auto const [it, added] = s_made.emplace(entry, std::move(made));
        return it->second.get();
    }

    void OnLootFilled(Loot* loot, Player* owner)
    {
        if (!loot || !s_enabled || !NikoCraftScale::Scaled(owner))
            return;
        for (LootItem& item : loot->items)
        {
            uint32 const copy = ForPlayer(owner, item.itemid);
            if (copy == item.itemid || !CopyTemplate(copy))
                continue;
            item.itemid = copy;
            item.randomSuffix = GenerateEnchSuffixFactor(copy);
        }
    }

    uint32 Slots() { return uint32(s_bases.size()); }

    uint32 CopiesMade()
    {
        std::shared_lock lock(s_madeLock);
        return uint32(s_made.size());
    }
}
