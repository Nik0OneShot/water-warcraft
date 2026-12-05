/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The living auction house - see nikocraft_auction.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_auction.h"
#include "nikocraft_wintergrasp.h"
#include "bot_ai.h"
#include "botdatamgr.h"
#include "botmgr.h"
#include "AuctionHouseMgr.h"
#include "Chat.h"
#include "Config.h"
#include "Containers.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "Field.h"
#include "GameObject.h"
#include "GameTime.h"
#include "Item.h"
#include "Log.h"
#include "LootMgr.h"
#include "ObjectMgr.h"
#include "QueryResult.h"
#include "Random.h"
#include "ScriptMgr.h"
#include "StringFormat.h"
#include "World.h"

#include <algorithm>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace NikoCraftAuction
{
    static constexpr uint32 SELLER_GUID_BASE = 0x7E000000;
    static constexpr uint32 SELLER_GUID_MAX = 0x7EFFFFFF;
    static constexpr size_t BAG_SLOTS = 16;

    static bool _enabled = true;
    static uint32 _maxAuctions = 800;
    static bool _buyFromPlayers = true;
    static float _priceRate = 1.0f;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Auction.Enable", true);
        _maxAuctions = sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.Auction.MaxAuctions", 800);
        _buyFromPlayers = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Auction.BuyFromPlayers", true);
        _priceRate = std::max(0.1f, sConfigMgr->GetOption<float>("NpcBot.NikoCraft.Auction.PriceRate", 1.0f));
    }

    bool Enabled() { return _enabled; }

    struct SellerInfo
    {
        std::string name;
        uint8 race = 0, gender = 0, playerClass = 0;
    };

    struct BagItem
    {
        uint32 itemId;
        uint32 count;
        int32 randomPropertyId;
    };

    struct Bag
    {
        TeamId team = TEAM_NEUTRAL;
        std::vector<BagItem> items;
    };

    static std::mutex _lock;        // bags, post queue
    static std::mutex _sellerLock;  // seller names - never held while taking _lock
    static std::unordered_map<uint32, Bag> _bags;            // by bot entry
    static std::vector<uint32> _postQueue;                   // bot entries visiting town
    static std::unordered_map<uint32, SellerInfo> _sellers;  // by seller guid counter
    static std::vector<uint32> _newSellers;                  // to save
    static uint32 _postTimer = 0, _flushTimer = 0, _buyTimer = 0;
    static bool _firstFlushDone = false;
    static uint32 _posted = 0, _bought = 0;

    static ObjectGuid SellerGuid(uint32 botEntry)
    {
        return ObjectGuid::Create<HighGuid::Player>(SELLER_GUID_BASE + (botEntry & 0x00FFFFFF));
    }

    bool IsSellerGuid(ObjectGuid guid)
    {
        return guid.IsPlayer() && guid.GetCounter() >= SELLER_GUID_BASE && guid.GetCounter() <= SELLER_GUID_MAX;
    }

    bool GetSeller(ObjectGuid guid, std::string& name, uint8& race, uint8& gender, uint8& playerClass)
    {
        if (!IsSellerGuid(guid))
            return false;
        std::lock_guard<std::mutex> lock(_sellerLock);
        auto it = _sellers.find(guid.GetCounter());
        if (it == _sellers.end())
            return false;
        name = it->second.name;
        race = it->second.race;
        gender = it->second.gender;
        playerClass = it->second.playerClass;
        return true;
    }

    void Load()
    {
        std::lock_guard<std::mutex> lock(_sellerLock);
        _sellers.clear();
        if (QueryResult result = CharacterDatabase.Query("SELECT guid, name, race, gender, class FROM nikocraft_ah_seller"))
        {
            do
            {
                Field* f = result->Fetch();
                SellerInfo s;
                s.name = f[1].Get<std::string>();
                s.race = f[2].Get<uint8>();
                s.gender = f[3].Get<uint8>();
                s.playerClass = f[4].Get<uint8>();
                _sellers[f[0].Get<uint32>()] = s;
            } while (result->NextRow());
        }
        LOG_INFO("server.loading", ">> NikoCraft auction house: {} bot traders known ({})", _sellers.size(), _enabled ? "on" : "off");
    }

    // a regular in the open world (not battleground / arena / Wintergrasp war bots, not hired)
    static bool IsRegular(Creature const* bot)
    {
        return bot && bot->IsNPCBot() && bot->IsWandererBot() && bot->IsFreeBot() && BotMgr::IsWanderingWorldBot(bot) &&
            bot->FindMap() && !bot->GetMap()->IsBattlegroundOrArena() && !NikoCraftWintergrasp::IsTemporaryBot(bot->GetEntry());
    }

    static void RememberSeller(Creature const* bot)
    {
        uint32 const counter = SellerGuid(bot->GetEntry()).GetCounter();
        std::lock_guard<std::mutex> lock(_sellerLock);
        if (_sellers.contains(counter))
            return;
        SellerInfo s;
        s.name = bot->GetName();
        s.race = BotMgr::GetBotPlayerRace(bot->GetBotClass(), bot->GetRace());
        s.gender = bot->GetGender();
        s.playerClass = BotMgr::GetBotPlayerClass(bot->GetBotClass());
        _sellers[counter] = s;
        _newSellers.push_back(counter);
    }

    ObjectGuid BotPlayerGuid(Creature const* bot)
    {
        RememberSeller(bot);
        return SellerGuid(bot->GetEntry());
    }

    // ---- what is worth selling -------------------------------------------------------------------
    static bool Sellable(ItemTemplate const* p)
    {
        if (!p || p->Quality < ITEM_QUALITY_NORMAL || p->Quality > ITEM_QUALITY_EPIC)
            return false;
        if (p->Bonding == BIND_WHEN_PICKED_UP || p->Bonding == BIND_QUEST_ITEM || p->Bonding == BIND_QUEST_ITEM1)
            return false;
        if (p->Class == ITEM_CLASS_QUEST || p->StartQuest || p->HasFlag(ITEM_FLAG_CONJURED))
            return false;
        switch (p->Class)
        {
            case ITEM_CLASS_WEAPON:
            case ITEM_CLASS_ARMOR:
                return p->Quality >= ITEM_QUALITY_UNCOMMON;
            case ITEM_CLASS_TRADE_GOODS:
            case ITEM_CLASS_CONSUMABLE:
            case ITEM_CLASS_RECIPE:
            case ITEM_CLASS_GEM:
            case ITEM_CLASS_REAGENT:
            case ITEM_CLASS_CONTAINER:
                return true;
            default:
                return false;
        }
    }

    // market value of one item, copper
    static uint32 BasePrice(ItemTemplate const* p)
    {
        float mult;
        switch (p->Class)
        {
            case ITEM_CLASS_TRADE_GOODS: mult = 12.f; break;
            case ITEM_CLASS_GEM:         mult = 10.f; break;
            case ITEM_CLASS_CONSUMABLE:  mult = 6.f;  break;
            case ITEM_CLASS_RECIPE:      mult = 5.f;  break;
            case ITEM_CLASS_WEAPON:
            case ITEM_CLASS_ARMOR:
                mult = p->Quality >= ITEM_QUALITY_EPIC ? 12.f : p->Quality == ITEM_QUALITY_RARE ? 8.f : 5.f;
                break;
            default:                     mult = 4.f;  break;
        }
        uint32 base;
        if (p->SellPrice)
            base = uint32(float(p->SellPrice) * mult);
        else if (p->BuyPrice > 0)
            base = uint32(float(p->BuyPrice) * 1.2f);
        else
            base = p->ItemLevel * p->ItemLevel * 4u;
        return std::max<uint32>(uint32(float(base) * _priceRate), 20u);
    }

    // a glut makes things cheap, scarcity expensive
    static float SupplyFactor(uint32 onOffer)
    {
        return std::clamp(1.25f - 0.06f * float(onOffer), 0.55f, 1.25f);
    }

    static void AddToBag(Bag& bag, uint32 itemId, uint32 count, int32 randomPropertyId)
    {
        ItemTemplate const* p = sObjectMgr->GetItemTemplate(itemId);
        if (!Sellable(p))
            return;
        uint32 const maxStack = std::max<uint32>(p->GetMaxStackSize(), 1u);
        if (!randomPropertyId)
        {
            for (BagItem& bi : bag.items)
            {
                if (bi.itemId == itemId && !bi.randomPropertyId && bi.count < maxStack)
                {
                    uint32 const add = std::min(count, maxStack - bi.count);
                    bi.count += add;
                    count -= add;
                    if (!count)
                        return;
                }
            }
        }
        if (bag.items.size() < BAG_SLOTS)
            bag.items.push_back({ itemId, std::min(count, maxStack), randomPropertyId });
    }

    static void RollInto(Creature const* bot, LootStore const& store, uint32 lootId)
    {
        LootTemplate const* tmpl = store.GetLootFor(lootId);
        if (!tmpl)
            return;
        Loot loot;
        tmpl->Process(loot, store, LOOT_MODE_DEFAULT, nullptr);
        if (loot.items.empty())
            return;
        std::lock_guard<std::mutex> lock(_lock);
        Bag& bag = _bags[bot->GetEntry()];
        bag.team = BotDataMgr::GetTeamIdForFaction(bot->GetFaction());
        RememberSeller(bot);
        for (LootItem const& li : loot.items)
            AddToBag(bag, li.itemid, li.count, li.randomPropertyId);
    }

    void OnBotKill(Creature* bot, Unit* victim)
    {
        if (!_enabled || !IsRegular(bot) || !victim || !victim->IsCreature() || victim->IsNPCBotOrPet() || victim->IsControlledByPlayer())
            return;
        Creature const* c = victim->ToCreature();
        if (c->IsCritter() || c->IsTotem() || !c->GetCreatureTemplate()->lootid || urand(0, 99) >= 60) // not every corpse gets looted
            return;
        RollInto(bot, LootTemplates_Creature, c->GetCreatureTemplate()->lootid);
    }

    void OnGather(Creature* bot, GameObject* node)
    {
        if (!_enabled || !IsRegular(bot) || !node)
            return;
        if (uint32 const lootId = node->GetGOInfo()->GetLootId())
            RollInto(bot, LootTemplates_Gameobject, lootId);
    }

    void OnTownVisit(Creature* bot)
    {
        if (!_enabled || !IsRegular(bot))
            return;
        std::lock_guard<std::mutex> lock(_lock);
        auto it = _bags.find(bot->GetEntry());
        if (it != _bags.end() && !it->second.items.empty())
            _postQueue.push_back(bot->GetEntry());
    }

    // ---- the market (world thread) ---------------------------------------------------------------
    static AuctionHouseId HouseOf(TeamId team)
    {
        if (sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_AUCTION))
            return AuctionHouseId::Neutral;
        return team == TEAM_ALLIANCE ? AuctionHouseId::Alliance : team == TEAM_HORDE ? AuctionHouseId::Horde : AuctionHouseId::Neutral;
    }

    struct Market
    {
        std::unordered_map<uint32, uint32> onOffer; // item -> auctions
        uint32 botAuctions = 0;
    };

    static Market Survey(AuctionHouseObject* house)
    {
        Market m;
        for (auto const& [id, auction] : house->GetAuctions())
        {
            ++m.onOffer[auction->item_template];
            if (IsSellerGuid(auction->owner))
                ++m.botAuctions;
        }
        return m;
    }

    static uint32 PostBag(uint32 botEntry, Bag& bag, CharacterDatabaseTransaction trans)
    {
        AuctionHouseId const houseId = HouseOf(bag.team);
        AuctionHouseObject* house = sAuctionMgr->GetAuctionsMapByHouseId(houseId);
        AuctionHouseEntry const* houseEntry = AuctionHouseMgr::GetAuctionHouseEntryFromHouse(houseId);
        if (!house || !houseEntry)
            return 0;
        Market market = Survey(house);
        ObjectGuid const seller = SellerGuid(botEntry);
        time_t const now = GameTime::GetGameTime().count();
        uint32 posted = 0;
        for (BagItem const& bi : bag.items)
        {
            if (market.botAuctions >= _maxAuctions)
                break;
            ItemTemplate const* p = sObjectMgr->GetItemTemplate(bi.itemId);
            if (!p)
                continue;
            Item* item = Item::CreateItem(bi.itemId, bi.count, nullptr, false, bi.randomPropertyId > 0 ? uint32(bi.randomPropertyId) : 0);
            if (!item)
                continue;

            float const value = float(BasePrice(p)) * float(bi.count) * SupplyFactor(market.onOffer[bi.itemId]) * frand(0.85f, 1.15f);
            uint32 const buyout = std::max<uint32>(uint32(value), 25u);
            uint32 const startbid = std::max<uint32>(uint32(float(buyout) * frand(0.6f, 0.8f)), 10u);
            uint32 const hours = urand(0, 99) < 40 ? 12 : urand(0, 99) < 66 ? 24 : 48;

            AuctionEntry* ae = new AuctionEntry;
            ae->Id = sObjectMgr->GenerateAuctionID();
            ae->houseId = AuctionHouseId(houseEntry->houseId);
            ae->item_guid = item->GetGUID();
            ae->item_template = item->GetEntry();
            ae->itemCount = item->GetCount();
            ae->owner = seller;
            ae->startbid = startbid;
            ae->bidder = ObjectGuid::Empty;
            ae->bid = 0;
            ae->buyout = buyout;
            ae->expire_time = now + time_t(hours * HOUR);
            ae->deposit = 0;
            ae->auctionHouseEntry = houseEntry;

            sAuctionMgr->AddAItem(item);
            house->AddAuction(ae);
            item->SaveToDB(trans);
            ae->SaveToDB(trans);
            ++market.onOffer[bi.itemId];
            ++market.botAuctions;
            ++posted;
        }
        bag.items.clear();
        return posted;
    }

    static void SaveNewSellers(CharacterDatabaseTransaction trans)
    {
        std::lock_guard<std::mutex> lock(_sellerLock);
        for (uint32 counter : _newSellers)
        {
            auto it = _sellers.find(counter);
            if (it == _sellers.end())
                continue;
            std::string name = it->second.name;
            CharacterDatabase.EscapeString(name);
            trans->Append("REPLACE INTO nikocraft_ah_seller (guid, name, race, gender, class) VALUES ({}, '{}', {}, {}, {})",
                counter, name, uint32(it->second.race), uint32(it->second.gender), uint32(it->second.playerClass));
        }
        _newSellers.clear();
    }

    static void ProcessPosts(bool everyone)
    {
        // take the bags out under the lock, post them without it: adding an auction calls back into
        // GetSeller (the auction searcher wants the seller's name), which takes the lock itself
        std::vector<std::pair<uint32, Bag>> toPost;
        {
            std::lock_guard<std::mutex> lock(_lock);
            std::vector<uint32> entries;
            if (everyone)
            {
                for (auto const& [entry, bag] : _bags)
                    if (!bag.items.empty())
                        entries.push_back(entry);
            }
            else
                entries.swap(_postQueue);
            for (uint32 entry : entries)
            {
                auto it = _bags.find(entry);
                if (it == _bags.end() || it->second.items.empty())
                    continue;
                Bag taken;
                taken.team = it->second.team;
                taken.items.swap(it->second.items);
                toPost.emplace_back(entry, std::move(taken));
            }
        }

        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        uint32 posted = 0;
        for (auto& [entry, bag] : toPost)
            posted += PostBag(entry, bag, trans);
        SaveNewSellers(trans);
        CharacterDatabase.CommitTransaction(trans);
        _posted += posted;
        if (posted)
            LOG_DEBUG("server.worldserver", "NikoCraft auction house: regulars listed {} auctions", posted);
    }

    // a regular of this side to put a name on a purchase
    static ObjectGuid PickBuyer(TeamId team)
    {
        std::vector<Creature const*> candidates;
        for (Creature const* bot : BotDataMgr::GetExistingNPCBots())
            if (IsRegular(bot) && (team == TEAM_NEUTRAL || BotDataMgr::GetTeamIdForFaction(bot->GetFaction()) == team))
                candidates.push_back(bot);
        if (candidates.empty())
            return ObjectGuid::Empty;
        Creature const* bot = Acore::Containers::SelectRandomContainerElement(candidates);
        RememberSeller(bot);
        return SellerGuid(bot->GetEntry());
    }

    static void BuyFromPlayers()
    {
        for (AuctionHouseId houseId : { AuctionHouseId::Alliance, AuctionHouseId::Horde, AuctionHouseId::Neutral })
        {
            AuctionHouseObject* house = sAuctionMgr->GetAuctionsMapByHouseId(houseId);
            if (!house)
                continue;
            if (sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_AUCTION) && houseId != AuctionHouseId::Neutral)
                continue; // all three are the same house then
            Market const market = Survey(house);

            std::vector<uint32> deals;
            for (auto const& [id, auction] : house->GetAuctions())
            {
                if (!auction->buyout || IsSellerGuid(auction->owner) || !auction->owner || IsSellerGuid(auction->bidder))
                    continue;
                ItemTemplate const* p = sObjectMgr->GetItemTemplate(auction->item_template);
                if (!p)
                    continue;
                auto offer = market.onOffer.find(auction->item_template);
                float const fair = float(BasePrice(p)) * float(auction->itemCount) * SupplyFactor(offer != market.onOffer.end() ? offer->second : 1);
                float const ratio = float(auction->buyout) / std::max(fair, 1.f);
                if (ratio > 1.3f)
                    continue;
                // the cheaper it is, the sooner somebody grabs it
                uint32 const chance = uint32(std::clamp((1.35f - ratio) * 100.f, 5.f, 80.f));
                if (urand(1, 100) <= chance)
                    deals.push_back(id);
            }
            if (deals.size() > 3)
            {
                Acore::Containers::RandomShuffle(deals);
                deals.resize(3);
            }

            TeamId const side = houseId == AuctionHouseId::Alliance ? TEAM_ALLIANCE : houseId == AuctionHouseId::Horde ? TEAM_HORDE : TEAM_NEUTRAL;
            for (uint32 id : deals)
            {
                AuctionEntry* auction = house->GetAuction(id);
                if (!auction)
                    continue;
                ObjectGuid const buyer = PickBuyer(side);
                if (!buyer)
                    break;

                CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
                if (auction->bidder)
                    sAuctionMgr->SendAuctionOutbiddedMail(auction, auction->buyout, nullptr, trans);
                auction->bidder = buyer;
                auction->bid = auction->buyout;
                sAuctionMgr->SendAuctionSalePendingMail(auction, trans);
                sAuctionMgr->SendAuctionSuccessfulMail(auction, trans); // the gold goes to the player
                sAuctionMgr->SendAuctionWonMail(auction, trans);        // no such character: the item is gone
                sScriptMgr->OnAuctionSuccessful(house, auction);
                auction->DeleteFromDB(trans);
                sAuctionMgr->RemoveAItem(auction->item_guid);
                house->RemoveAuction(auction);
                SaveNewSellers(trans);
                CharacterDatabase.CommitTransaction(trans);
                ++_bought;
            }
        }
    }

    void Update(uint32 diff)
    {
        if (!_enabled)
            return;

        _postTimer += diff;
        if (_postTimer >= 5000)
        {
            _postTimer = 0;
            bool queued;
            {
                std::lock_guard<std::mutex> lock(_lock);
                queued = !_postQueue.empty();
            }
            if (queued)
                ProcessPosts(false);
            else
            {
                bool newNames;
                {
                    std::lock_guard<std::mutex> lock(_sellerLock);
                    newNames = !_newSellers.empty();
                }
                if (newNames)
                {
                    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
                    SaveNewSellers(trans);
                    CharacterDatabase.CommitTransaction(trans);
                }
            }
        }

        // without town visits (routines off, or a regular that never gets there) bags are emptied now and then;
        // the first time soon after startup so the auction house isn't empty for long
        _flushTimer += diff;
        if (_flushTimer >= (_firstFlushDone ? 30u : 6u) * MINUTE * IN_MILLISECONDS)
        {
            _flushTimer = 0;
            _firstFlushDone = true;
            ProcessPosts(true);
        }

        _buyTimer += diff;
        if (_buyTimer >= 5 * MINUTE * IN_MILLISECONDS)
        {
            _buyTimer = 0;
            if (_buyFromPlayers)
                BuyFromPlayers();
        }
    }

    // ---- commands --------------------------------------------------------------------------------
    void ShowStats(ChatHandler* handler)
    {
        uint32 bags = 0, items = 0;
        {
            std::lock_guard<std::mutex> lock(_lock);
            for (auto const& [entry, bag] : _bags)
            {
                if (!bag.items.empty())
                    ++bags;
                items += uint32(bag.items.size());
            }
        }
        handler->PSendSysMessage("|cffffd200[Auction House]|r Regulars carry {} stacks of loot ({} bags); {} auctions listed and {} of yours bought since startup.{}",
            items, bags, _posted, _bought, _enabled ? "" : " (turned off: NpcBot.NikoCraft.Auction.Enable)");
        char const* names[] = { "Alliance", "Horde", "Neutral" };
        AuctionHouseId const ids[] = { AuctionHouseId::Alliance, AuctionHouseId::Horde, AuctionHouseId::Neutral };
        for (uint8 i = 0; i < 3; ++i)
        {
            if (sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_AUCTION) && i != 2)
                continue;
            AuctionHouseObject* house = sAuctionMgr->GetAuctionsMapByHouseId(ids[i]);
            if (!house)
                continue;
            Market const m = Survey(house);
            handler->PSendSysMessage("  {}: {} auctions, {} by regulars.", names[i], house->Getcount(), m.botAuctions);
        }
    }

    void PostAllNow(ChatHandler* handler)
    {
        uint32 const before = _posted;
        ProcessPosts(true);
        handler->PSendSysMessage("Regulars listed {} auctions.", _posted - before);
    }
}
