/*
 * This file is part of the AzerothCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

// This is where scripts' loading functions should be declared:
// void MyExampleScript()

// The name of this function should match:
// void Add${NameOfDirectory}Scripts()
// NikoCraft
void AddSC_nikocraft_bg_callouts();
void AddSC_nikocraft_bot_identity();
void AddSC_nikocraft_bot_progress();
void AddSC_nikocraft_bot_rivals();
void AddSC_nikocraft_arena_ladder();
void AddSC_nikocraft_bg_roles();
void AddSC_nikocraft_duels();
void AddSC_nikocraft_world_pvp();
void AddSC_nikocraft_wintergrasp();
void AddSC_nikocraft_routines();
void AddSC_nikocraft_tactics();
void AddSC_nikocraft_auction();
void AddSC_nikocraft_professions();
void AddSC_nikocraft_bot_guild();
void AddSC_nikocraft_mechanics();
void AddSC_nikocraft_classless();
void AddSC_nikocraft_deathknight();
void AddSC_nikocraft_bank();
void AddSC_nikocraft_telegraph();
void AddSC_nikocraft_challenge();
void AddSC_nikocraft_roguelike();
void AddSC_nikocraft_scale();       //NikoCraft: Scale to Me, the window at the portal
void AddSC_nikocraft_naxx40();      //NikoCraft: the 40-player Naxxramas (scripts/Custom/nikocraft_naxx40)
void AddSC_nikocraft_factionless();
void AddSC_nikocraft_levels();
void AddSC_nikocraft_rework();
void AddSC_nikocraft_treasure();    //NikoCraft: minichests, Glimmershards, the treasure shop, the Bottomless Bag

void AddCustomScripts()
{
    AddSC_nikocraft_bg_callouts();
    AddSC_nikocraft_bot_identity();
    AddSC_nikocraft_bot_progress();
    AddSC_nikocraft_bot_rivals();
    AddSC_nikocraft_arena_ladder();
    AddSC_nikocraft_bg_roles();
    AddSC_nikocraft_duels();
    AddSC_nikocraft_world_pvp();
    AddSC_nikocraft_wintergrasp();
    AddSC_nikocraft_routines();
    AddSC_nikocraft_tactics();
    AddSC_nikocraft_auction();
    AddSC_nikocraft_professions();
    AddSC_nikocraft_bot_guild();
    AddSC_nikocraft_mechanics();
    AddSC_nikocraft_classless();
    AddSC_nikocraft_levels();
    AddSC_nikocraft_rework();
    AddSC_nikocraft_deathknight();
    AddSC_nikocraft_bank();
    AddSC_nikocraft_telegraph();
    AddSC_nikocraft_challenge();
    AddSC_nikocraft_roguelike();
    AddSC_nikocraft_scale();        //NikoCraft: Scale to Me, the window at the portal
    AddSC_nikocraft_naxx40();       //NikoCraft: the 40-player Naxxramas
    AddSC_nikocraft_factionless();
    AddSC_nikocraft_treasure();     //NikoCraft: minichests, Glimmershards, the treasure shop
    // MyExampleScript()
}
