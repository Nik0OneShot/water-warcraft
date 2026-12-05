/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Loads the bot identity (plus arena AI and skill tier) settings and gives persistent bots (hire pool etc.) guild tags or
 * plain hero class names instead of "<Class Bot>". Generated names for roaming / battleground /
 * dungeon bots are applied where NPCBots creates them (botdatamgr.cpp, nikocraft_botnames.cpp).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "ScriptMgr.h"
#include "nikocraft_arena_ai.h"
#include "nikocraft_bot_skill.h"
#include "nikocraft_bot_bond.h"
#include "nikocraft_roster.h"
#include "nikocraft_rivals.h"
#include "nikocraft_arena_teams.h"
#include "nikocraft_bg_brain.h"
#include "nikocraft_duels.h"
#include "nikocraft_world_pvp.h"
#include "nikocraft_wintergrasp.h"
#include "nikocraft_routines.h"
#include "nikocraft_tactics.h"
#include "nikocraft_auction.h"
#include "nikocraft_professions.h"
#include "nikocraft_bot_guild.h"
#include "nikocraft_panel.h"
#include "nikocraft_mechanics.h"
#include "nikocraft_vehicles.h"
#include "nikocraft_botnames.h"

class NikoCraft_BotIdentityWorld : public WorldScript
{
public:
    NikoCraft_BotIdentityWorld() : WorldScript("NikoCraft_BotIdentityWorld") { }

    void OnAfterConfigLoad(bool /*reload*/) override
    {
        NikoCraftBotNames::LoadConfig();
        NikoCraftArena::LoadConfig();
        NikoCraftSkill::LoadConfig();
        NikoCraftBond::LoadConfig();
        NikoCraftRoster::LoadConfig();
        NikoCraftRivals::LoadConfig();
        NikoCraftArenaTeams::LoadConfig();
        NikoCraftBGBrain::LoadConfig();
        NikoCraftDuels::LoadConfig();
        NikoCraftWorldPvP::LoadConfig();
        NikoCraftWintergrasp::LoadConfig();
        NikoCraftRoutines::LoadConfig();
        NikoCraftTactics::LoadConfig();
        NikoCraftAuction::LoadConfig();
        NikoCraftProfessions::LoadConfig();
        NikoCraftBotGuild::LoadConfig();
        NikoCraftPanel::LoadConfig();
        NikoCraftMechanics::LoadConfig();
        NikoCraftVehicles::LoadConfig();
    }

    void OnStartup() override
    {
        NikoCraftBotNames::ApplyToBotTemplates();
    }
};

void AddSC_nikocraft_bot_identity()
{
    new NikoCraft_BotIdentityWorld();
}
