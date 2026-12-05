/*
 * NikoCraft: Lua methods for NPCBots.
 * Registered on [Creature] (bot queries/actions) and [Player] (owned bots).
 * Constants (BotEvents, BotRoles, BotCommand, BotRemoveType, BotClass) are defined in
 * lua_scripts/extensions/NpcBots.ext.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NPCBOTMETHODS_H
#define NPCBOTMETHODS_H

#include "bot_ai.h"
#include "nikocraft_bot_skill.h"
#include "nikocraft_bot_bond.h"
#include "nikocraft_roster.h"
#include "nikocraft_rivals.h"
#include "botdatamgr.h"
#include "botmgr.h"
#include "Channel.h"
#include "Chat.h"
#include "Group.h"
#include "World.h"
#include "WorldSessionMgr.h"
#include "nikocraft_botnames.h"
#include "nikocraft_auction.h"

namespace LuaNpcBot
{
    // ---------------------------------------------------------------------
    // Creature methods
    // ---------------------------------------------------------------------

    /**
     * Returns `true` if the [Creature] is an NPCBot (hired, wandering, battleground or dungeon bot).
     *
     * @return bool isNPCBot
     */
    int IsNPCBot(lua_State* L, Creature* creature)
    {
        Eluna::Push(L, creature->IsNPCBot());
        return 1;
    }

    /**
     * Returns `true` if the [Creature] is a pet belonging to an NPCBot.
     *
     * @return bool isNPCBotPet
     */
    int IsNPCBotPet(lua_State* L, Creature* creature)
    {
        Eluna::Push(L, creature->IsNPCBotPet());
        return 1;
    }

    /**
     * Returns `true` if the NPCBot has no player owner (wandering bots and unhired spawned bots).
     *
     * @return bool isFree
     */
    int IsFreeBot(lua_State* L, Creature* creature)
    {
        Eluna::Push(L, creature->IsNPCBot() && creature->IsFreeBot());
        return 1;
    }

    /**
     * Returns `true` if the NPCBot is a wandering bot (roams the world or was generated for a battleground).
     *
     * @return bool isWanderer
     */
    int IsWandererBot(lua_State* L, Creature* creature)
    {
        Eluna::Push(L, creature->IsNPCBot() && creature->IsWandererBot());
        return 1;
    }

    /**
     * Returns `true` if the NPCBot is temporary (generated for a battleground or a Dungeon Finder group).
     *
     * @return bool isTemp
     */
    int IsTempBot(lua_State* L, Creature* creature)
    {
        bot_ai const* ai = creature->GetBotAI();
        Eluna::Push(L, ai && ai->IsTempBot());
        return 1;
    }

    /**
     * Returns the [Player] who owns this NPCBot, or `nil` if it is free (wandering / unhired).
     *
     * @return [Player] owner
     */
    int GetBotOwner(lua_State* L, Creature* creature)
    {
        // Free bots use themselves as "master" internally; never hand that to Lua as a Player.
        Player* owner = creature->IsNPCBot() && !creature->IsFreeBot() ? creature->GetBotOwner() : nullptr;
        if (owner && owner->GetGUID().IsPlayer())
            Eluna::Push(L, owner);
        else
            Eluna::Push(L);
        return 1;
    }

    /**
     * Returns the NPCBot's class (see BotClass in NpcBots.ext), or 0 if not a bot.
     *
     * @return uint32 botClass
     */
    int GetBotClass(lua_State* L, Creature* creature)
    {
        bot_ai const* ai = creature->GetBotAI();
        Eluna::Push(L, ai ? uint32(ai->GetBotClass()) : 0u);
        return 1;
    }

    /**
     * Returns the NPCBot's talent specialization id, or 0 if not a bot.
     *
     * @return uint32 spec
     */
    int GetBotSpec(lua_State* L, Creature* creature)
    {
        bot_ai const* ai = creature->GetBotAI();
        Eluna::Push(L, ai ? uint32(ai->GetSpec()) : 0u);
        return 1;
    }

    /**
     * Returns the NPCBot's role bitmask (see BotRoles in NpcBots.ext).
     *
     * @return uint32 roles
     */
    int GetBotRoles(lua_State* L, Creature* creature)
    {
        bot_ai const* ai = creature->GetBotAI();
        Eluna::Push(L, ai ? ai->GetBotRoles() : 0u);
        return 1;
    }

    /**
     * Returns `true` if the NPCBot has any of the given role bits (see BotRoles in NpcBots.ext).
     *
     * @param uint32 roleMask
     * @return bool hasRole
     */
    int HasBotRole(lua_State* L, Creature* creature)
    {
        uint32 role = Eluna::CHECKVAL<uint32>(L, 2);
        bot_ai const* ai = creature->GetBotAI();
        Eluna::Push(L, ai && ai->HasRole(role));
        return 1;
    }

    /**
     * Returns the NPCBot's command state bitmask (see BotCommand in NpcBots.ext).
     *
     * @return uint32 commandState
     */
    int GetBotCommandState(lua_State* L, Creature* creature)
    {
        bot_ai const* ai = creature->GetBotAI();
        Eluna::Push(L, ai ? ai->GetBotCommandState() : 0u);
        return 1;
    }

    /**
     * Returns `true` if the NPCBot has the given command state bit set (see BotCommand in NpcBots.ext).
     *
     * @param uint32 state
     * @return bool hasState
     */
    int HasBotCommandState(lua_State* L, Creature* creature)
    {
        uint32 state = Eluna::CHECKVAL<uint32>(L, 2);
        bot_ai const* ai = creature->GetBotAI();
        Eluna::Push(L, ai && ai->HasBotCommandState(state));
        return 1;
    }

    /**
     * Sets the NPCBot's command state, e.g. BotCommand.FOLLOW or BotCommand.STAY. Only for owned bots.
     *
     * @param uint32 state
     * @param bool force = false
     * @return bool applied : `false` if the creature is not an owned bot
     */
    int SetBotCommandState(lua_State* L, Creature* creature)
    {
        uint32 state = Eluna::CHECKVAL<uint32>(L, 2);
        bool force = Eluna::CHECKVAL<bool>(L, 3, false);
        bot_ai* ai = creature->GetBotAI();
        if (!ai || creature->IsFreeBot())
        {
            Eluna::Push(L, false);
            return 1;
        }
        ai->SetBotCommandState(state, force);
        Eluna::Push(L, true);
        return 1;
    }

    /**
     * Returns how many units the NPCBot has killed since it spawned.
     *
     * @return uint32 kills
     */
    int GetBotKills(lua_State* L, Creature* creature)
    {
        bot_ai const* ai = creature->GetBotAI();
        Eluna::Push(L, ai ? uint32(ai->GetKillsCount()) : 0u);
        return 1;
    }

    /**
     * Returns how many players, player pets and bots the NPCBot has killed since it spawned.
     *
     * @return uint32 pvpKills
     */
    int GetBotPvPKills(lua_State* L, Creature* creature)
    {
        bot_ai const* ai = creature->GetBotAI();
        Eluna::Push(L, ai ? uint32(ai->GetPvPKillsCount()) : 0u);
        return 1;
    }

    /**
     * Returns the NPCBot's skill tier (NikoCraft skill tiers):
     * 1 = casual, 2 = veteran, 3 = gladiator, 0 = skill tiers are turned off.
     * Hired bots use NpcBot.NikoCraft.Skill.Hired; generated bots roll a tier when they spawn.
     *
     * @return uint8 tier
     */
    int GetBotSkill(lua_State* L, Creature* creature)
    {
        bot_ai const* ai = creature->GetBotAI();
        Eluna::Push(L, ai ? uint32(ai->GetSkillTier()) : 0u);
        return 1;
    }

    /**
     * Overrides the NPCBot's skill tier until it despawns (1 = casual, 2 = veteran, 3 = gladiator).
     * 0 removes the override. Returns false if the creature is not an NPCBot or the tier is invalid.
     *
     * @param uint8 tier
     * @return bool success
     */
    int SetBotSkill(lua_State* L, Creature* creature)
    {
        uint32 tier = Eluna::CHECKVAL<uint32>(L, 2);
        bot_ai* ai = creature->GetBotAI();
        if (!ai || tier > 3)
        {
            Eluna::Push(L, false);
            return 1;
        }
        ai->SetSkillTier(uint8(tier));
        Eluna::Push(L, true);
        return 1;
    }

    /**
     * Returns the NPCBot's skill in percent: 0 = casual, 50 = veteran, 100 = gladiator.
     * Hired bots grow from 0 to 100 with skill progression; generated bots are 0, 50 or 100.
     *
     * @return uint32 percent
     */
    int GetBotSkillProgress(lua_State* L, Creature* creature)
    {
        bot_ai const* ai = creature->GetBotAI();
        Eluna::Push(L, ai ? uint32(ai->GetSkillValue() * 100.f + 0.5f) : 0u);
        return 1;
    }

    /**
     * Returns the NPCBot's skill rank name: "Casual", "Seasoned", "Veteran", "Elite" or "Gladiator".
     *
     * @return string rank
     */
    int GetBotSkillRank(lua_State* L, Creature* creature)
    {
        bot_ai const* ai = creature->GetBotAI();
        Eluna::Push(L, ai ? NikoCraftSkill::RankName(ai->GetSkillValue()) : "");
        return 1;
    }

    /**
     * Returns the skill experience a hired NPCBot has earned with its owner (saved per bot).
     * NpcBot.NikoCraft.Skill.Progression.Gladiator experience means 100%.
     *
     * @return number experience
     */
    int GetBotExperience(lua_State* L, Creature* creature)
    {
        bot_ai const* ai = creature->GetBotAI();
        Eluna::Push(L, ai ? NikoCraftSkill::GetExperience(creature->GetEntry()) : 0.f);
        return 1;
    }

    /**
     * Sets the skill experience of a hired NPCBot (saved). Returns false for bots that don't use
     * skill progression (roaming, battleground, Dungeon Finder bots).
     *
     * @param number experience
     * @return bool success
     */
    int SetBotExperience(lua_State* L, Creature* creature)
    {
        float experience = Eluna::CHECKVAL<float>(L, 2);
        bot_ai* ai = creature->GetBotAI();
        if (!ai || !ai->IsSkillProgressionBot() || experience < 0.f)
        {
            Eluna::Push(L, false);
            return 1;
        }
        NikoCraftSkill::SetExperience(creature->GetEntry(), experience);
        ai->RefreshSkillValue();
        Eluna::Push(L, true);
        return 1;
    }

    /**
     * Returns the NPCBot's personality as four strings (NikoCraft personalities):
     * talk ("quiet", "normal", "chatty"), courage ("cautious", "steady", "brave"),
     * mood ("cheerful", "easygoing", "grumpy") and quirk ("joker", "foodie", "loremaster", "competitor",
     * "superstitious", "explorer", "penny-pincher", "gear-lover", "night owl", "poet").
     * Every bot has one (derived from its entry unless set).
     *
     *     local talk, courage, mood, quirk = bot:GetBotPersonality()
     *
     * @return string talk, string courage, string mood, string quirk
     */
    int GetBotPersonality(lua_State* L, Creature* creature)
    {
        if (!creature->GetBotAI())
            return 0;
        NikoCraftBond::Personality const p = NikoCraftBond::GetPersonality(creature->GetEntry());
        Eluna::Push(L, NikoCraftBond::TalkName(p.talk));
        Eluna::Push(L, NikoCraftBond::CourageName(p.courage));
        Eluna::Push(L, NikoCraftBond::MoodName(p.mood));
        Eluna::Push(L, NikoCraftBond::QuirkName(p.quirk));
        return 4;
    }

    /**
     * Sets the NPCBot's personality (saved): bot:SetBotPersonality(talk, courage, mood, quirk),
     * bot:SetBotPersonality("random") to reroll it, or bot:SetBotPersonality("reset") to go back to the
     * one derived from its entry. Names as returned by [Creature:GetBotPersonality] ("night_owl" also works).
     *
     * @param string talk
     * @param string courage = nil
     * @param string mood = nil
     * @param string quirk = nil
     * @return bool success
     */
    int SetBotPersonality(lua_State* L, Creature* creature)
    {
        std::string talk = Eluna::CHECKVAL<std::string>(L, 2);
        if (!creature->GetBotAI())
        {
            Eluna::Push(L, false);
            return 1;
        }
        if (talk == "random")
            NikoCraftBond::SetPersonality(creature->GetEntry(), NikoCraftBond::RandomPersonality());
        else if (talk == "reset")
            NikoCraftBond::ResetPersonality(creature->GetEntry());
        else
        {
            std::string courage = Eluna::CHECKVAL<std::string>(L, 3);
            std::string mood = Eluna::CHECKVAL<std::string>(L, 4);
            std::string quirk = Eluna::CHECKVAL<std::string>(L, 5);
            NikoCraftBond::Personality p;
            if (!NikoCraftBond::ParsePersonality(talk, courage, mood, quirk, p))
            {
                Eluna::Push(L, false);
                return 1;
            }
            NikoCraftBond::SetPersonality(creature->GetEntry(), p);
        }
        Eluna::Push(L, true);
        return 1;
    }

    /**
     * Returns the bond history of a hired NPCBot with its owner as a table, or nil if it has none:
     * level (0-4), levelName ("Acquaintance", "Companion", "Friend", "Close Friend", "Sworn Ally"), score,
     * hiredAt (unix time), seconds (time together), kills, bosses, levels, quests, deaths, ownerDeaths,
     * bgWins, arenaWins, pvpKills, firstBoss, lastBoss (names, may be "").
     *
     * @return table bond
     */
    int GetBotBond(lua_State* L, Creature* creature)
    {
        NikoCraftBond::BondData bond;
        if (!creature->GetBotAI() || !NikoCraftBond::GetBond(creature->GetEntry(), bond))
        {
            lua_pushnil(L);
            return 1;
        }
        lua_newtable(L);
        int const tbl = lua_gettop(L);
        auto setNumber = [L, tbl](char const* key, double value) { lua_pushstring(L, key); lua_pushnumber(L, value); lua_rawset(L, tbl); };
        auto setString = [L, tbl](char const* key, std::string const& value) { lua_pushstring(L, key); lua_pushstring(L, value.c_str()); lua_rawset(L, tbl); };
        uint8 const level = NikoCraftBond::BondLevel(bond);
        setNumber("level", level);
        setString("levelName", NikoCraftBond::BondLevelName(level));
        setNumber("score", NikoCraftBond::BondScore(bond));
        setNumber("hiredAt", bond.firstHired);
        setNumber("seconds", bond.stats[NikoCraftBond::STAT_SECONDS]);
        setNumber("kills", bond.stats[NikoCraftBond::STAT_KILLS]);
        setNumber("bosses", bond.stats[NikoCraftBond::STAT_BOSSES]);
        setNumber("levels", bond.stats[NikoCraftBond::STAT_LEVELS]);
        setNumber("quests", bond.stats[NikoCraftBond::STAT_QUESTS]);
        setNumber("deaths", bond.stats[NikoCraftBond::STAT_DEATHS]);
        setNumber("ownerDeaths", bond.stats[NikoCraftBond::STAT_OWNER_DEATHS]);
        setNumber("bgWins", bond.stats[NikoCraftBond::STAT_BG_WINS]);
        setNumber("arenaWins", bond.stats[NikoCraftBond::STAT_ARENA_WINS]);
        setNumber("pvpKills", bond.stats[NikoCraftBond::STAT_PVP_KILLS]);
        setString("firstBoss", bond.firstBoss);
        setString("lastBoss", bond.lastBoss);
        return 1;
    }

    /**
     * Returns when a persistent roaming bot ("regular") was first seen, as unix time, or 0 if the bot
     * is not a regular (NikoCraft roster).
     *
     * @return uint32 firstSeen
     */
    int GetBotFirstSeen(lua_State* L, Creature* creature)
    {
        Eluna::Push(L, creature->GetBotAI() ? NikoCraftRoster::FirstSeen(creature->GetEntry()) : 0u);
        return 1;
    }

    /**
     * Returns the rivalry of a regular roaming bot with a [Player] as a table, or nil if there is none:
     * botKills (times it killed the player), playerKills (times the player or their bots / pets killed it),
     * level (1 Grudge, 2 Rival, 3 Nemesis), levelName, lastKill (unix time), lastWinner (1 bot, 2 player).
     *
     * @param [Player] player
     * @return table rivalry
     */
    int GetBotRivalry(lua_State* L, Creature* creature)
    {
        Player* player = Eluna::CHECKOBJ<Player>(L, 2);
        NikoCraftRivals::Rivalry r;
        if (!creature->GetBotAI() || !player || !NikoCraftRivals::Get(creature->GetEntry(), player->GetGUID().GetCounter(), r))
        {
            lua_pushnil(L);
            return 1;
        }
        lua_newtable(L);
        int const tbl = lua_gettop(L);
        auto setNumber = [L, tbl](char const* key, double value) { lua_pushstring(L, key); lua_pushnumber(L, value); lua_rawset(L, tbl); };
        uint8 const level = NikoCraftRivals::LevelFor(r);
        setNumber("botKills", r.botKills);
        setNumber("playerKills", r.playerKills);
        setNumber("level", level);
        lua_pushstring(L, "levelName"); lua_pushstring(L, NikoCraftRivals::LevelName(level)); lua_rawset(L, tbl);
        setNumber("lastKill", r.lastKill);
        setNumber("lastWinner", r.lastWinner);
        return 1;
    }

    /**
     * Returns the [Player]'s rivals among regular roaming bots, strongest first, as an array of tables:
     * entry, name, botKills, playerKills, level (1 Grudge, 2 Rival, 3 Nemesis), levelName, lastKill,
     * lastWinner, online (bot is in the world right now) and, when online, botLevel, botClass, zoneId.
     *
     * @return table rivals
     */
    int GetRivals(lua_State* L, Player* player)
    {
        std::vector<NikoCraftRivals::Rivalry> const rivals = NikoCraftRivals::ForPlayer(player->GetGUID().GetCounter());
        lua_createtable(L, int(rivals.size()), 0);
        int const list = lua_gettop(L);
        int i = 0;
        for (NikoCraftRivals::Rivalry const& r : rivals)
        {
            lua_newtable(L);
            int const tbl = lua_gettop(L);
            auto setNumber = [L, tbl](char const* key, double value) { lua_pushstring(L, key); lua_pushnumber(L, value); lua_rawset(L, tbl); };
            auto setString = [L, tbl](char const* key, std::string const& value) { lua_pushstring(L, key); lua_pushstring(L, value.c_str()); lua_rawset(L, tbl); };
            uint8 const level = NikoCraftRivals::LevelFor(r);
            setNumber("entry", r.botEntry);
            setString("name", r.botName);
            setNumber("botKills", r.botKills);
            setNumber("playerKills", r.playerKills);
            setNumber("level", level);
            setString("levelName", NikoCraftRivals::LevelName(level));
            setNumber("lastKill", r.lastKill);
            setNumber("lastWinner", r.lastWinner);
            Creature const* bot = BotDataMgr::FindBot(r.botEntry);
            bool const online = bot && bot->IsInWorld();
            lua_pushstring(L, "online"); lua_pushboolean(L, online); lua_rawset(L, tbl);
            if (online)
            {
                setNumber("botLevel", bot->GetLevel());
                setNumber("botClass", bot->GetBotClass());
                setNumber("zoneId", bot->GetZoneId());
            }
            lua_rawseti(L, list, ++i);
        }
        return 1;
    }

    /**
     * Makes the NPCBot say a message (/say, heard by nearby players).
     * The optional target [Player] is sent as the message's target (insert names yourself with player:GetName()).
     *
     * @param string text
     * @param [Player] target = nil
     */
    int BotSay(lua_State* L, Creature* creature)
    {
        std::string text = Eluna::CHECKVAL<std::string>(L, 2);
        Player* target = Eluna::CHECKOBJ<Player>(L, 3, false);
        if (!creature->IsInWorld() || !creature->FindMap()) // NikoCraft: a bot between maps (teleporting, being dismissed) has no one around to hear it
            return 0;
        creature->Say(text, LANG_UNIVERSAL, target);
        return 0;
    }

    /**
     * Makes the NPCBot yell a message (/yell, heard in a wide radius).
     *
     * @param string text
     * @param [Player] target = nil
     */
    int BotYell(lua_State* L, Creature* creature)
    {
        std::string text = Eluna::CHECKVAL<std::string>(L, 2);
        Player* target = Eluna::CHECKOBJ<Player>(L, 3, false);
        if (!creature->IsInWorld() || !creature->FindMap()) // NikoCraft: a bot between maps (teleporting, being dismissed) has no one around to hear it
            return 0;
        creature->Yell(text, LANG_UNIVERSAL, target);
        return 0;
    }

    /**
     * Makes the NPCBot whisper a message to a [Player].
     *
     * @param string text
     * @param [Player] target
     */
    int BotWhisper(lua_State* L, Creature* creature)
    {
        std::string text = Eluna::CHECKVAL<std::string>(L, 2);
        Player* target = Eluna::CHECKOBJ<Player>(L, 3);
        creature->Whisper(text, LANG_UNIVERSAL, target);
        return 0;
    }


    /**
     * Returns the guild tag shown under the NPCBot's name, or `nil` if it has none (hero classes show their class instead).
     *
     * @return string guild
     */
    int GetBotGuild(lua_State* L, Creature* creature)
    {
        bot_ai const* ai = creature->GetBotAI();
        std::string const& sub = creature->GetCreatureTemplate()->SubName;
        if (ai && ai->GetBotClass() < BOT_CLASS_EX_START && !sub.empty())
            Eluna::Push(L, sub);
        else
            Eluna::Push(L);
        return 1;
    }

    /**
     * Posts a message as the NPCBot in a public chat channel, the way a player would:
     * "General", "Trade", "LocalDefense", "GuildRecruitment" or "LookingForGroup" (any channel whose
     * name starts with the given text). Only players of the bot's faction who have joined such a
     * channel see it (unless cross-faction channels are enabled). Returns how many players got it.
     *
     * @param string channel : channel name prefix, e.g. "General"
     * @param string text
     * @return uint32 recipients
     */
    int BotChannelSay(lua_State* L, Creature* creature)
    {
        std::string prefix = Eluna::CHECKVAL<std::string>(L, 2);
        std::string text = Eluna::CHECKVAL<std::string>(L, 3);
        uint32 sent = 0;
        if (creature->IsNPCBot() && !prefix.empty() && !text.empty())
        {
            TeamId team = NikoCraftBotNames::TeamForRace(creature->GetRace());
            bool twoSide = sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_CHANNEL);
            // NikoCraft: the client names a channel line's sender with a player name query, never for a creature guid
            // (the line showed with no name) - send it from the bot's player-style stand-in guid, which name queries
            // answer with the bot's name (bot guild chat does the same)
            ObjectGuid const sender = NikoCraftAuction::BotPlayerGuid(creature);
            for (auto const& [accountId, session] : sWorldSessionMgr->GetAllSessions())
            {
                Player* player = session ? session->GetPlayer() : nullptr;
                if (!player || !player->IsInWorld())
                    continue;
                if (!twoSide && team != TEAM_NEUTRAL && player->GetTeamId() != team)
                    continue;
                for (Channel const* channel : player->GetJoinedChannels())
                {
                    if (!channel || channel->GetName().rfind(prefix, 0) != 0)
                        continue;
                    WorldPacket data;
                    ChatHandler::BuildChatPacket(data, CHAT_MSG_CHANNEL, LANG_UNIVERSAL, sender, ObjectGuid::Empty, text,
                        0, creature->GetName(), "", 0, false, channel->GetName());
                    player->SendDirectMessage(&data);
                    ++sent;
                    break;
                }
            }
        }
        Eluna::Push(L, sent);
        return 1;
    }

    /**
     * Makes an owned NPCBot speak in party-colored chat to its owner's group (or just the owner).
     *
     * @param string text
     * @return bool sent : `false` if the bot has no player owner
     */
    int BotPartySay(lua_State* L, Creature* creature)
    {
        std::string text = Eluna::CHECKVAL<std::string>(L, 2);
        Player* owner = creature->IsNPCBot() && !creature->IsFreeBot() ? creature->GetBotOwner() : nullptr;
        if (!owner || !owner->GetGUID().IsPlayer() || text.empty())
        {
            Eluna::Push(L, false);
            return 1;
        }
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_MONSTER_PARTY, LANG_UNIVERSAL, creature, owner, text);
        if (Group* group = owner->GetGroup())
            group->BroadcastPacket(&data, false);
        else
            owner->SendDirectMessage(&data);
        Eluna::Push(L, true);
        return 1;
    }

    // ---------------------------------------------------------------------
    // Global functions
    // ---------------------------------------------------------------------

    /**
     * Returns a table of NPCBots ([Creature] objects): hired, persistent, roaming, battleground and dungeon bots.
     *
     * @param bool inWorldOnly = true : skip bots that are currently not in the world (e.g. hidden unhired bots)
     * @return table bots
     */
    int GetNpcBots(lua_State* L)
    {
        bool inWorldOnly = Eluna::CHECKVAL<bool>(L, 1, true);
        lua_newtable(L);
        int tbl = lua_gettop(L);
        uint32 i = 0;
        {
            std::shared_lock lock(*BotDataMgr::GetLock());
            for (Creature const* bot : BotDataMgr::GetExistingNPCBots())
            {
                if (!bot || (inWorldOnly && !bot->IsInWorld()))
                    continue;
                Eluna::Push(L, const_cast<Creature*>(bot));
                lua_rawseti(L, tbl, ++i);
            }
        }
        lua_settop(L, tbl);
        return 1;
    }

    /**
     * Returns the guild names bots of a team can belong to (faction guilds + cross-faction guilds).
     *
     * @param uint32 team : 0 = Alliance, 1 = Horde
     * @return table guildNames
     */
    int GetBotGuildNames(lua_State* L)
    {
        uint32 team = Eluna::CHECKVAL<uint32>(L, 1);
        std::vector<std::string> names = NikoCraftBotNames::GuildList(team == 1 ? TEAM_HORDE : TEAM_ALLIANCE);
        lua_createtable(L, int(names.size()), 0);
        int tbl = lua_gettop(L);
        for (size_t i = 0; i < names.size(); ++i)
        {
            Eluna::Push(L, names[i]);
            lua_rawseti(L, tbl, int(i + 1));
        }
        lua_settop(L, tbl);
        return 1;
    }

    // ---------------------------------------------------------------------
    // Player methods
    // ---------------------------------------------------------------------

    /**
     * Returns a table of the [Player]'s hired NPCBots ([Creature] objects).
     *
     * @return table bots
     */
    int GetBots(lua_State* L, Player* player)
    {
        lua_newtable(L);
        int tbl = lua_gettop(L);
        uint32 i = 0;
        if (player->HaveBot())
        {
            for (auto const& [guid, bot] : *player->GetBotMgr()->GetBotMap())
            {
                if (!bot)
                    continue;
                Eluna::Push(L, bot);
                lua_rawseti(L, tbl, ++i);
            }
        }
        lua_settop(L, tbl);
        return 1;
    }

    /**
     * Returns how many NPCBots the [Player] has hired.
     *
     * @return uint32 count
     */
    int GetBotCount(lua_State* L, Player* player)
    {
        Eluna::Push(L, player->HaveBot() ? uint32(player->GetBotMgr()->GetNpcBotsCount()) : 0u);
        return 1;
    }

    /**
     * Returns `true` if the [Player] has at least one hired NPCBot.
     *
     * @return bool hasBots
     */
    int HasBots(lua_State* L, Player* player)
    {
        Eluna::Push(L, player->HaveBot());
        return 1;
    }
};

#endif
