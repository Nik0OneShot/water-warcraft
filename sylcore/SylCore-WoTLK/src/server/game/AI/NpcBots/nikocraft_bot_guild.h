/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The bot guild: your guild filled with the roaming regulars.
 *
 *   - .botguild join <name> creates a real guild named after one of the bot guilds you see on regulars
 *     (you are its Guild Master) and the regulars wearing that tag join it, topped up to about a dozen
 *     with guildless regulars of your side near your level;
 *   - they show in the guild window (level, class, zone, rank, notes) and come and go online like
 *     players - busy evenings, quiet nights - with "... has come online";
 *   - guild chat: they greet you, cheer your level-ups and achievements, ding their own levels, chat now
 *     and then and answer you (hi, lfg / help, thanks, gz, bye...);
 *   - meet-ups: every hour or two an officer calls one in the nearest capital, the members walk there
 *     (daily routines) and hang out, and each one there puts a little into the guild bank;
 *   - .botguild invite (target a regular of your side) recruits it - most guildless ones say yes, guilded
 *     ones sometimes; .botguild kick <name> sends one off. Works in any guild you're in.
 *
 * Members use the regulars' player-style guids (nikocraft_auction.cpp) so names show everywhere.
 * Whispering them isn't possible (they're not characters).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_BOT_GUILD_H
#define NIKOCRAFT_BOT_GUILD_H

#include "Define.h"

#include <string>
#include <vector>

class ChatHandler;
class Creature;
class Player;

namespace WorldPackets { namespace Guild { struct GuildRosterMemberData; } }

namespace NikoCraftBotGuild
{
    void LoadConfig();
    bool Enabled();
    void Load();                 // startup (after the guilds are loaded)
    void Update(uint32 diff);    // world thread

    // Guild::HandleRoster: the regulars of this guild
    void AddRosterMembers(uint32 guildId, std::vector<WorldPackets::Guild::GuildRosterMemberData>& out);

    // hooks
    void OnPlayerLogin(Player* player);
    void OnPlayerLevelUp(Player* player);
    void OnPlayerAchievement(Player* player);
    void OnPlayerGuildChat(Player* player, std::string const& msg);
    void OnBotLevelUp(Creature* bot, uint8 newLevel);

    // commands
    void Show(ChatHandler* handler, Player* player);
    void Join(ChatHandler* handler, Player* player, std::string const& name);
    void Invite(ChatHandler* handler, Player* player, Creature* bot);
    void Kick(ChatHandler* handler, Player* player, std::string const& name);
    void MeetUpNow(ChatHandler* handler, Player* player);
}

#endif
