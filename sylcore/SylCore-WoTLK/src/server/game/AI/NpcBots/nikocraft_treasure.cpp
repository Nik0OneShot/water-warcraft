/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Treasure - see nikocraft_treasure.h (docs/TREASURE.md in the repack).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_treasure.h"
#include "nikocraft_loot.h"
#include "AchievementMgr.h"
#include "Bag.h"
#include "Chat.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "GameTime.h"
#include "Item.h"
#include "ItemEnchantmentMgr.h"
#include "Log.h"
#include "LootMgr.h"
#include "Mail.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "StringFormat.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
    constexpr std::string_view PREFIX = "NCTR";
    constexpr uint32 HINT_TICK = 500;               // ms between looks for one
    // the treasure sense: how near the nearest minichest it can open is, in bands up to its hearing
    constexpr float BANDS[] = { 10.f, 25.f, 50.f, 100.f, 200.f };
    constexpr float BAND_SLACK = 1.15f;             // out past a band by this much before it counts as left (no flicker)
    constexpr float COMPASS[4] = { 25.f, 50.f, 100.f, 200.f };   // yards a minichest is heard from, by compass rank
    constexpr uint32 SOUND_OPEN = 12891;            // AchievementSound
    constexpr uint32 SOUND_HINT = 120;              // LOOTWINDOWCOINSOUND: the coin sound of looting gold (short, soft)
    constexpr uint32 BAG_CHANCE = 30;               // % a minichest has a bag in it

    std::atomic<bool> s_on{ true };
    std::atomic<uint32> s_refillDays{ 7 }, s_levelPct{ 100 }, s_shards{ 50 };

    struct Chest
    {
        ObjectGuid::LowType guid = 0;
        uint32 map = 0, zone = 0;
        float x = 0.f, y = 0.f, z = 0.f;
    };
    std::vector<Chest> s_chests;                    // set at startup, read after
    std::unordered_map<ObjectGuid::LowType, size_t> s_chestIndex;
    std::map<uint32, uint32> s_zoneTotals;          // zone -> minichests
    std::map<uint32, std::vector<uint32>> s_gear;   // required level -> rare and epic gear (obtainable)
    std::unordered_map<uint32, std::vector<uint32>> s_instanceLoot;   // a dungeon's or raid's map -> its own loot
    // a minichest's gear: each expansion's dungeon loot - rare and epic gear its dungeons drop -, and every raid's own
    // loot, never given
    std::array<std::vector<uint32>, 3> s_dungeonGear;
    std::unordered_set<uint32> s_raidLoot;
    std::unordered_map<uint32, uint8> s_chestKind;  // a minichest's map -> 0 continent, 1 dungeon, 2 raid
    std::vector<uint32> s_bags;                     // bags a minichest may hold

    struct CharData
    {
        uint32 talents = 0, perks = 0, compass = 0;
        bool bottomless = false;
        std::unordered_map<ObjectGuid::LowType, uint32> opened;     // chest -> when (unix time)
        std::unordered_map<ObjectGuid::LowType, uint32> hinted;     // chest -> when first sensed
        uint32 acc = 0;
        ObjectGuid::LowType senseChest = 0;         // the one it senses, and how near (a band; 0: none)
        uint32 senseBand = 0;
    };
    std::shared_mutex s_lock;
    std::unordered_map<ObjectGuid::LowType, CharData> s_chars;
    std::unordered_set<ObjectGuid::LowType> s_taken;   // Bottomless items taken out (its row's delete may still be on its way)

    // the self test: the last minichest's treasure
    std::mutex s_testLock;
    std::string s_lastGot;
    std::vector<uint32> s_lastGiven;

    struct Offer
    {
        uint8 id;
        char const* name;
        char const* what;
    };
    Offer const OFFERS[] = {
        { 1, "5 Talent Points", "Five more talent points, past the 100 your levels give" },
        { 2, "500 Skill Points", "Five hundred more skill (perk) points" },
        { 3, "Bottomless Bag", "Everything you can't carry goes in here, and stays - right-click it to open it anywhere" },
        { 4, "Glimmerweave Bag", "A 36-slot bag, the biggest there is" },
        { 5, "Treasure Compass", "Hear minichests from further away" },
        { 6, "Reins of the Swift Spectral Tiger", "A mount for treasure hunters" },
        { 7, "Tabard of Flame", "A tabard for treasure hunters" },
        { 8, "Title: the Treasure Hunter", "\"<name> the Treasure Hunter\"" },
    };
    constexpr uint32 COMPASS_PRICES[3] = { 75, 150, 300 };
    // the prices: talent points 500 for five (the same every time), skill points 200 for 500, the
    // Glimmerweave Bag 250
    constexpr uint32 TALENT_PRICE = 500, TALENT_POINTS = 5;
    constexpr uint32 PERK_PRICE = 200, PERK_POINTS = 500;
    constexpr uint32 BOTTOMLESS_PRICE = 500, GLIMMERWEAVE_PRICE = 250, MOUNT_PRICE = 300, TABARD_PRICE = 100, TITLE_PRICE = 150;

    // an offer's price (its next compass rank's, for the compass)
    uint32 Price(uint8 id, uint32 compass)
    {
        switch (id)
        {
            case 1: return TALENT_PRICE;
            case 2: return PERK_PRICE;
            case 3: return BOTTOMLESS_PRICE;
            case 4: return GLIMMERWEAVE_PRICE;
            case 5: return compass < 3 ? COMPASS_PRICES[compass] : 0;
            case 6: return MOUNT_PRICE;
            case 7: return TABARD_PRICE;
            case 8: return TITLE_PRICE;
        }
        return 0;
    }

    uint32 Now()
    {
        return uint32(GameTime::GetGameTime().count());
    }

    uint32 RefillSecs()
    {
        return s_refillDays.load() * 86400;
    }

    void Send(Player* player, std::string const& body)
    {
        if (!player || !player->GetSession())
            return;
        std::string msg = std::string(PREFIX) + "\t" + body;
        if (msg.size() > 254)
            msg.resize(254);
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player, player, msg);
        player->SendDirectMessage(&data);
    }

    void Say(Player* player, std::string const& text)
    {
        if (player && player->GetSession())
            ChatHandler(player->GetSession()).SendSysMessage(text);
    }

    void PlaySound(Player* player, uint32 sound)
    {
        WorldPacket data(SMSG_PLAY_SOUND, 4);
        data << uint32(sound);
        player->SendDirectMessage(&data);
    }

    uint32 Shards(Player const* player)
    {
        return player->GetItemCount(NikoCraftTreasure::ITEM_GLIMMERSHARD, false);
    }

    bool AtCap(Player const* player)
    {
        return player->GetLevel() >= sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL);
    }

    CharData LoadChar(ObjectGuid::LowType guid)
    {
        CharData d;
        if (QueryResult r = CharacterDatabase.Query("SELECT `talents`, `perks`, `compass`, `bottomless` FROM `nikocraft_treasure_char` WHERE `guid` = {}", guid))
        {
            Field* f = r->Fetch();
            d.talents = f[0].Get<uint32>();
            d.perks = f[1].Get<uint32>();
            d.compass = std::min<uint32>(f[2].Get<uint8>(), 3);
            d.bottomless = f[3].Get<uint8>() != 0;
        }
        if (QueryResult r = CharacterDatabase.Query("SELECT `chest`, `opened` FROM `nikocraft_minichest_opened` WHERE `guid` = {}", guid))
            do
                d.opened[r->Fetch()[0].Get<uint32>()] = r->Fetch()[1].Get<uint32>();
            while (r->NextRow());
        return d;
    }

    // its data, loaded if it isn't yet: the talent points are counted while the character loads (before the login
    // hook) - without the bought ones then, talents spent with them would be reset
    template <typename F>
    auto WithChar(Player const* player, F f)
    {
        ObjectGuid::LowType const guid = player->GetGUID().GetCounter();
        {
            std::shared_lock lock(s_lock);
            auto const it = s_chars.find(guid);
            if (it != s_chars.end())
                return f(it->second);
        }
        CharData d = LoadChar(guid);
        std::unique_lock lock(s_lock);
        auto const it = s_chars.emplace(guid, std::move(d)).first;
        return f(it->second);
    }

    uint32 BandBelow(uint32 band)
    {
        uint32 below = band;
        for (float b : BANDS)
            if (uint32(b) < band)
                below = uint32(b);
        return below;
    }

    void SaveChar(ObjectGuid::LowType guid, CharData const& d)
    {
        CharacterDatabase.Execute("REPLACE INTO `nikocraft_treasure_char` (`guid`, `talents`, `perks`, `compass`, `bottomless`) "
            "VALUES ({}, {}, {}, {}, {})", guid, d.talents, d.perks, d.compass, d.bottomless ? 1 : 0);
    }

    // ---- the Bottomless Bag: items kept as they are (item_instance), listed in nikocraft_bottomless
    void KeepItem(Player* player, Item* item, CharacterDatabaseTransaction trans)
    {
        // out of the player's save queue first: an item made for it with a random enchantment went in (Item::CreateItem,
        // SetItemRandomProperties), saving it here leaves it there, and it's deleted right after - the next save of the
        // player read a deleted item (the worldserver crashed on loot going into a full bag's Bottomless Bag)
        item->RemoveFromUpdateQueueOf(player);
        if (item->GetState() == ITEM_UNCHANGED)
            item->FSetState(ITEM_CHANGED);
        item->SetOwnerGUID(player->GetGUID());
        item->SaveToDB(trans);
        trans->Append("REPLACE INTO `nikocraft_bottomless` (`item`, `owner`, `entry`, `count`, `stored`) VALUES ({}, {}, {}, {}, {})",
            item->GetGUID().GetCounter(), player->GetGUID().GetCounter(), item->GetEntry(), item->GetCount(), Now());
    }

    // an item made for the player: into its bags, else the Bottomless Bag, else the mail
    void Give(Player* player, uint32 entry, uint32 count, std::vector<std::string>& got)
    {
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(entry);
        if (!proto || !count)
            return;
        if (entry != NikoCraftTreasure::ITEM_GLIMMERSHARD)
        {
            std::lock_guard<std::mutex> lock(s_testLock);
            s_lastGiven.push_back(entry);
        }
        int32 const random = Item::GenerateItemRandomPropertyId(entry);
        ItemPosCountVec dest;
        if (player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, entry, count) == EQUIP_ERR_OK)
        {
            if (Item* item = player->StoreNewItem(dest, entry, true, random))
                player->SendNewItem(item, count, true, false, true);
        }
        else if (NikoCraftTreasure::TakesOverflow(player))
            NikoCraftTreasure::StoreNew(player, entry, count, random);
        else
        {
            CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
            MailDraft draft("A minichest's treasure", "Your bags were full - here is the rest of what you found.");
            if (Item* item = Item::CreateItem(entry, count, player))
            {
                item->SetItemRandomProperties(random);
                item->RemoveFromUpdateQueueOf(player);  // (the mail has it now, not the bags: no save of the bags touches it)
                item->SaveToDB(trans);
                draft.AddItem(item);
            }
            draft.SendMailTo(trans, MailReceiver(player), MailSender(MAIL_NORMAL, 0, MAIL_STATIONERY_GM), MAIL_CHECK_MASK_COPIED);
            CharacterDatabase.CommitTransaction(trans);
            got.push_back("(in your mail: your bags were full)");
        }
        got.push_back(count > 1 ? Acore::StringFormat("{} x{}", proto->Name1, count) : proto->Name1);
    }

    // the expansion a map is of: Kalimdor and the Eastern Kingdoms (and their dungeons) vanilla, Outland and the
    // Burning Crusade's own (the blood elves' and draenei's isles too) the Burning Crusade, Northrend Wrath
    uint8 ExpansionOf(uint32 mapId)
    {
        MapEntry const* m = sMapStore.LookupEntry(mapId);
        return m ? uint8(std::min<uint32>(m->Expansion(), 2)) : 0;
    }

    // a minichest's gear: from its expansion's dungeon loot only - a piece usable at the level and made for about it (5
    // levels under at most) as it is, an epic one time in five when there is one; else any of them made for the level
    // (its level copy: the Burning Crusade's and Wrath's own below their levels)
    uint32 DungeonGear(uint8 level, uint8 exp)
    {
        std::vector<uint32> const& pool = s_dungeonGear[std::min<uint8>(exp, 2)];
        if (pool.empty())
            return 0;
        std::vector<uint32> fitting, epics;
        for (uint32 e : pool)
            if (ItemTemplate const* p = sObjectMgr->GetItemTemplate(e))
                if (p->RequiredLevel <= level && p->RequiredLevel + 5 >= level)
                {
                    fitting.push_back(e);
                    if (p->Quality == ITEM_QUALITY_EPIC)
                        epics.push_back(e);
                }
        if (!fitting.empty())
            return !epics.empty() && urand(1, 5) == 1 ? epics[urand(0, epics.size() - 1)] : fitting[urand(0, fitting.size() - 1)];
        for (uint32 tries = 0; tries < 40; ++tries)
            if (uint32 const fitted = NikoCraftTreasure::FitToLevel(pool[urand(0, pool.size() - 1)], level))
                return fitted;
        return 0;
    }

    uint32 RandomGear(uint8 level)
    {
        std::vector<uint32> pool;
        for (auto it = s_gear.lower_bound(level > 5 ? level - 5 : 1); it != s_gear.end() && it->first <= level; ++it)
            for (uint32 e : it->second)
                if (!s_raidLoot.count(e))          // (no raid's loot, ever)
                    pool.push_back(e);
        if (pool.empty())
            for (auto it = s_gear.begin(); it != s_gear.end() && it->first <= std::max<uint8>(level, 10); ++it)
                pool.insert(pool.end(), it->second.begin(), it->second.end());
        if (pool.empty())
            return 0;
        // an epic one time in five, when there is one
        std::vector<uint32> epics;
        for (uint32 e : pool)
            if (ItemTemplate const* p = sObjectMgr->GetItemTemplate(e))
                if (p->Quality == ITEM_QUALITY_EPIC)
                    epics.push_back(e);
        if (!epics.empty() && urand(1, 5) == 1)
            return epics[urand(0, epics.size() - 1)];
        return pool[urand(0, pool.size() - 1)];
    }

    void CheckAchievements(Player* player, size_t found)
    {
        struct Step { uint32 id; size_t need; uint32 shards; };
        Step const steps[] = { { NikoCraftTreasure::ACHIEVEMENT_SEEKER, 10, 50 }, { NikoCraftTreasure::ACHIEVEMENT_HUNTER, 50, 150 },
            { NikoCraftTreasure::ACHIEVEMENT_HOARD, s_chests.size(), 500 } };
        for (Step const& s : steps)
        {
            if (!s.need || found < s.need || player->HasAchieved(s.id))
                continue;
            if (AchievementEntry const* a = sAchievementStore.LookupEntry(s.id))
            {
                player->CompletedAchievement(a);
                std::vector<std::string> got;
                Give(player, NikoCraftTreasure::ITEM_GLIMMERSHARD, s.shards, got);
            }
        }
    }

    // a minichest opened: its treasure
    void Reward(Player* player, size_t found, bool firstFind)
    {
        uint8 const level = player->GetLevel();
        std::vector<std::string> got;
        {
            std::lock_guard<std::mutex> lock(s_testLock);
            s_lastGiven.clear();
        }
        uint32 gold = uint32(level) * uint32(level) * 300;
        if (!AtCap(player))
        {
            uint32 const xp = player->GetUInt32Value(PLAYER_NEXT_LEVEL_XP) * s_levelPct.load() / 100;
            player->GiveXP(xp, nullptr);
            got.push_back(Acore::StringFormat("{} experience", xp));
        }
        else
            gold *= 2;                              // at the cap: gold in the experience's place
        player->ModifyMoney(int32(gold));
        got.push_back(Acore::StringFormat("{}g {}s", gold / 10000, gold % 10000 / 100));
        // its gear: its expansion's dungeon loot (the old pool of everything that drops - raids' bar - only if that has none)
        uint8 const exp = ExpansionOf(player->GetMapId());
        for (uint32 n = urand(1, 3); n; --n)
            if (uint32 const entry = s_dungeonGear[exp].empty() ? RandomGear(level) : DungeonGear(level, exp))
                Give(player, entry, 1, got);
        // a bag it can use at its level
        if (urand(1, 100) <= BAG_CHANCE)
        {
            std::vector<uint32> usable;
            for (uint32 bag : s_bags)
                if (ItemTemplate const* p = sObjectMgr->GetItemTemplate(bag))
                    if (p->RequiredLevel <= level)
                        usable.push_back(bag);
            if (!usable.empty())
                Give(player, usable[urand(0, usable.size() - 1)], 1, got);
        }
        // in a dungeon or raid: pieces of its own loot besides, made for the character's level - its gear copied at that
        // level, the rest only if usable at it
        // - a raid's from its expansion's dungeons instead: a minichest never gives raid loot
        MapEntry const* here = sMapStore.LookupEntry(player->GetMapId());
        auto const own = s_instanceLoot.find(player->GetMapId());
        if (here && here->IsRaid())
        {
            for (uint32 n = 0; n < NikoCraftTreasure::INSTANCE_LOOT_PIECES; ++n)
                if (uint32 const entry = DungeonGear(level, exp))
                    Give(player, entry, 1, got);
        }
        else if (own != s_instanceLoot.end() && !own->second.empty())
            for (uint32 n = 0; n < NikoCraftTreasure::INSTANCE_LOOT_PIECES; ++n)
                for (uint32 tries = 0; tries < 30; ++tries)
                {
                    uint32 const pick = own->second[urand(0, own->second.size() - 1)];
                    if (s_raidLoot.count(pick))
                        continue;
                    if (uint32 const fitted = NikoCraftTreasure::FitToLevel(pick, level))
                    {
                        Give(player, fitted, 1, got);
                        break;
                    }
                }
        Give(player, NikoCraftTreasure::ITEM_GLIMMERSHARD, s_shards.load(), got);     // always the same

        std::string list;
        for (std::string const& g : got)
            list += (list.empty() ? "" : ", ") + g;
        {
            std::lock_guard<std::mutex> lock(s_testLock);
            s_lastGot = list;
        }
        ChatHandler(player->GetSession()).SendNotification(std::string_view("Minichest found!"));   // the middle of the screen
        Say(player, Acore::StringFormat("|cffffd200Minichest found!|r {} ({} of {} found{})", list, found, s_chests.size(),
            firstFind ? "" : " - it had refilled"));
        PlaySound(player, SOUND_OPEN);
        CheckAchievements(player, found);
    }

    // its state for the shop: Glimmershards, purchases, what each offer costs and whether it can be bought
    void SendState(Player* player)
    {
        CharData d;
        {
            std::shared_lock lock(s_lock);
            auto const it = s_chars.find(player->GetGUID().GetCounter());
            if (it != s_chars.end())
                d = it->second;
        }
        size_t opened = 0;
        for (auto const& [c, at] : d.opened)
            opened += s_chestIndex.count(c);
        Send(player, Acore::StringFormat("S{}\t{}\t{}\t{}\t{}\t{}\t{}", Shards(player), d.talents, d.perks, d.compass, d.bottomless ? 1 : 0,
            opened, s_chests.size()));
        for (Offer const& o : OFFERS)
        {
            uint32 const price = Price(o.id, d.compass);
            bool can = true;
            std::string name = o.name;
            switch (o.id)
            {
                case 3: can = !d.bottomless; break;
                case 5:
                    can = d.compass < 3;
                    name = Acore::StringFormat("{} (rank {} of 3: {} yards)", o.name, std::min<uint32>(d.compass + 1, 3),
                        uint32(COMPASS[std::min<uint32>(d.compass + 1, 3)]));
                    break;
                case 6: can = !player->HasItemCount(NikoCraftTreasure::ITEM_MOUNT, 1, true) && !player->HasSpell(42777); break;
                case 7: can = !player->HasItemCount(NikoCraftTreasure::ITEM_TABARD, 1, true); break;
                case 8:
                    if (CharTitlesEntry const* t = sCharTitlesStore.LookupEntry(NikoCraftTreasure::TITLE_TREASURE_HUNTER))
                        can = !player->HasTitle(t);
                    break;
            }
            Send(player, Acore::StringFormat("I{}\t{}\t{}\t{}\t{}", o.id, price, can ? 1 : 0, name, o.what));
        }
        // the minichests by zone: how many there are, how many it found
        std::map<uint32, uint32> found;
        for (auto const& [chest, at] : d.opened)
        {
            auto const it = s_chestIndex.find(chest);
            if (it != s_chestIndex.end())
                ++found[s_chests[it->second].zone];
        }
        for (auto const& [zone, total] : s_zoneTotals)
        {
            AreaTableEntry const* area = sAreaTableStore.LookupEntry(zone);
            Send(player, Acore::StringFormat("Z{}\t{}\t{}\t{}", zone, area ? area->area_name[0] : "?", found[zone], total));
        }
        Send(player, "z");
    }

    std::string Buy(Player* player, uint8 id)
    {
        Offer const* offer = nullptr;
        for (Offer const& o : OFFERS)
            if (o.id == id)
                offer = &o;
        if (!offer)
            return "There is no such offer.";
        ObjectGuid::LowType const guid = player->GetGUID().GetCounter();
        uint32 compass = 0;
        bool bottomless = false;
        {
            std::shared_lock lock(s_lock);
            auto const it = s_chars.find(guid);
            if (it == s_chars.end())
                return "Your treasure isn't loaded - log in again.";
            compass = it->second.compass;
            bottomless = it->second.bottomless;
        }
        uint32 const price = Price(id, compass);
        CharTitlesEntry const* title = sCharTitlesStore.LookupEntry(NikoCraftTreasure::TITLE_TREASURE_HUNTER);
        switch (id)
        {
            case 3: if (bottomless) return "You have the Bottomless Bag."; break;
            case 5: if (compass >= 3) return "Your Treasure Compass is at its best."; break;
            case 6: if (player->HasItemCount(NikoCraftTreasure::ITEM_MOUNT, 1, true) || player->HasSpell(42777)) return "You have it."; break;
            case 7: if (player->HasItemCount(NikoCraftTreasure::ITEM_TABARD, 1, true)) return "You have it."; break;
            case 8: if (!title) return "The title isn't there."; if (player->HasTitle(title)) return "You have it."; break;
        }
        if (Shards(player) < price)
            return Acore::StringFormat("{} costs {} Glimmershards - you have {}.", offer->name, price, Shards(player));
        // an item it buys must fit first
        uint32 const item = id == 3 ? NikoCraftTreasure::ITEM_BOTTOMLESS_BAG : id == 4 ? NikoCraftTreasure::ITEM_GLIMMERWEAVE_BAG :
            id == 6 ? NikoCraftTreasure::ITEM_MOUNT : id == 7 ? NikoCraftTreasure::ITEM_TABARD : 0;
        ItemPosCountVec dest;
        if (item && player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, item, 1) != EQUIP_ERR_OK)
            return "Make room in your bags first.";
        player->DestroyItemCount(NikoCraftTreasure::ITEM_GLIMMERSHARD, price, true);
        if (item)
            if (Item* it = player->StoreNewItem(dest, item, true, Item::GenerateItemRandomPropertyId(item)))
                player->SendNewItem(it, 1, true, false, true);
        CharData d;
        {
            std::unique_lock lock(s_lock);
            CharData& c = s_chars[guid];
            if (id == 1)
                c.talents += TALENT_POINTS;
            else if (id == 2)
                c.perks += PERK_POINTS;
            else if (id == 3)
                c.bottomless = true;
            else if (id == 5)
                ++c.compass;
            d = c;
        }
        SaveChar(guid, d);
        if (id == 1)
        {
            player->InitTalentForLevel();           // the free points again, the bought ones with them
            player->SendTalentsInfoData(false);
        }
        if (id == 8 && title)
            player->SetTitle(title);
        return "";
    }

    void SendBottomless(Player* player)
    {
        QueryResult result = CharacterDatabase.Query("SELECT `item`, `entry`, `count` FROM `nikocraft_bottomless` WHERE `owner` = {} "
            "ORDER BY `stored` DESC LIMIT 400", player->GetGUID().GetCounter());
        if (result)
            do
            {
                Field* f = result->Fetch();
                Send(player, Acore::StringFormat("E{}\t{}\t{}", f[0].Get<uint32>(), f[1].Get<uint32>(), f[2].Get<uint32>()));
            } while (result->NextRow());
        Send(player, "e");
    }

    std::string Deposit(Player* player, uint8 bag, uint8 slot)
    {
        if (!NikoCraftTreasure::TakesOverflow(player))
            return "You have no Bottomless Bag.";
        Item* item = player->GetItemByPos(bag, slot);
        if (!item)
            return "There is nothing there.";
        if (item->GetEntry() == NikoCraftTreasure::ITEM_BOTTOMLESS_BAG || item->IsEquipped() || player->IsBankPos(bag, slot))
            return "That can't go in.";
        if (Bag const* b = item->ToBag())
            if (!b->IsEmpty())
                return "Empty that bag first.";
        if (item->IsNotEmptyBag() || item->GetTemplate()->Class == ITEM_CLASS_QUEST)
            return "That can't go in.";
        {
            std::unique_lock lock(s_lock);
            s_taken.erase(item->GetGUID().GetCounter());
        }
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        player->MoveItemFromInventory(bag, slot, true);
        item->DeleteFromInventoryDB(trans);
        KeepItem(player, item, trans);
        player->SaveInventoryAndGoldToDB(trans);
        CharacterDatabase.CommitTransaction(trans);
        delete item;
        return "";
    }

    std::string Withdraw(Player* player, ObjectGuid::LowType itemGuid)
    {
        {
            std::shared_lock lock(s_lock);
            if (s_taken.count(itemGuid))
                return "You took that out already.";
        }
        QueryResult own = CharacterDatabase.Query("SELECT `entry` FROM `nikocraft_bottomless` WHERE `item` = {} AND `owner` = {}", itemGuid,
            player->GetGUID().GetCounter());
        if (!own)
            return "It isn't in your Bottomless Bag.";
        uint32 const entry = own->Fetch()[0].Get<uint32>();
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(entry);
        QueryResult result = CharacterDatabase.Query("SELECT `creatorGuid`, `giftCreatorGuid`, `count`, `duration`, `charges`, `flags`, "
            "`enchantments`, `randomPropertyId`, `durability`, `playedTime`, `text` FROM `item_instance` WHERE `guid` = {}", itemGuid);
        if (!proto || !result)
        {
            CharacterDatabase.Execute("DELETE FROM `nikocraft_bottomless` WHERE `item` = {}", itemGuid);
            return "That item is gone.";
        }
        Item* item = NewItemOrBag(proto);
        if (!item->LoadFromDB(itemGuid, player->GetGUID(), result->Fetch(), entry))
        {
            delete item;
            return "That item couldn't be loaded.";
        }
        ItemPosCountVec dest;
        if (player->CanStoreItem(NULL_BAG, NULL_SLOT, dest, item, false) != EQUIP_ERR_OK)
        {
            delete item;
            return "Your bags are full.";
        }
        {
            std::unique_lock lock(s_lock);
            s_taken.insert(itemGuid);
        }
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        trans->Append("DELETE FROM `nikocraft_bottomless` WHERE `item` = {}", itemGuid);
        item->SetState(ITEM_UNCHANGED);
        player->MoveItemToInventory(dest, item, true);
        player->SaveInventoryAndGoldToDB(trans);
        CharacterDatabase.CommitTransaction(trans);
        return "";
    }

    // its weekly refill: it was opened by this character less than a week ago
    bool Recent(CharData const& d, ObjectGuid::LowType chest, uint32 now)
    {
        auto const it = d.opened.find(chest);
        return it != d.opened.end() && now - it->second < RefillSecs();
    }

    void Open(Player* player, GameObject* go)
    {
        if (!s_on || !player || !go)
            return;
        ObjectGuid::LowType const chest = go->GetSpawnId();
        uint32 const now = Now();
        size_t found = 0;
        bool first = false;
        {
            std::unique_lock lock(s_lock);
            auto const it = s_chars.find(player->GetGUID().GetCounter());
            if (it == s_chars.end())
                return;
            CharData& d = it->second;
            if (Recent(d, chest, now))
            {
                uint32 const left = d.opened[chest] + RefillSecs() - now;
                Say(player, Acore::StringFormat("This minichest is empty. It refills in {} day(s), {} hour(s).", left / 86400, left % 86400 / 3600));
                return;
            }
            first = !d.opened.count(chest);
            d.opened[chest] = now;
            for (auto const& [c, at] : d.opened)
                found += s_chestIndex.count(c);
        }
        CharacterDatabase.Execute("REPLACE INTO `nikocraft_minichest_opened` (`guid`, `chest`, `opened`) VALUES ({}, {}, {})",
            player->GetGUID().GetCounter(), chest, now);
        // its lid opens, then it is gone for this player (it refills a week on)
        go->SetGoState(GO_STATE_ACTIVE);
        ObjectGuid const goGuid = go->GetGUID();
        go->m_Events.AddEventAtOffset([go, goGuid]() {
            if (go->GetGUID() != goGuid)
                return;
            go->SetGoState(GO_STATE_READY);
            go->UpdateObjectVisibility();
        }, 2500ms);
        Reward(player, found, first);
    }

    class MinichestGameObjectAI : public GameObjectAI
    {
    public:
        explicit MinichestGameObjectAI(GameObject* go) : GameObjectAI(go) { }

        // on the ground where it stands (its spot is a mining vein's, a step off)
        void InitializeAI() override
        {
            if (Map* map = me->GetMap())
            {
                float const z = map->GetHeight(me->GetPhaseMask(), me->GetPositionX(), me->GetPositionY(), me->GetPositionZ() + 2.f, true, 6.f);
                if (z > INVALID_HEIGHT && std::fabs(z - me->GetPositionZ()) < 4.f)
                    me->Relocate(me->GetPositionX(), me->GetPositionY(), z, me->GetOrientation());
            }
        }

        bool CanBeSeen(Player const* seer) override
        {
            if (!s_on || !seer)
                return true;
            std::shared_lock lock(s_lock);
            auto const it = s_chars.find(seer->GetGUID().GetCounter());
            return it == s_chars.end() || !Recent(it->second, me->GetSpawnId(), Now());
        }

        bool GossipHello(Player* player, bool reportUse) override
        {
            if (reportUse)                          // the client's second word about the same click
                return false;
            Open(player, me);
            return true;
        }
    };
}

namespace NikoCraftTreasure
{
    void LoadConfig()
    {
        s_on = sConfigMgr->GetOption<bool>("NikoCraft.Treasure.Enable", true);
        s_refillDays = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Treasure.RefillDays", 7), 1, 365);
        s_levelPct = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Treasure.LevelXpPct", 100), 1000);
        s_shards = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Treasure.Shards", 50), 10000);
    }

    void OnStartup()
    {
        s_chests.clear();
        s_chestIndex.clear();
        s_zoneTotals.clear();
        if (QueryResult r = WorldDatabase.Query("SELECT `guid`, `map`, `zoneId`, `position_x`, `position_y`, `position_z` FROM `gameobject` WHERE `id` = {}",
            GO_MINICHEST))
            do
            {
                Field* f = r->Fetch();
                Chest c;
                c.guid = f[0].Get<uint32>();
                c.map = f[1].Get<uint16>();
                c.zone = f[2].Get<uint16>();
                c.x = f[3].Get<float>();
                c.y = f[4].Get<float>();
                c.z = f[5].Get<float>();
                s_chestIndex[c.guid] = s_chests.size();
                s_chests.push_back(c);
                ++s_zoneTotals[c.zone];
            } while (r->NextRow());
        s_chestKind.clear();
        for (Chest const& c : s_chests)
            if (MapEntry const* m = sMapStore.LookupEntry(c.map))
                s_chestKind[c.map] = m->IsRaid() ? 2 : m->IsDungeon() ? 1 : 0;
        // each dungeon's and raid's own loot (tools/treasure/treasure.py wrote it from what drops there)
        s_instanceLoot.clear();
        if (QueryResult r = WorldDatabase.Query("SELECT `Entry`, `Item` FROM `reference_loot_template` WHERE `Entry` BETWEEN {} AND {}",
            NikoCraftTreasure::INSTANCE_LOOT_REF, NikoCraftTreasure::INSTANCE_LOOT_REF + 999))
            do
            {
                Field* f = r->Fetch();
                if (sObjectMgr->GetItemTemplate(f[1].Get<uint32>()))
                    s_instanceLoot[f[0].Get<uint32>() - NikoCraftTreasure::INSTANCE_LOOT_REF].push_back(f[1].Get<uint32>());
            } while (r->NextRow());
        // the gear: rare and epic weapons and armor that drop somewhere (not a test item), by required level (as the
        // level cap set it); the bags: 14 to 20 slots
        std::unordered_set<uint32> drops;
        for (char const* table : { "creature_loot_template", "reference_loot_template", "gameobject_loot_template", "item_loot_template" })
            if (QueryResult r = WorldDatabase.Query("SELECT DISTINCT `Item` FROM `{}` WHERE `Reference` = 0", table))
                do
                    drops.insert(r->Fetch()[0].Get<uint32>());
                while (r->NextRow());
        s_gear.clear();
        s_bags.clear();
        for (auto const& [entry, proto] : *sObjectMgr->GetItemTemplateStore())
        {
            std::string const name = proto.Name1;
            if (name.find("Test") != std::string::npos || name.find("TEST") != std::string::npos || name.find("Deprecated") != std::string::npos ||
                name.find("Monster") != std::string::npos || name.find('[') != std::string::npos || name.rfind("QA", 0) == 0 ||
                name.rfind("zz", 0) == 0 || name.rfind("OLD", 0) == 0)
                continue;
            if (proto.Class == ITEM_CLASS_CONTAINER && proto.SubClass == 0 && proto.ContainerSlots >= 14 && proto.ContainerSlots <= 20 &&
                proto.Quality <= ITEM_QUALITY_RARE && drops.count(entry))
                s_bags.push_back(entry);
            if ((proto.Class != ITEM_CLASS_WEAPON && proto.Class != ITEM_CLASS_ARMOR) ||
                (proto.Quality != ITEM_QUALITY_RARE && proto.Quality != ITEM_QUALITY_EPIC) || !drops.count(entry))
                continue;
            if (proto.InventoryType == INVTYPE_NON_EQUIP || proto.InventoryType == INVTYPE_TABARD || proto.InventoryType == INVTYPE_BODY ||
                proto.InventoryType == INVTYPE_AMMO || proto.InventoryType == INVTYPE_QUIVER || proto.InventoryType == INVTYPE_RELIC)
                continue;
            if (!proto.RequiredLevel || proto.RequiredLevel > sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL))
                continue;
            s_gear[proto.RequiredLevel].push_back(entry);
        }
        // each expansion's dungeon gear, and every raid's loot (out of the dungeons' too: an item both drop is a raid's)
        for (auto& v : s_dungeonGear)
            v.clear();
        s_raidLoot.clear();
        for (auto const& [mapId, items] : s_instanceLoot)
            if (MapEntry const* m = sMapStore.LookupEntry(mapId))
                if (m->IsRaid())
                    s_raidLoot.insert(items.begin(), items.end());
        std::array<std::unordered_set<uint32>, 3> dungeonSets;
        for (auto const& [mapId, items] : s_instanceLoot)
        {
            MapEntry const* m = sMapStore.LookupEntry(mapId);
            if (!m || !m->IsDungeon() || m->IsRaid())
                continue;
            uint8 const exp = uint8(std::min<uint32>(m->Expansion(), 2));
            for (uint32 item : items)
            {
                ItemTemplate const* p = sObjectMgr->GetItemTemplate(item);
                if (!p || s_raidLoot.count(item) || (p->Class != ITEM_CLASS_WEAPON && p->Class != ITEM_CLASS_ARMOR) ||
                    (p->Quality != ITEM_QUALITY_RARE && p->Quality != ITEM_QUALITY_EPIC) || p->InventoryType == INVTYPE_NON_EQUIP ||
                    p->InventoryType == INVTYPE_TABARD || p->InventoryType == INVTYPE_BODY || p->InventoryType == INVTYPE_AMMO ||
                    p->InventoryType == INVTYPE_QUIVER || p->InventoryType == INVTYPE_RELIC || !p->RequiredLevel)
                    continue;
                if (dungeonSets[exp].insert(item).second)
                    s_dungeonGear[exp].push_back(item);
            }
        }
        LOG_INFO("server.loading", "NikoCraft treasure: minichest gear from the dungeons only - {} vanilla, {} Burning Crusade, {} Wrath pieces; "
            "{} raid items never given", s_dungeonGear[0].size(), s_dungeonGear[1].size(), s_dungeonGear[2].size(), s_raidLoot.size());
        size_t gear = 0;
        for (auto const& [l, v] : s_gear)
            gear += v.size();
        LOG_INFO("server.loading", "NikoCraft treasure: {} minichests in {} zones and instances, {} pieces of gear and {} bags they may "
            "hold, the own loot of {} dungeons and raids", s_chests.size(), s_zoneTotals.size(), gear, s_bags.size(), s_instanceLoot.size());
    }

    void OnLogin(Player* player)
    {
        ObjectGuid::LowType const guid = player->GetGUID().GetCounter();
        CharData d = LoadChar(guid);
        std::unique_lock lock(s_lock);
        s_chars[guid] = std::move(d);
    }

    void OnLogout(Player* player)
    {
        std::unique_lock lock(s_lock);
        s_chars.erase(player->GetGUID().GetCounter());
    }

    void OnPlayerUpdate(Player* player, uint32 diff)
    {
        if (!s_on || !player || !player->IsInWorld() || s_chests.empty())
            return;
        ObjectGuid::LowType const guid = player->GetGUID().GetCounter();
        uint32 compass = 0;
        {
            std::unique_lock lock(s_lock);
            auto const it = s_chars.find(guid);
            if (it == s_chars.end())
                return;
            it->second.acc += diff;
            if (it->second.acc < HINT_TICK)
                return;
            it->second.acc = 0;
            compass = it->second.compass;
        }
        // the nearest one it may open, within its hearing (a little past it while it senses one already)
        float const range = COMPASS[std::min<uint32>(compass, 3)];
        uint32 const now = Now();
        Chest const* best = nullptr;
        float bestDist = 0.f;
        ObjectGuid::LowType senseChest = 0;
        uint32 senseBand = 0;
        {
            std::shared_lock lock(s_lock);
            auto const it = s_chars.find(guid);
            if (it == s_chars.end())
                return;
            CharData const& d = it->second;
            senseChest = d.senseChest;
            senseBand = d.senseBand;
            float reach = range * (senseBand ? BAND_SLACK : 1.f);
            for (Chest const& c : s_chests)
            {
                if (c.map != player->GetMapId())
                    continue;
                float const dist = player->GetExactDist(c.x, c.y, c.z);
                if (dist > reach || Recent(d, c.guid, now))
                    continue;
                best = &c;
                bestDist = dist;
                reach = dist;
            }
        }
        // its band: the nearest band it is inside (only bands it can hear); staying in its band until a bit past it
        uint32 band = 0;
        if (best)
        {
            for (float b : BANDS)
                if (b <= range + 0.1f && bestDist <= b)
                {
                    band = uint32(b);
                    break;
                }
            if (best->guid == senseChest && senseBand && (!band || band > senseBand) && bestDist <= float(senseBand) * BAND_SLACK)
                band = senseBand;
            if (!band)
                best = nullptr;
        }
        ObjectGuid::LowType const chest = best ? best->guid : 0;
        if (chest == senseChest && band == senseBand)
            return;
        // up or down: a minichest well above or below (on a hill, in a cave under you) says so
        float const dz = best ? best->z - player->GetPositionZ() : 0.f;
        char const* const vertical = dz > 8.f ? "U" : dz < -8.f ? "D" : "-";
        std::string const where = dz > 8.f ? " - above you" : dz < -8.f ? " - below you" : "";
        bool justOpened = false;
        {
            std::unique_lock lock(s_lock);
            auto const it = s_chars.find(guid);
            if (it == s_chars.end())
                return;
            justOpened = senseChest && Recent(it->second, senseChest, now);
            it->second.senseChest = chest;
            it->second.senseBand = band;
            if (chest && !it->second.hinted.count(chest))
                it->second.hinted[chest] = now;
        }
        Send(player, Acore::StringFormat("H{}\t{}", band, vertical));   // the addon's marker
        if (!band)
        {
            if (!justOpened)
                Say(player, "|cff8899ffThe glitter fades.|r");
            return;
        }
        if (chest != senseChest || band < senseBand)
        {
            // found, or nearer: the coin sound and how near
            PlaySound(player, SOUND_HINT);
            std::string text;
            if (band <= 10)
                text = "Hot! It's within 10 yards" + (where.empty() ? std::string(" - look around.") : where + ".");
            else if (chest != senseChest)
                text = compass ? Acore::StringFormat("Your Treasure Compass stirs: something glitters within {} yards{}...", band, where) :
                    Acore::StringFormat("Something glitters nearby... (within {} yards{})", band, where);
            else
                text = Acore::StringFormat("{} - within {} yards{}.", band <= 25 ? "Warmer still" : "Warmer", band, where);
            Say(player, "|cffffd200" + text + "|r");
        }
        else
            Say(player, Acore::StringFormat("|cff8899ffColder - past {} yards.|r", BandBelow(band)));
    }

    bool HandleAddonMessage(WorldSession* session, std::string const& msg)
    {
        if (msg.size() < PREFIX.size() + 1 || msg.compare(0, PREFIX.size(), PREFIX) != 0 || msg[PREFIX.size()] != '\t')
            return false;
        Player* player = session ? session->GetPlayer() : nullptr;
        if (!player || !player->IsInWorld() || !s_on)
            return true;
        std::string const body = msg.substr(PREFIX.size() + 1);
        if (body.empty())
            return true;
        switch (body[0])
        {
            case '?':
                SendState(player);
                break;
            case 'B':
            {
                std::string const why = Buy(player, uint8(std::atoi(body.c_str() + 1)));
                Send(player, why.empty() ? "R1\tBought." : "R0\t" + why);
                SendState(player);
                break;
            }
            case 'L':
                SendBottomless(player);
                break;
            case 'W':
            {
                std::string const why = Withdraw(player, ObjectGuid::LowType(std::strtoul(body.c_str() + 1, nullptr, 10)));
                Send(player, why.empty() ? "R1\tTaken out." : "R0\t" + why);
                SendBottomless(player);
                break;
            }
            case 'D':
            {
                // the client's numbers: bag 0 the backpack, 1-4 the bags; slots from 1
                uint32 bag = 0, slot = 0;
                if (std::sscanf(body.c_str() + 1, "%u\t%u", &bag, &slot) == 2 && bag <= 4 && slot >= 1 && slot <= 36)
                {
                    uint8 const serverBag = bag == 0 ? uint8(INVENTORY_SLOT_BAG_0) : uint8(INVENTORY_SLOT_BAG_START + bag - 1);
                    uint8 const serverSlot = bag == 0 ? uint8(INVENTORY_SLOT_ITEM_START + slot - 1) : uint8(slot - 1);
                    std::string const why = Deposit(player, serverBag, serverSlot);
                    Send(player, why.empty() ? "R1\tPut in." : "R0\t" + why);
                    SendBottomless(player);
                }
                break;
            }
        }
        return true;
    }

    uint32 BoughtTalentPoints(Player const* player)
    {
        return player ? WithChar(player, [](CharData const& d) { return d.talents; }) : 0;
    }

    uint32 BoughtPerkPoints(Player const* player)
    {
        return player ? WithChar(player, [](CharData const& d) { return d.perks; }) : 0;
    }

    bool TakesOverflow(Player const* player)
    {
        if (!s_on || !player)
            return false;
        return WithChar(player, [](CharData const& d) { return d.bottomless; });
    }

    void StoreNew(Player* player, uint32 entry, uint32 count, int32 randomPropertyId)
    {
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(entry);
        if (!proto)
            return;
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        while (count)
        {
            uint32 const n = std::min<uint32>(count, std::max<uint32>(proto->GetMaxStackSize(), 1));
            Item* item = Item::CreateItem(entry, n, player);
            if (!item)
                break;
            if (randomPropertyId)
                item->SetItemRandomProperties(randomPropertyId);
            KeepItem(player, item, trans);      // (out of the player's save queue - it's deleted next)
            delete item;
            count -= n;
        }
        CharacterDatabase.CommitTransaction(trans);
        Say(player, Acore::StringFormat("|cffffd200Into your Bottomless Bag:|r {}", proto->Name1));
    }

    GameObjectAI* MinichestAI(GameObject* go)
    {
        return new MinichestGameObjectAI(go);
    }

    uint32 FitToLevel(uint32 item, uint8 level)
    {
        ItemTemplate const* p = sObjectMgr->GetItemTemplate(item);
        if (!p)
            return 0;
        if (p->Class == ITEM_CLASS_WEAPON || p->Class == ITEM_CLASS_ARMOR)
            if (uint32 const copy = NikoCraftLoot::CopyFor(item, level))
                if (NikoCraftLoot::CopyTemplate(copy))
                    return copy;
        return p->RequiredLevel <= level ? item : 0;
    }

    void OnLootFilled(Loot* loot, Player* owner)
    {
        if (!s_on || !loot || !owner || !loot->sourceWorldObjectGUID.IsGameObject())
            return;
        GameObject* go = ObjectAccessor::GetGameObject(*owner, loot->sourceWorldObjectGUID);
        if (!go)
            return;
        GameObjectTemplate const* t = go->GetGOInfo();
        bool const ours = t->entry >= INSTANCE_LOOT && t->entry < INSTANCE_LOOT + 1000;
        if (t->type != GAMEOBJECT_TYPE_CHEST || (!ours && t->name.find("Chest") == std::string::npos &&
            t->name.find("Footlocker") == std::string::npos && t->name.find("Strongbox") == std::string::npos))
            return;                                 // a treasure chest only: not ore, herbs, a boss's cache
        uint8 const level = owner->GetLevel();
        for (LootItem& li : loot->items)
        {
            if (li.is_looted)
                continue;
            uint32 const fitted = FitToLevel(li.itemid, level);
            if (fitted == li.itemid)
                continue;
            if (fitted)
            {
                li.itemid = fitted;
                li.randomSuffix = GenerateEnchSuffixFactor(fitted);
                continue;
            }
            // above its level, nothing to make of it: out of the loot (as looted - the others keep their places)
            ItemTemplate const* p = sObjectMgr->GetItemTemplate(li.itemid);
            if (p && p->HasFlag(ITEM_FLAG_MULTI_DROP))
                continue;
            if (p && li.conditions.empty() && li.AllowedForPlayer(owner, loot->sourceWorldObjectGUID) && loot->unlootedCount)
                --loot->unlootedCount;
            li.is_looted = true;
        }
    }

}
