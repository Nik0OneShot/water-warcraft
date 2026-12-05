/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Professions for hired bots - see nikocraft_professions.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_professions.h"
#include "bot_ai.h"
#include "botmgr.h"
#include "Bag.h"
#include "CellImpl.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "Field.h"
#include "GameObject.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Item.h"
#include "Log.h"
#include "LootMgr.h"
#include "Mail.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "PointMovementGenerator.h"
#include "QueryResult.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "Timer.h"
#include "World.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <limits>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace NikoCraftProfessions
{
    static bool _enabled = true;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Professions.Enable", true);
    }

    bool Enabled() { return _enabled; }

    struct NamedSkill { char const* name; uint16 skill; };
    static NamedSkill const Gathering[] = { { "mining", SKILL_MINING }, { "herbalism", SKILL_HERBALISM }, { "skinning", SKILL_SKINNING } };
    static NamedSkill const Crafting[] = {
        { "alchemy", SKILL_ALCHEMY }, { "blacksmithing", SKILL_BLACKSMITHING }, { "engineering", SKILL_ENGINEERING },
        { "jewelcrafting", SKILL_JEWELCRAFTING }, { "inscription", SKILL_INSCRIPTION }, { "leatherworking", SKILL_LEATHERWORKING },
        { "tailoring", SKILL_TAILORING }, { "enchanting", SKILL_ENCHANTING }, { "cooking", SKILL_COOKING }, { "firstaid", SKILL_FIRST_AID } };

    char const* SkillName(uint16 skill)
    {
        switch (skill)
        {
            case SKILL_MINING:         return "Mining";
            case SKILL_HERBALISM:      return "Herbalism";
            case SKILL_SKINNING:       return "Skinning";
            case SKILL_ALCHEMY:        return "Alchemy";
            case SKILL_BLACKSMITHING:  return "Blacksmithing";
            case SKILL_ENGINEERING:    return "Engineering";
            case SKILL_JEWELCRAFTING:  return "Jewelcrafting";
            case SKILL_INSCRIPTION:    return "Inscription";
            case SKILL_LEATHERWORKING: return "Leatherworking";
            case SKILL_TAILORING:      return "Tailoring";
            case SKILL_ENCHANTING:     return "Enchanting";
            case SKILL_COOKING:        return "Cooking";
            case SKILL_FIRST_AID:      return "First Aid";
            default:                   return "nothing";
        }
    }

    uint16 SkillCap(uint8 level)
    {
        return level < 10 ? 75 : level < 20 ? 150 : level < 35 ? 225 : level < 50 ? 300 : level < 65 ? 375 : 450;
    }

    static uint16 StartValue(uint8 level)
    {
        return std::min<uint16>(SkillCap(level), std::max<uint16>(1, uint16(level) * 4));
    }

    // ---- saved professions -----------------------------------------------------------------------
    struct BotProf
    {
        Skills skills;
        std::unordered_set<uint32> learned;
    };

    static std::mutex _lock;
    static std::unordered_map<uint32, BotProf> _profs; // by bot entry

    static void Save(uint32 entry, Skills const& s)
    {
        CharacterDatabase.Execute("REPLACE INTO nikocraft_bot_professions (bot, gather_skill, gather_value, craft_skill, craft_value, gather_on) VALUES ({}, {}, {}, {}, {}, {})",
            entry, s.gatherSkill, s.gatherValue, s.craftSkill, s.craftValue, s.gatherOn ? 1 : 0);
    }

    // call with _lock held
    static BotProf& Profile(Creature const* bot)
    {
        auto [it, inserted] = _profs.try_emplace(bot->GetEntry());
        if (inserted)
        {
            // pick a profession pair that fits together, fixed per bot
            uint32 const h = (bot->GetEntry() * 2654435761u) >> 8;
            Skills& s = it->second.skills;
            uint32 const g = h % 100;
            if (g < 40)
            {
                static uint16 const pair[] = { SKILL_BLACKSMITHING, SKILL_ENGINEERING, SKILL_JEWELCRAFTING };
                s.gatherSkill = SKILL_MINING;
                s.craftSkill = pair[(h / 100) % 3];
            }
            else if (g < 75)
            {
                static uint16 const pair[] = { SKILL_ALCHEMY, SKILL_INSCRIPTION };
                s.gatherSkill = SKILL_HERBALISM;
                s.craftSkill = pair[(h / 100) % 2];
            }
            else
            {
                s.gatherSkill = SKILL_SKINNING;
                s.craftSkill = SKILL_LEATHERWORKING;
            }
            if ((h / 1000) % 100 < 15)
                s.craftSkill = (h / 10000) % 2 ? SKILL_TAILORING : SKILL_ENCHANTING;
            s.gatherValue = s.craftValue = StartValue(bot->GetLevel());
            Save(bot->GetEntry(), s);
        }
        return it->second;
    }

    Skills Get(Creature const* bot)
    {
        std::lock_guard<std::mutex> lock(_lock);
        return Profile(bot).skills;
    }

    bool GainSkill(Creature const* bot, bool gathering, uint32 chance)
    {
        if (urand(1, 1000) > chance)
            return false;
        std::lock_guard<std::mutex> lock(_lock);
        Skills& s = Profile(bot).skills;
        uint16& value = gathering ? s.gatherValue : s.craftValue;
        uint16 const cap = SkillCap(bot->GetLevel());
        if (value >= cap)
            return false;
        uint32 const gain = std::max<uint32>(1u, sWorld->getIntConfig(gathering ? CONFIG_SKILL_GAIN_GATHERING : CONFIG_SKILL_GAIN_CRAFTING));
        value = std::min<uint16>(cap, uint16(value + gain));
        Save(bot->GetEntry(), s);
        return true;
    }

    // like Player's SkillGainChance (permille)
    static uint32 GainChance(uint32 value, uint32 gray, uint32 green, uint32 yellow)
    {
        if (value >= gray)
            return sWorld->getIntConfig(CONFIG_SKILL_CHANCE_GREY) * 10;
        if (value >= green)
            return sWorld->getIntConfig(CONFIG_SKILL_CHANCE_GREEN) * 10;
        if (value >= yellow)
            return sWorld->getIntConfig(CONFIG_SKILL_CHANCE_YELLOW) * 10;
        return sWorld->getIntConfig(CONFIG_SKILL_CHANCE_ORANGE) * 10;
    }

    // ---- the recipe book -------------------------------------------------------------------------
    struct Recipe
    {
        uint32 spellId = 0;
        uint16 skill = 0;
        uint16 req = 0, low = 0, high = 0;
        uint32 product = 0;
        uint8 effect = 0;
        bool known = false;   // taught by trainers / learned with the skill
        std::vector<std::pair<uint32, uint32>> reagents;
    };

    static std::unordered_map<uint32, Recipe> _recipes;               // by spell
    static std::unordered_map<uint16, std::vector<uint32>> _bySkill;  // craft skill -> spells

    static bool IsCraftSkill(uint16 skill)
    {
        for (NamedSkill const& c : Crafting)
            if (c.skill == skill)
                return true;
        return false;
    }

    static void BuildRecipes()
    {
        _recipes.clear();
        _bySkill.clear();
        std::unordered_map<uint32, uint16> trainerReq; // spell -> required skill at the trainer
        if (QueryResult result = WorldDatabase.Query("SELECT SpellID, ReqSkillLine, MIN(ReqSkillRank) FROM npc_trainer WHERE SpellID > 0 AND ReqSkillLine > 0 GROUP BY SpellID, ReqSkillLine"))
        {
            do
            {
                Field* f = result->Fetch();
                if (IsCraftSkill(f[1].Get<uint16>()))
                    trainerReq[f[0].Get<uint32>()] = f[2].Get<uint16>();
            } while (result->NextRow());
        }

        for (uint32 i = 0; i < sSkillLineAbilityStore.GetNumRows(); ++i)
        {
            SkillLineAbilityEntry const* e = sSkillLineAbilityStore.LookupEntry(i);
            if (!e || !IsCraftSkill(uint16(e->SkillLine)) || _recipes.contains(e->Spell))
                continue;
            SpellInfo const* info = sSpellMgr->GetSpellInfo(e->Spell);
            if (!info)
                continue;
            Recipe r;
            for (uint8 eff = 0; eff < MAX_SPELL_EFFECTS; ++eff)
            {
                if (info->Effects[eff].Effect == SPELL_EFFECT_CREATE_ITEM && info->Effects[eff].ItemType)
                {
                    r.product = info->Effects[eff].ItemType;
                    r.effect = eff;
                    break;
                }
            }
            if (!r.product || !sObjectMgr->GetItemTemplate(r.product))
                continue;
            r.spellId = e->Spell;
            r.skill = uint16(e->SkillLine);
            r.low = uint16(e->TrivialSkillLineRankLow);
            r.high = uint16(e->TrivialSkillLineRankHigh);
            auto t = trainerReq.find(e->Spell);
            r.known = t != trainerReq.end() || e->AcquireMethod == SKILL_LINE_ABILITY_LEARNED_ON_SKILL_VALUE ||
                e->AcquireMethod == SKILL_LINE_ABILITY_LEARNED_ON_SKILL_LEARN;
            r.req = t != trainerReq.end() ? t->second : uint16(e->MinSkillLineRank);
            for (uint8 k = 0; k < MAX_SPELL_REAGENTS; ++k)
                if (info->Reagent[k] > 0 && info->ReagentCount[k])
                    r.reagents.emplace_back(uint32(info->Reagent[k]), info->ReagentCount[k]);
            _bySkill[r.skill].push_back(r.spellId);
            _recipes.emplace(r.spellId, std::move(r));
        }
    }

    void Load()
    {
        {
            std::lock_guard<std::mutex> lock(_lock);
            _profs.clear();
            if (QueryResult result = CharacterDatabase.Query("SELECT bot, gather_skill, gather_value, craft_skill, craft_value, gather_on FROM nikocraft_bot_professions"))
            {
                do
                {
                    Field* f = result->Fetch();
                    Skills& s = _profs[f[0].Get<uint32>()].skills;
                    s.gatherSkill = f[1].Get<uint16>();
                    s.gatherValue = f[2].Get<uint16>();
                    s.craftSkill = f[3].Get<uint16>();
                    s.craftValue = f[4].Get<uint16>();
                    s.gatherOn = f[5].Get<uint8>() != 0;
                } while (result->NextRow());
            }
            if (QueryResult result = CharacterDatabase.Query("SELECT bot, spell FROM nikocraft_bot_recipes"))
            {
                do
                {
                    Field* f = result->Fetch();
                    _profs[f[0].Get<uint32>()].learned.insert(f[1].Get<uint32>());
                } while (result->NextRow());
            }
        }
        BuildRecipes();
        LOG_INFO("server.loading", ">> NikoCraft professions: {} bots with professions, {} craftable recipes ({})", _profs.size(), _recipes.size(),
            _enabled ? "on" : "off");
    }

    // ---- handing things over ---------------------------------------------------------------------
    std::string ItemLink(uint32 itemId)
    {
        ItemTemplate const* p = sObjectMgr->GetItemTemplate(itemId);
        if (!p)
            return Acore::StringFormat("item {}", itemId);
        return Acore::StringFormat("|c{:08x}|Hitem:{}:0:0:0:0:0:0:0:0|h[{}]|h|r", ItemQualityColors[p->Quality < MAX_ITEM_QUALITY ? p->Quality : 0], itemId, p->Name1);
    }

    void GiveToPlayer(Player* player, Creature* bot, uint32 itemId, uint32 count, int32 randomPropertyId)
    {
        ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
        if (!proto || !count)
            return;
        uint32 noSpace = 0;
        ItemPosCountVec dest;
        InventoryResult const msg = player->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, count, &noSpace);
        uint32 stored = 0;
        if (!dest.empty() && (msg == EQUIP_ERR_OK || noSpace < count))
        {
            stored = msg == EQUIP_ERR_OK ? count : count - noSpace;
            if (Item* item = player->StoreNewItem(dest, itemId, true, randomPropertyId ? randomPropertyId : Item::GenerateItemRandomPropertyId(itemId)))
                player->SendNewItem(item, stored, true, false);
            else
                stored = 0;
        }
        uint32 left = count - stored;
        if (!left)
            return;
        // bags full: by mail
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        MailDraft draft(Acore::StringFormat("From {}", bot->GetName()), "Your bags were full, so I sent this along.");
        uint32 const maxStack = std::max<uint32>(proto->GetMaxStackSize(), 1u);
        uint8 items = 0;
        while (left && items < MAX_MAIL_ITEMS)
        {
            uint32 const n = std::min(left, maxStack);
            Item* item = Item::CreateItem(itemId, n, player);
            if (!item)
                break;
            // an item with a random enchantment went in the player's save queue as it was made: the mail has it now
            item->RemoveFromUpdateQueueOf(player);
            item->SaveToDB(trans);
            draft.AddItem(item);
            left -= n;
            ++items;
        }
        draft.SendMailTo(trans, MailReceiver(player), MailSender(MAIL_CREATURE, bot->GetEntry()), MAIL_CHECK_MASK_COPIED);
        CharacterDatabase.CommitTransaction(trans);
        ChatHandler(player->GetSession()).PSendSysMessage("|cff66ccff[{}]|r Your bags are full - I mailed you {}.", bot->GetName(), ItemLink(itemId));
    }

    // ---- crafting --------------------------------------------------------------------------------
    static std::string Lower(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return s;
    }

    static bool Knows(Skills const& s, std::unordered_set<uint32> const& learned, Recipe const& r)
    {
        return r.skill == s.craftSkill && r.req <= s.craftValue && (r.known || learned.contains(r.spellId));
    }

    static std::vector<Recipe const*> KnownRecipes(Creature const* bot)
    {
        std::vector<Recipe const*> out;
        std::lock_guard<std::mutex> lock(_lock);
        BotProf& prof = Profile(bot);
        auto it = _bySkill.find(prof.skills.craftSkill);
        if (it == _bySkill.end())
            return out;
        for (uint32 spell : it->second)
        {
            Recipe const& r = _recipes.at(spell);
            if (Knows(prof.skills, prof.learned, r))
                out.push_back(&r);
        }
        return out;
    }

    static char const* Difficulty(uint16 value, Recipe const& r)
    {
        if (value >= r.high)
            return "|cff808080grey|r";
        if (value >= (r.high + r.low) / 2)
            return "|cff40c040green|r";
        if (value >= r.low)
            return "|cffffff00yellow|r";
        return "|cffff8040orange|r";
    }

    void ShowProfessions(ChatHandler* handler, Creature* bot)
    {
        Skills const s = Get(bot);
        uint16 const cap = SkillCap(bot->GetLevel());
        handler->PSendSysMessage("|cff66ccff[{}]|r {} {}/{} (gathering {}), {} {}/{} - knows {} recipes.{}", bot->GetName(),
            SkillName(s.gatherSkill), s.gatherValue, cap, s.gatherOn ? "on" : "off", SkillName(s.craftSkill), s.craftValue, cap,
            uint32(KnownRecipes(bot).size()), _enabled ? "" : " (Professions are turned off: NpcBot.NikoCraft.Professions.Enable)");
    }

    void SetProfessions(ChatHandler* handler, Creature* bot, std::string const& gather, std::string const& craft)
    {
        uint16 g = 0, c = 0;
        for (NamedSkill const& n : Gathering)
            if (Lower(gather) == n.name)
                g = n.skill;
        for (NamedSkill const& n : Crafting)
            if (Lower(craft) == n.name)
                c = n.skill;
        if (!g || !c)
        {
            handler->SendSysMessage("Usage: .botprof set <mining|herbalism|skinning> <alchemy|blacksmithing|engineering|jewelcrafting|inscription|leatherworking|tailoring|enchanting|cooking|firstaid>");
            return;
        }
        {
            std::lock_guard<std::mutex> lock(_lock);
            Skills& s = Profile(bot).skills;
            uint16 const start = StartValue(bot->GetLevel());
            if (s.gatherSkill != g)
            {
                s.gatherSkill = g;
                s.gatherValue = start;
            }
            if (s.craftSkill != c)
            {
                s.craftSkill = c;
                s.craftValue = start;
            }
            Save(bot->GetEntry(), s);
        }
        ShowProfessions(handler, bot);
    }

    void SetGathering(ChatHandler* handler, Creature* bot, bool on)
    {
        {
            std::lock_guard<std::mutex> lock(_lock);
            Skills& s = Profile(bot).skills;
            s.gatherOn = on;
            Save(bot->GetEntry(), s);
        }
        ShowProfessions(handler, bot);
    }

    void ListRecipes(ChatHandler* handler, Player* player, Creature* bot, std::string const& search)
    {
        Skills const s = Get(bot);
        std::vector<Recipe const*> known = KnownRecipes(bot);
        std::string const needle = Lower(search);
        uint32 shown = 0, matches = 0;
        for (Recipe const* r : known)
        {
            ItemTemplate const* p = sObjectMgr->GetItemTemplate(r->product);
            if (!p || (!needle.empty() && Lower(p->Name1).find(needle) == std::string::npos))
                continue;
            ++matches;
            if (shown >= 12)
                continue;
            ++shown;
            std::string reagents;
            for (auto const& [item, cnt] : r->reagents)
            {
                if (!reagents.empty())
                    reagents += ", ";
                reagents += Acore::StringFormat("{}x {} ({})", cnt, ItemLink(item), player->GetItemCount(item));
            }
            handler->PSendSysMessage("  {} - {} - {} - |cffffffff.botcraft make {}|r", ItemLink(r->product), Difficulty(s.craftValue, *r),
                reagents.empty() ? std::string("no materials") : reagents, r->spellId);
        }
        handler->PSendSysMessage("|cff66ccff[{}]|r {} {} - {} of {} known recipes match{}.", bot->GetName(), SkillName(s.craftSkill), s.craftValue,
            matches, uint32(known.size()), matches > shown ? Acore::StringFormat(" (showing {}, search for more)", shown) : std::string());
    }

    uint32 PanelRecipes(Player* player, Creature* bot, std::string const& search, uint32 max, std::vector<PanelRecipe>& out)
    {
        Skills const s = Get(bot);
        std::string const needle = Lower(search);
        uint32 matches = 0;
        for (Recipe const* r : KnownRecipes(bot))
        {
            ItemTemplate const* p = sObjectMgr->GetItemTemplate(r->product);
            if (!p || (!needle.empty() && Lower(p->Name1).find(needle) == std::string::npos))
                continue;
            if (++matches > max)
                continue;
            uint32 canMake = r->reagents.empty() ? 99 : std::numeric_limits<uint32>::max();
            for (auto const& [item, cnt] : r->reagents)
                canMake = std::min<uint32>(canMake, cnt ? player->GetItemCount(item) / cnt : 0);
            PanelRecipe& pr = out.emplace_back();
            pr.spellId = r->spellId;
            pr.product = r->product;
            pr.difficulty = s.craftValue >= r->high ? 3 : s.craftValue >= (r->high + r->low) / 2 ? 2 : s.craftValue >= r->low ? 1 : 0;
            pr.canMake = canMake;
        }
        return matches;
    }

    static Recipe const* FindRecipe(Creature const* bot, std::string const& what)
    {
        std::vector<Recipe const*> known = KnownRecipes(bot);
        uint32 id = 0;
        size_t const link = what.find("|Hitem:");
        if (link != std::string::npos)
            id = uint32(std::strtoul(what.c_str() + link + 7, nullptr, 10));
        else if (!what.empty() && std::all_of(what.begin(), what.end(), [](unsigned char ch) { return std::isdigit(ch); }))
            id = uint32(std::strtoul(what.c_str(), nullptr, 10));
        if (id)
        {
            for (Recipe const* r : known)
                if (r->spellId == id)
                    return r;
            for (Recipe const* r : known)
                if (r->product == id)
                    return r;
            return nullptr;
        }
        std::string const needle = Lower(what);
        Recipe const* best = nullptr;
        for (Recipe const* r : known)
        {
            ItemTemplate const* p = sObjectMgr->GetItemTemplate(r->product);
            if (!p)
                continue;
            std::string const name = Lower(p->Name1);
            if (name == needle)
                return r;
            if (!best && name.find(needle) != std::string::npos)
                best = r;
        }
        return best;
    }

    void Craft(ChatHandler* handler, Player* player, Creature* bot, std::string const& what, uint32 count)
    {
        if (!_enabled)
        {
            handler->SendSysMessage("Professions are turned off (NpcBot.NikoCraft.Professions.Enable).");
            return;
        }
        if (bot->IsInCombat() || !bot->IsAlive() || player->GetDistance(bot) > 30.f)
        {
            handler->PSendSysMessage("{} needs to be with you and out of combat to craft.", bot->GetName());
            return;
        }
        Recipe const* r = FindRecipe(bot, what);
        if (!r)
        {
            handler->PSendSysMessage("{} doesn't know a recipe for '{}'. (.botcraft <name> lists what it knows)", bot->GetName(), what);
            return;
        }
        SpellInfo const* info = sSpellMgr->GetSpellInfo(r->spellId);
        if (!info)
            return;
        count = std::clamp<uint32>(count, 1u, 50u);
        uint32 made = 0, items = 0, skillUps = 0;
        for (; made < count; ++made)
        {
            bool enough = true;
            for (auto const& [item, cnt] : r->reagents)
                if (!player->HasItemCount(item, cnt))
                    enough = false;
            if (!enough)
                break;
            for (auto const& [item, cnt] : r->reagents)
                player->DestroyItemCount(item, cnt, true);
            uint32 const n = uint32(std::max<int32>(1, info->Effects[r->effect].CalcValue()));
            GiveToPlayer(player, bot, r->product, n);
            items += n;
            Skills const s = Get(bot);
            if (GainSkill(bot, false, GainChance(s.craftValue, r->high, (r->high + r->low) / 2, r->low)))
                ++skillUps;
        }
        if (!made)
        {
            std::string need;
            for (auto const& [item, cnt] : r->reagents)
            {
                if (!need.empty())
                    need += ", ";
                need += Acore::StringFormat("{}x {}", cnt, ItemLink(item));
            }
            handler->PSendSysMessage("|cff66ccff[{}]|r I need {} to make {}.", bot->GetName(), need, ItemLink(r->product));
            return;
        }
        bot->HandleEmoteCommand(EMOTE_ONESHOT_TALK);
        Skills const s = Get(bot);
        handler->PSendSysMessage("|cff66ccff[{}]|r Made {}x {}{}. ({} {}){}", bot->GetName(), items, ItemLink(r->product),
            made < count ? Acore::StringFormat(" - ran out of materials after {}", made) : std::string(), SkillName(s.craftSkill), s.craftValue,
            skillUps ? Acore::StringFormat(" +{} skill", skillUps) : std::string());
    }

    void LearnRecipes(ChatHandler* handler, Player* player, Creature* bot)
    {
        Skills const s = Get(bot);
        std::vector<Item*> recipeItems;
        auto consider = [&recipeItems](Item* item) {
            if (item && item->GetTemplate()->Class == ITEM_CLASS_RECIPE)
                recipeItems.push_back(item);
        };
        for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
            consider(player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
        for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
            if (Bag* bag = player->GetBagByPos(bagSlot))
                for (uint32 j = 0; j < bag->GetBagSize(); ++j)
                    consider(bag->GetItemByPos(uint8(j)));

        std::vector<std::pair<uint32, uint32>> toLearn; // item entry, spell
        for (Item* item : recipeItems)
        {
            ItemTemplate const* p = item->GetTemplate();
            if (p->RequiredSkill && (p->RequiredSkill != s.craftSkill || p->RequiredSkillRank > s.craftValue))
                continue;
            for (uint8 k = 0; k < MAX_ITEM_PROTO_SPELLS; ++k)
            {
                auto r = p->Spells[k].SpellId > 0 ? _recipes.find(uint32(p->Spells[k].SpellId)) : _recipes.end();
                if (r != _recipes.end() && r->second.skill == s.craftSkill)
                {
                    toLearn.emplace_back(p->ItemId, r->first);
                    break;
                }
            }
        }

        std::string learnedNames;
        uint32 learned = 0;
        for (auto const& [itemEntry, spell] : toLearn)
        {
            {
                std::lock_guard<std::mutex> lock(_lock);
                if (!Profile(bot).learned.insert(spell).second)
                    continue; // already knows it: keep the recipe
            }
            CharacterDatabase.Execute("REPLACE INTO nikocraft_bot_recipes (bot, spell) VALUES ({}, {})", bot->GetEntry(), spell);
            player->DestroyItemCount(itemEntry, 1, true);
            if (!learnedNames.empty())
                learnedNames += ", ";
            learnedNames += ItemLink(_recipes.at(spell).product);
            ++learned;
        }
        if (!learned)
            handler->PSendSysMessage("|cff66ccff[{}]|r You have no {} recipes in your bags that I can learn (skill {}).", bot->GetName(), SkillName(s.craftSkill), s.craftValue);
        else
            handler->PSendSysMessage("|cff66ccff[{}]|r Learned to make {}.", bot->GetName(), learnedNames);
    }
}

using namespace NikoCraftProfessions;

//////////////////////////////////////////////////////////////////////////////////////////////////////
// bot_ai members: gathering for the master
//////////////////////////////////////////////////////////////////////////////////////////////////////

namespace
{
    std::mutex ClaimLock;
    std::unordered_map<ObjectGuid, uint32> Claims; // node -> claimed at (ms); older than 90 s is stale (the bot left mid-gather)

    bool Claim(ObjectGuid guid)
    {
        uint32 const now = getMSTime();
        std::lock_guard<std::mutex> lock(ClaimLock);
        auto [it, fresh] = Claims.try_emplace(guid, now);
        if (fresh || getMSTimeDiff(it->second, now) > 90000)
        {
            it->second = now;
            return true;
        }
        return false;
    }

    void Release(ObjectGuid guid)
    {
        if (!guid)
            return;
        std::lock_guard<std::mutex> lock(ClaimLock);
        Claims.erase(guid);
    }

    inline bool TimeReached(uint32 stamp, uint32 now) { return int32(now - stamp) >= 0; }

    struct NodeCheck
    {
        Creature const* bot;
        Player const* master;
        uint32 lockType;
        uint16 value;
        float range;
        uint16 req = 0;
        bool operator()(GameObject* go)
        {
            if (!go->isSpawned() || go->GetGoType() != GAMEOBJECT_TYPE_CHEST || go->getLootState() != GO_READY)
                return false;
            if (!bot->IsWithinDist2d(go, range) || master->GetDistance2d(go) > 35.f || std::fabs(go->GetPositionZ() - bot->GetPositionZ()) > 8.f)
                return false;
            LockEntry const* lock = sLockStore.LookupEntry(go->GetGOInfo()->GetLockId());
            if (!lock)
                return false;
            for (uint8 i = 0; i < MAX_LOCK_CASE; ++i)
            {
                if (lock->Type[i] == LOCK_KEY_SKILL && lock->Index[i] == lockType && lock->Skill[i] <= value)
                {
                    range = bot->GetDistance2d(go);
                    req = uint16(lock->Skill[i]);
                    return true;
                }
            }
            return false;
        }
    };

    struct CorpseCheck
    {
        Creature const* bot;
        Player const* master;
        uint16 skill;
        uint16 value;
        float range;
        uint16 req = 0;
        bool operator()(Creature* c)
        {
            if (c->IsAlive() || !c->HasUnitFlag(UNIT_FLAG_SKINNABLE) || !c->GetCreatureTemplate()->SkinLootId)
                return false;
            if (c->GetCreatureTemplate()->GetRequiredLootSkill() != skill)
                return false;
            int32 const lvl = c->GetLevel();
            int32 const need = lvl < 10 ? 0 : lvl < 20 ? (lvl - 10) * 10 : lvl * 5;
            if (need > int32(value) || !bot->IsWithinDist2d(c, range) || master->GetDistance2d(c) > 35.f)
                return false;
            range = bot->GetDistance2d(c);
            req = uint16(std::max(need, 0));
            return true;
        }
    };
}

void bot_ai::_nikoProfessionStop()
{
    if (me->GetUInt32Value(UNIT_NPC_EMOTESTATE))
        me->SetEmoteState(EMOTE_ONESHOT_NONE);
    Release(_nikoProfTarget);
    _nikoProfTarget.Clear();
    _nikoProfStep = 0;
    _nikoProfTries = 0;
}

void bot_ai::_nikoProfessionUpdate()
{
    if (!NikoCraftProfessions::Enabled() || IAmFree() || IsTempBot() || !master || !master->IsPlayer())
        return;
    uint32 const now = getMSTime();
    bool const busy = !me->IsAlive() || !master->IsAlive() || me->IsInCombat() || master->IsInCombat() || me->GetVictim() ||
        master->IsInFlight() || me->GetVehicle() || me->GetMap()->IsBattlegroundOrArena() || master->GetMap() != me->GetMap() ||
        HasBotCommandState(BOT_COMMAND_STAY | BOT_COMMAND_FULLSTOP) || CCed(me, true);

    if (_nikoProfStep)
    {
        if (busy || master->GetDistance(me) > 45.f || TimeReached(_nikoProfGiveUp, now))
        {
            _nikoProfessionStop();
            return;
        }
        WorldObject* target = _nikoProfCorpse ? static_cast<WorldObject*>(ObjectAccessor::GetCreature(*me, _nikoProfTarget)) :
                                                static_cast<WorldObject*>(ObjectAccessor::GetGameObject(*me, _nikoProfTarget));
        if (!target)
        {
            _nikoProfessionStop();
            return;
        }
        if (_nikoProfStep == 1)
        {
            if (me->GetExactDist2d(&_nikoProfSpot) > 2.5f)
            {
                if (!me->isMoving())
                {
                    if (++_nikoProfTries > 8)
                    {
                        _nikoProfessionStop();
                        return;
                    }
                    me->GetMotionMaster()->Add(new PointMovementGenerator<Creature>(1, _nikoProfSpot.GetPositionX(), _nikoProfSpot.GetPositionY(),
                        _nikoProfSpot.GetPositionZ(), 0.0f, 0.0f, nullptr, true));
                }
                return;
            }
            if (me->IsMounted())
                DismountBot();
            me->StopMoving();
            me->SetFacingToObject(target);
            Skills const s = Get(me);
            me->SetEmoteState(s.gatherSkill == SKILL_MINING ? EMOTE_STATE_WORK_MINING : EMOTE_STATE_KNEEL);
            _nikoProfUntil = now + 3500;
            _nikoProfStep = 2;
            return;
        }
        if (!TimeReached(_nikoProfUntil, now))
            return;

        // done: hand it over
        Skills const s = Get(me);
        Loot loot;
        bool elite = false;
        if (_nikoProfCorpse)
        {
            Creature* corpse = target->ToCreature();
            if (corpse->IsAlive() || !corpse->HasUnitFlag(UNIT_FLAG_SKINNABLE))
            {
                _nikoProfessionStop();
                return;
            }
            elite = corpse->isElite();
            if (LootTemplate const* tmpl = LootTemplates_Skinning.GetLootFor(corpse->GetCreatureTemplate()->SkinLootId))
                tmpl->Process(loot, LootTemplates_Skinning, LOOT_MODE_DEFAULT, nullptr);
            corpse->RemoveUnitFlag(UNIT_FLAG_SKINNABLE);
        }
        else
        {
            GameObject* node = target->ToGameObject();
            if (!node->isSpawned() || node->getLootState() != GO_READY)
            {
                _nikoProfessionStop();
                return;
            }
            if (LootTemplate const* tmpl = LootTemplates_Gameobject.GetLootFor(node->GetGOInfo()->GetLootId()))
                tmpl->Process(loot, LootTemplates_Gameobject, LOOT_MODE_DEFAULT, nullptr);
            node->SetLootState(GO_JUST_DEACTIVATED);
        }

        std::string got;
        for (LootItem const& li : loot.items)
        {
            GiveToPlayer(master, me, li.itemid, li.count, li.randomPropertyId);
            if (!got.empty())
                got += ", ";
            got += li.count > 1 ? Acore::StringFormat("{}x {}", uint32(li.count), ItemLink(li.itemid)) : ItemLink(li.itemid);
        }
        uint32 const req = _nikoProfReq;
        uint32 chance = GainChance(s.gatherValue, req + 100, req + 50, req + 25);
        if (elite)
            chance *= 2;
        bool const up = GainSkill(me, true, chance);
        ChatHandler handler(master->GetSession());
        if (!got.empty())
            handler.PSendSysMessage("|cff66ccff[{}]|r gathered {} for you.", me->GetName(), got);
        if (up)
            handler.PSendSysMessage("|cff66ccff[{}]|r {} skill increased to {}.", me->GetName(), SkillName(s.gatherSkill), Get(me).gatherValue);
        _nikoProfessionStop();
        return;
    }

    if (busy || !TimeReached(_nikoProfNextScan, now))
        return;
    _nikoProfNextScan = now + 2000;
    if (master->IsMounted() && master->isMoving())
        return; // don't fall behind
    Skills const s = Get(me);
    if (!s.gatherOn || !s.gatherSkill || master->GetDistance(me) > 30.f)
        return;

    // a herb / vein (herbalism, mining) or a corpse to skin / herb / mine
    GameObject* node = nullptr;
    Creature* corpse = nullptr;
    uint16 req = 0;
    if (s.gatherSkill == SKILL_HERBALISM || s.gatherSkill == SKILL_MINING)
    {
        NodeCheck check{ me, master, uint32(s.gatherSkill == SKILL_MINING ? LOCKTYPE_MINING : LOCKTYPE_HERBALISM), s.gatherValue, 25.f };
        Acore::GameObjectLastSearcher<NodeCheck> searcher(me, node, check);
        Cell::VisitGridObjects(me, searcher, 25.f);
        req = check.req;
    }
    if (!node)
    {
        CorpseCheck check{ me, master, s.gatherSkill, s.gatherValue, 25.f };
        Acore::CreatureLastSearcher<CorpseCheck> searcher(me, corpse, check);
        Cell::VisitGridObjects(me, searcher, 25.f);
        req = check.req;
    }
    WorldObject* target = node ? static_cast<WorldObject*>(node) : static_cast<WorldObject*>(corpse);
    if (!target || !Claim(target->GetGUID()))
        return;

    _nikoProfTarget = target->GetGUID();
    _nikoProfCorpse = !node;
    _nikoProfReq = req;
    _nikoProfSpot = target->GetFirstCollisionPosition(1.5f, target->GetRelativeAngle(me));
    _nikoProfGiveUp = now + 30000;
    _nikoProfTries = 0;
    _nikoProfStep = 1;
}
