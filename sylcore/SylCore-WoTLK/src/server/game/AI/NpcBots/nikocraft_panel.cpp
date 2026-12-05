/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The server side of the NikoCraft addon panel - see nikocraft_panel.h for the protocol.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_panel.h"
#include "nikocraft_bot_bond.h"
#include "nikocraft_bot_guild.h"
#include "nikocraft_bot_skill.h"
#include "nikocraft_professions.h"
#include "nikocraft_tactics.h"
#include "bot_ai.h"
#include "botdatamgr.h"
#include "botmgr.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "StringFormat.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <cstdlib>
#include <string_view>
#include <type_traits>
#include <vector>

namespace NikoCraftPanel
{
    static bool _enabled = true;
    static constexpr uint32 PROTOCOL = 1;
    static std::string const PREFIX = "NikoCraft\t";
    static constexpr size_t MAX_MESSAGE = 254; // the client's limit for prefix + tab + message

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Panel.Enable", true);
    }

    bool Enabled() { return _enabled; }

    // ---- messages --------------------------------------------------------------------------------
    static std::string Clean(std::string s)
    {
        for (char& c : s)
            if (c == '\t' || c == '\n' || c == '\r')
                c = ' ';
        return s;
    }

    // one record: a tag and tab separated fields
    struct Line
    {
        std::string text;
        explicit Line(char const* tag) : text(tag) { }
        Line& operator<<(std::string const& s) { text += '\t'; text += Clean(s); return *this; }
        Line& operator<<(char const* s) { return *this << std::string(s ? s : ""); }
        template<typename T> requires std::is_arithmetic_v<T>
        Line& operator<<(T v) { text += '\t'; text += std::to_string(v); return *this; }
    };

    // never cut a UTF-8 character in half
    static size_t CutAt(std::string const& s, size_t max)
    {
        if (s.size() <= max)
            return s.size();
        size_t cut = max;
        while (cut > 0 && (uint8(s[cut]) & 0xC0) == 0x80)
            --cut;
        return cut;
    }

    static void Send(Player* player, std::string const& body)
    {
        std::string msg = PREFIX + body;
        msg.resize(CutAt(msg, MAX_MESSAGE));
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player, player, msg);
        player->SendDirectMessage(&data);
    }

    static void Send(Player* player, Line const& line) { Send(player, line.text); }

    // command output: long lines go in pieces
    static void SendOutput(Player* player, std::string text)
    {
        size_t const room = MAX_MESSAGE - PREFIX.size() - 2;
        while (!text.empty())
        {
            size_t const cut = CutAt(text, room);
            Send(player, "M\t" + Clean(text.substr(0, cut)));
            text.erase(0, cut);
        }
    }

    // runs chat commands for the player and keeps what they print
    class PanelHandler : public ChatHandler
    {
    public:
        explicit PanelHandler(WorldSession* session) : ChatHandler(session) { }

        using ChatHandler::SendSysMessage;
        void SendSysMessage(std::string_view str, bool escapeCharacters) override
        {
            std::string body(str);
            if (escapeCharacters)
            {
                std::string escaped;
                for (char c : body)
                {
                    escaped += c;
                    if (c == '|')
                        escaped += '|';
                }
                body.swap(escaped);
            }
            size_t start = 0;
            while (true)
            {
                size_t const nl = body.find('\n', start);
                lines.push_back(body.substr(start, nl == std::string::npos ? std::string::npos : nl - start));
                if (nl == std::string::npos)
                    break;
                start = nl + 1;
            }
        }

        std::vector<std::string> lines;
    };

    // ---- bots ------------------------------------------------------------------------------------
    static Creature* MyBot(Player* player, uint32 entry)
    {
        BotMgr* mgr = player->GetBotMgr();
        if (!entry || !mgr)
            return nullptr;
        for (auto const& [guid, bot] : *mgr->GetBotMap())
            if (bot && bot->GetEntry() == entry && bot->GetBotAI())
                return bot;
        return nullptr;
    }

    static char const* ClassName(uint8 botClass)
    {
        switch (botClass)
        {
            case BOT_CLASS_WARRIOR:      return "Warrior";
            case BOT_CLASS_PALADIN:      return "Paladin";
            case BOT_CLASS_HUNTER:       return "Hunter";
            case BOT_CLASS_ROGUE:        return "Rogue";
            case BOT_CLASS_PRIEST:       return "Priest";
            case BOT_CLASS_DEATH_KNIGHT: return "Death Knight";
            case BOT_CLASS_SHAMAN:       return "Shaman";
            case BOT_CLASS_MAGE:         return "Mage";
            case BOT_CLASS_WARLOCK:      return "Warlock";
            case BOT_CLASS_DRUID:        return "Druid";
            case BOT_CLASS_BM:           return "Blademaster";
            case BOT_CLASS_SPHYNX:       return "Obsidian Destroyer";
            case BOT_CLASS_ARCHMAGE:     return "Archmage";
            case BOT_CLASS_DREADLORD:    return "Dreadlord";
            case BOT_CLASS_SPELLBREAKER: return "Spell Breaker";
            case BOT_CLASS_DARK_RANGER:  return "Dark Ranger";
            case BOT_CLASS_NECROMANCER:  return "Necromancer";
            case BOT_CLASS_SEA_WITCH:    return "Sea Witch";
            case BOT_CLASS_CRYPT_LORD:   return "Crypt Lord";
            default:                     return "Bot";
        }
    }

    static std::string SpecName(Player* player, uint8 spec)
    {
        if (spec == 0 || spec >= BOT_SPEC_DEFAULT)
            return "";
        return bot_ai::LocalizedNpcText(player, BotDataMgr::TextForSpec(spec));
    }

    // 0 following, 1 holding (stand still), 2 fully stopped, 3 something else (an order)
    static uint32 State(bot_ai const* ai)
    {
        if (ai->HasBotCommandState(BOT_COMMAND_FULLSTOP))
            return 2;
        if (ai->HasBotCommandState(BOT_COMMAND_STAY))
            return 1;
        if (ai->HasBotCommandState(BOT_COMMAND_FOLLOW))
            return 0;
        return 3;
    }

    static void SendList(Player* player)
    {
        Send(player, "b");
        if (BotMgr* mgr = player->GetBotMgr())
        {
            std::vector<Creature*> bots;
            for (auto const& [guid, bot] : *mgr->GetBotMap())
                if (bot && bot->GetBotAI())
                    bots.push_back(bot);
            std::sort(bots.begin(), bots.end(), [](Creature const* a, Creature const* b) { return a->GetName() < b->GetName(); });
            for (Creature* bot : bots)
            {
                bot_ai const* ai = bot->GetBotAI();
                uint32 flags = 0;
                if (!bot->IsAlive())
                    flags |= 1;
                if (bot->IsInCombat())
                    flags |= 2;
                if (!bot->IsInWorld() || bot->GetMapId() != player->GetMapId() || bot->GetDistance(player) > 150.f)
                    flags |= 4;
                Powers const pt = bot->getPowerType();
                uint32 const maxPower = bot->GetMaxPower(pt);
                Line l("B");
                l << bot->GetEntry() << bot->GetName() << uint32(ai->GetBotClass()) << uint32(BotMgr::GetBotPlayerClass(bot)) << uint32(bot->GetLevel())
                  << SpecName(player, ai->GetSpec()) << uint32(ai->GetBotRoles() & BOT_ROLE_MASK_MAIN) << uint32(bot->GetHealthPct())
                  << (maxPower ? uint32(uint64(bot->GetPower(pt)) * 100 / maxPower) : 0u) << uint32(pt) << State(ai) << flags
                  << ClassName(ai->GetBotClass());
                Send(player, l);
            }
        }
        Send(player, "E\tB");
    }

    static void SendDetail(Player* player, Creature* bot)
    {
        bot_ai const* ai = bot->GetBotAI();
        uint32 const entry = bot->GetEntry();

        std::string skill;
        uint32 skillPct = 0, xp = 0, xpMax = 0;
        if (NikoCraftSkill::Enabled())
        {
            float const value = ai->GetSkillValue();
            skill = NikoCraftSkill::RankName(value);
            skillPct = uint32(value * 100.f + 0.5f);
            if (NikoCraftSkill::ProgressionEnabled())
            {
                xp = uint32(NikoCraftSkill::GetExperience(entry));
                xpMax = uint32(NikoCraftSkill::ExperienceForGladiator());
            }
        }
        std::string personality, bond;
        if (NikoCraftBond::PersonalityEnabled())
        {
            NikoCraftBond::Personality const p = NikoCraftBond::GetPersonality(entry);
            personality = Acore::StringFormat("{}, {}, {}, {}", NikoCraftBond::TalkName(p.talk), NikoCraftBond::CourageName(p.courage),
                NikoCraftBond::MoodName(p.mood), NikoCraftBond::QuirkName(p.quirk));
        }
        NikoCraftBond::BondData data;
        if (NikoCraftBond::BondEnabled() && NikoCraftBond::GetBond(entry, data))
            bond = NikoCraftBond::BondLevelName(NikoCraftBond::BondLevel(data));
        std::string professions;
        if (NikoCraftProfessions::Enabled())
        {
            NikoCraftProfessions::Skills const s = NikoCraftProfessions::Get(bot);
            professions = Acore::StringFormat("{} {}, {} {}", NikoCraftProfessions::SkillName(s.gatherSkill), s.gatherValue,
                NikoCraftProfessions::SkillName(s.craftSkill), s.craftValue);
        }
        std::pair<float, float> const gs = ai->GetBotGearScores();

        Line l("D");
        l << entry << bot->GetName() << ClassName(ai->GetBotClass()) << uint32(BotMgr::GetBotPlayerClass(bot)) << uint32(bot->GetLevel())
          << uint32(ai->GetSpec()) << SpecName(player, ai->GetSpec()) << uint32(ai->GetBotRoles() & BOT_ROLE_MASK_MAIN)
          << uint32(ai->GetAverageItemLevel() + 0.5f) << uint32(gs.first + 0.5f) << skill << skillPct << xp << xpMax << bond << personality << professions;
        Send(player, l);

        for (uint8 slot = 0; slot < BOT_INVENTORY_SIZE; ++slot)
        {
            Item const* item = ai->GetEquips(slot);
            ItemTemplate const* proto = item ? item->GetTemplate() : nullptr;
            if (!proto)
                continue;
            Line q("Q");
            q << entry << uint32(slot) << proto->ItemId << uint32(proto->Quality) << proto->Name1;
            Send(player, q);
        }
        for (uint8 spec = 1; spec < BOT_SPEC_DEFAULT; ++spec)
        {
            if (!BotDataMgr::IsValidSpecForClass(ai->GetBotClass(), spec))
                continue;
            Line s("S");
            s << entry << uint32(spec) << SpecName(player, spec);
            Send(player, s);
        }
        Send(player, "E\tD");
    }

    static void SendTactics(Player* player)
    {
        NikoCraftTactics::Settings const s = NikoCraftTactics::Get(player->GetGUID().GetCounter());
        Line l("T");
        l << uint32(s.formation) << uint32(s.tactic) << uint32(s.flags) << uint32(NikoCraftTactics::Enabled());
        Send(player, l);
    }

    static void SendProfessions(Player* player, Creature* bot, std::string const& search)
    {
        NikoCraftProfessions::Skills const s = NikoCraftProfessions::Get(bot);
        std::vector<NikoCraftProfessions::PanelRecipe> recipes;
        uint32 const matches = NikoCraftProfessions::PanelRecipes(player, bot, search, 60, recipes);
        Line p("P");
        p << bot->GetEntry() << NikoCraftProfessions::SkillName(s.gatherSkill) << uint32(s.gatherValue) << NikoCraftProfessions::SkillName(s.craftSkill)
          << uint32(s.craftValue) << uint32(NikoCraftProfessions::SkillCap(bot->GetLevel())) << uint32(s.gatherOn) << matches
          << uint32(NikoCraftProfessions::Enabled());
        Send(player, p);
        for (NikoCraftProfessions::PanelRecipe const& r : recipes)
        {
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(r.product);
            if (!proto)
                continue;
            Line l("R");
            l << r.spellId << r.product << uint32(proto->Quality) << uint32(r.difficulty) << r.canMake << proto->Name1;
            Send(player, l);
        }
        Send(player, "E\tP");
    }

    // ---- commands and actions --------------------------------------------------------------------
    static bool Allowed(std::string_view cmd)
    {
        static char const* const allowed[] = {
            "npcbot command ", "npcbot recall", "npcbot info", "npcbot gs", "npcbot hide", "npcbot unhide", "npcbot distance",
            "npcbot revive", "npcbot vehicle", "botprof", "botcraft", "formation", "tactics", "botguild", "ladder", "ahbots",
            "wgbots", "worldpvp", "bounty", "bgroles", "duel", "botmech" };
        for (char const* prefix : allowed)
            if (cmd.starts_with(prefix))
                return true;
        return false;
    }

    static void Done(Player* player, bool ok) { Send(player, ok ? "O\t1" : "O\t0"); }

    static void RunCommand(Player* player, Creature* bot, std::string cmd)
    {
        while (!cmd.empty() && (cmd[0] == '.' || cmd[0] == ' '))
            cmd.erase(0, 1);
        if (!Allowed(cmd))
        {
            SendOutput(player, "The panel can't run that command.");
            Done(player, false);
            return;
        }
        // the bot commands work on the selection: select the bot (or yourself = all bots) just for the command
        ObjectGuid const before = player->GetTarget();
        player->SetSelection(bot ? bot->GetGUID() : player->GetGUID());
        PanelHandler handler(player->GetSession());
        bool const ok = handler._ParseCommands(cmd) && !handler.HasSentErrorMessage();
        player->SetSelection(before);
        for (std::string const& line : handler.lines)
            if (!line.empty())
                SendOutput(player, line);
        Done(player, ok);
    }

    static void DoAction(Player* player, Creature* bot, std::string const& what, std::string const& arg)
    {
        bot_ai* ai = bot->GetBotAI();
        uint32 const value = uint32(std::strtoul(arg.c_str(), nullptr, 10));
        if (what == "role")
        {
            // one main role at a time (tank, off-tank, dps, heal, ranged)
            if (!value || !(value & BOT_ROLE_MASK_MAIN) || (value & (value - 1)) || (value & ~BOT_ROLE_MASK_MAIN))
            {
                Done(player, false);
                return;
            }
            ai->ToggleRole(value, true);
            Done(player, true);
            return;
        }
        if (what == "spec")
        {
            if (bot->IsInCombat())
                SendOutput(player, Acore::StringFormat("{} can't change spec in combat.", bot->GetName()));
            else if (value < 1 || value >= BOT_SPEC_DEFAULT || !BotDataMgr::IsValidSpecForClass(ai->GetBotClass(), uint8(value)))
                SendOutput(player, "That's not a spec for this class.");
            else
            {
                ai->SetSpec(uint8(value));
                SendOutput(player, Acore::StringFormat("{} is now {}.", bot->GetName(), SpecName(player, uint8(value))));
                Done(player, true);
                return;
            }
            Done(player, false);
            return;
        }
        Done(player, false);
    }

    static std::vector<std::string> Split(std::string const& s)
    {
        std::vector<std::string> out;
        size_t start = 0;
        while (true)
        {
            size_t const tab = s.find('\t', start);
            out.push_back(s.substr(start, tab == std::string::npos ? std::string::npos : tab - start));
            if (tab == std::string::npos)
                break;
            start = tab + 1;
        }
        return out;
    }

    bool HandleAddonMessage(WorldSession* session, std::string const& msg)
    {
        if (msg.compare(0, PREFIX.size(), PREFIX) != 0)
            return false;
        Player* player = session ? session->GetPlayer() : nullptr;
        if (!player || !player->IsInWorld() || msg.size() <= PREFIX.size())
            return true;

        char const op = msg[PREFIX.size()];
        std::vector<std::string> const args = Split(msg.substr(PREFIX.size() + 1));
        uint32 const entry = uint32(std::strtoul(args[0].c_str(), nullptr, 10));
        std::string const arg1 = args.size() > 1 ? args[1] : std::string();
        std::string const arg2 = args.size() > 2 ? args[2] : std::string();

        if (op == 'H')
        {
            // features: 1 professions, 2 tactics, 4 bot guild, 8 skill, 16 bond
            uint32 features = 0;
            if (NikoCraftProfessions::Enabled())
                features |= 1;
            if (NikoCraftTactics::Enabled())
                features |= 2;
            if (NikoCraftBotGuild::Enabled())
                features |= 4;
            if (NikoCraftSkill::Enabled())
                features |= 8;
            if (NikoCraftBond::BondEnabled())
                features |= 16;
            Line l("H");
            l << PROTOCOL << uint32(_enabled) << features;
            Send(player, l);
            return true;
        }
        if (!_enabled)
            return true;

        switch (op)
        {
            case 'L':
                SendList(player);
                break;
            case 'T':
                SendTactics(player);
                break;
            case 'D':
            case 'P':
            case 'A':
            {
                Creature* bot = MyBot(player, entry);
                if (!bot)
                {
                    Line gone("G"); // not (any more) one of your bots
                    gone << entry;
                    Send(player, gone);
                    if (op == 'A')
                        Done(player, false);
                    break;
                }
                if (op == 'D')
                    SendDetail(player, bot);
                else if (op == 'P')
                    SendProfessions(player, bot, arg1);
                else
                    DoAction(player, bot, arg1, arg2);
                break;
            }
            case 'C':
            {
                Creature* bot = entry ? MyBot(player, entry) : nullptr;
                if (entry && !bot)
                {
                    SendOutput(player, "That bot isn't with you any more.");
                    Done(player, false);
                    break;
                }
                RunCommand(player, bot, arg1);
                break;
            }
            default:
                break;
        }
        return true;
    }
}
