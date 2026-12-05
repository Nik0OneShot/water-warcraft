/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Player-like identities for bots:
 *   - generated, race- and gender-appropriate names for roaming / battleground / dungeon bots
 *     (a fresh name every time such a bot is generated; never repeated within a session)
 *   - fictional guild tags shown under bot names (instead of "<Warrior Bot>")
 *
 * Settings (npcbots.conf): NpcBot.NikoCraft.Names.Enable, NpcBot.NikoCraft.Guilds.Enable,
 * NpcBot.NikoCraft.Guilds.Chance
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_BOTNAMES_H
#define NIKOCRAFT_BOTNAMES_H

#include "Define.h"
#include "SharedDefines.h"
#include <string>
#include <vector>

namespace NikoCraftBotNames
{
    void LoadConfig();
    bool NamesEnabled();
    bool GuildsEnabled();

    // TEAM_NEUTRAL for races that are neither Alliance nor Horde
    TeamId TeamForRace(uint8 race);

    // New unique, valid WoW-style name for a bot of this race/gender (0 male, 1 female).
    // Returns an empty string if the race has no name table.
    std::string GenerateName(uint8 race, uint8 gender);

    // Marks a name as taken for this session (persistent roaming bots keep theirs)
    void ReserveName(std::string const& name);

    // Random guild for a newly generated bot of this race, or "" (guildless).
    std::string PickGuild(uint8 race);

    // Stable guild for a persistent bot (same result every start), or "".
    std::string GuildForEntry(uint32 entry, uint8 race);

    // All guild names a player of this team can see on bots (faction guilds + cross-faction guilds).
    std::vector<std::string> GuildList(TeamId team);

    // Replace "<Class Bot>" subnames of persistent bot templates: guild tags for normal classes,
    // plain class names for hero classes. Call once at startup.
    void ApplyToBotTemplates();
}

#endif
