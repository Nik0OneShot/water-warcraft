/*
 * This file is part of the AzerothCore Project. See AUTHORS file for Copyright information
 *
 * The 40-player, level 60 Naxxramas beside the Wrath one (NikoCraft, docs/NAXX40.md): map 533's 10-player heroic
 * difficulty hosts it, 40 players at most (mapdifficulty_dbc row 754). Ported from Sogladev's Naxx 40 scripts as
 * carried by mod-individual-progression (https://github.com/ZhengPeiRu21/mod-individual-progression, src/naxx40Scripts,
 * MIT - copyright (c) 2021 AzerothCore; first published as sogladev/mod-vanilla-naxxramas). The scripts themselves are
 * AzerothCore's Naxxramas scripts reworked for the vanilla fight, under the license below.
 *
 * What changed in the port: everything sits in namespace NikoCraftNaxx40 (the Wrath scripts use the same class and enum
 * names); the instance data numbers start at 1100 so they never meet the Wrath instance's (the few the Wrath scripts and
 * the bots still ask a vanilla instance for are answered in nikocraft_naxx40_instance.cpp); mod-individual-progression's
 * own settings and progression checks are gone (its defaults kept: the fights as in vanilla).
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

#ifndef NIKOCRAFT_NAXX40_H
#define NIKOCRAFT_NAXX40_H

#include "CreatureAIImpl.h"
#include "Define.h"
#include "Map.h"
#include "SharedDefines.h"

class InstanceMap;
class Unit;
class WorldObject;
class InstanceScript;
class Player;

namespace NikoCraftNaxx40
{
    // ---- what the rest of NikoCraft may ask -----------------------------------------------------------------------
    static constexpr uint32 NaxxramasMapId = 533;
    // the 40-player version is the 10-player heroic difficulty of map 533
    static constexpr Difficulty VANILLA_DIFFICULTY = RAID_DIFFICULTY_10MAN_HEROIC;

    inline bool IsVanilla(Map const* map)
    {
        return map && map->GetId() == NaxxramasMapId && map->GetDifficulty() == VANILLA_DIFFICULTY;
    }

    // the vanilla instance's script (the Wrath instance script hands a 10-player heroic Naxxramas to this)
    InstanceScript* CreateInstanceScript(InstanceMap* map);
    // Frost Breath's explosion (28524) is the Wrath spell script's; for a vanilla Sapphiron it asks these
    // (nikocraft_naxx40_sapphiron.cpp): is the caster one, and is the target out from behind the ice blocks
    bool IsVanillaSapphiron(Unit const* caster);
    bool FrostExplosionHits(Unit* caster, WorldObject* target);

    // ---- the instance (upstream naxxramas.h, numbers moved to 1100+) -----------------------------------------------
    constexpr char const* NaxxramasScriptName = "instance_naxxramas";   // map 533's instance script (both versions)
    constexpr char const* Naxx40DataHeader = "N40";                    // the vanilla instance's saved data

    enum NaxxramasEncouter
    {
        BOSS_PATCHWERK                  = 0,
        BOSS_GROBBULUS                  = 1,
        BOSS_GLUTH                      = 2,
        BOSS_NOTH                       = 3,
        BOSS_HEIGAN                     = 4,
        BOSS_LOATHEB                    = 5,
        BOSS_ANUB                       = 6,
        BOSS_FAERLINA                   = 7,
        BOSS_MAEXXNA                    = 8,
        BOSS_THADDIUS                   = 9,
        BOSS_RAZUVIOUS                  = 10,
        BOSS_GOTHIK                     = 11,
        BOSS_HORSEMAN                   = 12,
        BOSS_SAPPHIRON                  = 13,
        BOSS_KELTHUZAD                  = 14,
        MAX_ENCOUNTERS
    };

    enum NaxxramasData
    {
        DATA_PATCHWERK_BOSS             = 1100,
        DATA_STALAGG_BOSS               = 1101,
        DATA_FEUGEN_BOSS                = 1102,
        DATA_THADDIUS_BOSS              = 1103,
        DATA_RAZUVIOUS_BOSS             = 1104,
        DATA_GOTHIK_BOSS                = 1105,
        DATA_BARON_RIVENDARE_BOSS       = 1106,     // the vanilla fight's Highlord Mograine
        DATA_SIR_ZELIEK_BOSS            = 1107,
        DATA_LADY_BLAUMEUX_BOSS         = 1108,
        DATA_THANE_KORTHAZZ_BOSS        = 1109,
        DATA_SAPPHIRON_BOSS             = 1110,
        DATA_KELTHUZAD_BOSS             = 1111,
        DATA_LICH_KING_BOSS             = 1112,

        DATA_LOATHEB_PORTAL             = 1200,
        DATA_MAEXXNA_PORTAL             = 1201,
        DATA_THADDIUS_PORTAL            = 1202,
        DATA_HORSEMAN_PORTAL            = 1203,
        DATA_GOTHIK_INNER_GATE          = 1204,
        DATA_SAPPHIRON_GATE             = 1205,
        DATA_KELTHUZAD_GATE             = 1206,
        DATA_KELTHUZAD_FLOOR            = 1207,
        DATA_KELTHUZAD_PORTAL_1         = 1208,
        DATA_KELTHUZAD_PORTAL_2         = 1209,
        DATA_KELTHUZAD_PORTAL_3         = 1210,
        DATA_KELTHUZAD_PORTAL_4         = 1211,

        DATA_HEIGAN_ERUPTION            = 1300,
        DATA_DANCE_FAIL                 = 1301,
        DATA_SPORE_KILLED               = 1302,
        DATA_FRENZY_REMOVED             = 1303,
        DATA_CHARGES_CROSSED            = 1304,
        DATA_HUNDRED_CLUB               = 1305,
        DATA_ABOMINATION_KILLED         = 1306,
        DATA_THADDIUS_SCREAMS           = 1307
    };

    // what the Wrath scripts and NikoCraft's bots ask any Naxxramas instance for (the Wrath naxxramas.h numbers): the
    // vanilla instance answers these too
    enum WrathInstanceData
    {
        WRATH_DATA_HEIGAN_ERUPTION      = 101,      // nikocraft_mechanics.cpp HeiganDance: the next safe section + 1
        WRATH_DATA_THADDIUS_BOSS        = 107,      // at_thaddius_entrance (area trigger 4113): who greets you
        WRATH_DATA_HAD_THADDIUS_GREET   = 127       // ... and only once
    };

    enum NaxxramasPersistentData
    {
        PERSISTENT_DATA_KELTHUZAD_DIALOG = 0,
        PERSISTENT_DATA_IMMORTAL_FAIL    = 1,
        PERSISTENT_DATA_COUNT
    };

    enum NaxxramasGameObject
    {
        GO_PATCHWERK_GATE               = 181123,
        GO_GLUTH_GATE                   = 181120,
        GO_NOTH_ENTRY_GATE              = 181200,
        GO_NOTH_EXIT_GATE               = 181201,
        GO_HEIGAN_ENTRY_GATE            = 181202,
        GO_HEIGAN_EXIT_GATE             = 181203,
        GO_LOATHEB_GATE                 = 181241,
        GO_ANUB_GATE                    = 181126,
        GO_ANUB_NEXT_GATE               = 181195,
        GO_FAERLINA_WEB                 = 181235,
        GO_FAERLINA_GATE                = 194022,
        GO_MAEXXNA_GATE                 = 181209,
        GO_THADDIUS_GATE                = 181121,
        GO_GOTHIK_ENTER_GATE            = 181124,
        GO_GOTHIK_INNER_GATE            = 181170,
        GO_GOTHIK_EXIT_GATE             = 181125,
        GO_HORSEMEN_GATE                = 181119,
        GO_SAPPHIRON_GATE               = 181225,

        GO_SAPPHIRON_BIRTH              = 181356,
        GO_KELTHUZAD_FLOOR              = 181444,
        GO_KELTHUZAD_GATE               = 181228,
        GO_KELTHUZAD_PORTAL_1           = 181402,
        GO_KELTHUZAD_PORTAL_2           = 181403,
        GO_KELTHUZAD_PORTAL_3           = 181404,
        GO_KELTHUZAD_PORTAL_4           = 181405,

        GO_LOATHEB_PORTAL               = 181577,
        GO_THADDIUS_PORTAL              = 181576,
        GO_MAEXXNA_PORTAL               = 181575,
        GO_HORSEMAN_PORTAL              = 181578,

        // "Glow" effect on center-side portal
        GO_DEATHKNIGHT_EYE_PORTAL       = 181210,
        GO_PLAGUE_EYE_PORTAL            = 181211,
        GO_SPIDER_EYE_PORTAL            = 181212,
        GO_ABOM_EYE_PORTAL              = 181213,

        // "Glow" effect on boss-side portal
        GO_ARAC_EYE_RAMP_BOSS           = 181233,
        GO_PLAG_EYE_RAMP_BOSS           = 181231,
        GO_MILI_EYE_RAMP_BOSS           = 181230,
        GO_CONS_EYE_RAMP_BOSS           = 181232
    };

    enum NaxxramasGameObjectsDisplayId
    {
        GO_DISPLAY_ID_HEIGAN_ERUPTION1  = 1287,
        GO_DISPLAY_ID_HEIGAN_ERUPTION2  = 6785
    };

    // the Wrath entries the vanilla instance still knows (the Lich King speaks in both)
    enum NaxxramasCreatureId
    {
        NPC_PATCHWORK_GOLEM             = 16017,
        NPC_BILE_RETCHER                = 16018,
        NPC_MAD_SCIENTIST               = 16020,
        NPC_LIVING_MONSTROSITY          = 16021,
        NPC_SURGICAL_ASSIST             = 16022,
        NPC_SLUDGE_BELCHER              = 16029,
        NPC_LIVING_POISON               = 16027,
        NPC_LICH_KING                   = 16980
    };

    enum NaxxramasSay
    {
        SAY_HORSEMEN_DIALOG1            = 5,
        SAY_HORSEMEN_DIALOG2            = 6,

        SAY_SAPP_DIALOG1                = 0,
        SAY_SAPP_DIALOG2_LICH           = 1,
        SAY_SAPP_DIALOG3                = 2,
        SAY_SAPP_DIALOG4_LICH           = 2,
        SAY_SAPP_DIALOG5                = 4,
        SAY_SAPP_DIALOG6                = 20,

        SAY_FIRST_WING_TAUNT            = 16
    };

    enum NaxxramasEvent
    {
        EVENT_THADDIUS_SCREAMS                    = 2,
        EVENT_KELTHUZAD_WING_TAUNT                = 4,

        EVENT_HORSEMEN_INTRO1                     = 5,  // Thane Korth'azz: To arms, ye roustabouts! We've got company!
        EVENT_HORSEMEN_INTRO2                     = 6,
        EVENT_HORSEMEN_INTRO3                     = 7,
        EVENT_HORSEMEN_INTRO4                     = 8,
        EVENT_HORSEMEN_INTRO5                     = 9,
        EVENT_HORSEMEN_INTRO6                     = 10,
        EVENT_HORSEMEN_INTRO7                     = 11,
        EVENT_HORSEMEN_INTRO8                     = 12,

        EVENT_FROSTWYRM_WATERFALL_DOOR            = 13,
        EVENT_KELTHUZAD_LICH_KING_TALK1           = 14,
        EVENT_KELTHUZAD_LICH_KING_TALK2           = 15,
        EVENT_KELTHUZAD_LICH_KING_TALK3           = 16,
        EVENT_KELTHUZAD_LICH_KING_TALK4           = 17,
        EVENT_KELTHUZAD_LICH_KING_TALK5           = 18,
        EVENT_KELTHUZAD_LICH_KING_TALK6           = 19
    };

    enum NaxxramasMisc
    {
        SPELL_ERUPTION                  = 29371,
        SPELL_THE_FOUR_HORSEMAN_CREDIT  = 59450,

        ACTION_SAPPHIRON_BIRTH          = 1,

        // Background screams in instance if Thaddius still alive, four of them from 8873 to 8876
        SOUND_SCREAM                    = 8873
    };

    static constexpr uint8 HeiganEruptSectionCount    = 4;
    static constexpr uint8 HorsemanCount              = 4;

    // ---- the vanilla fight (upstream naxxramas_40.h) ---------------------------------------------------------------
    enum NX40Spells
    {
        // Anub'Rekhan
        SPELL_SUMMON_CORPSE_SCRABS_5       = 90001, // 29105 with the level 60 scarab
        SPELL_SUMMON_CORPSE_SCRABS_10      = 90002, // 28864 with the level 60 scarab
        // Grobbulus
        SPELL_BOMBARD_SLIME_40             = 90003, // the level 60 Sewage Slime
        // Loatheb
        SPELL_SUMMON_SPORE_40              = 90006,
        // Maexxna
        SPELL_WEB_WRAP_SUMMON_40           = 90007, // custom summon entry: 16486 -> 351079
        // Heigan
        SPELL_DISRUPTION_40                = 55010  // 29310->55010: Mana Burn AoE spell similar to vanilla
    };

    enum NX40GOs
    {
        GO_HEIGAN_EXIT_GATE_40             = 181496,
        GO_HORSEMEN_CHEST_40               = 361000
    };

    enum NX40NPCs
    {
        // Anub'Rekhan
        NPC_CORPSE_SCARAB_40               = 351083,
        NPC_CRYPT_GUARD_40                 = 351082,

        // Faerlina
        NPC_NAXXRAMAS_WORSHIPPER_40        = 351081,
        NPC_NAXXRAMAS_FOLLOWER_40          = 351080,

        // Gluth
        NPC_ZOMBIE_CHOW_40                 = 351069,

        // Thaddius
        NPC_THADDIUS_40                    = 351000,
        NPC_STALAGG_40                     = 351001,
        NPC_FEUGEN_40                      = 351002,

        // Grobbulus
        NPC_FALLOUT_SLIME_40               = 351067,
        NPC_SEWAGE_SLIME_40                = 351071,
        NPC_STICHED_GIANT_40               = 351027,

        // Noth
        NPC_PLAGUED_WARRIOR_40             = 351087,
        NPC_PLAGUED_CHAMPION_40            = 351086,
        NPC_PLAGUED_GUARDIAN_40            = 351085,

        // Razuvious
        NPC_RAZUVIOUS_40                   = 351036,
        NPC_DEATH_KNIGHT_UNDERSTUDY_40     = 351084,

        // Gothik
        NPC_GOTHIK_40                      = 351035,
        NPC_LIVING_TRAINEE_40              = 351043,
        NPC_LIVING_KNIGHT_40               = 351044,
        NPC_LIVING_RIDER_40                = 351045,
        NPC_DEAD_TRAINEE_40                = 351046,
        NPC_DEAD_KNIGHT_40                 = 351050,
        NPC_DEAD_HORSE_40                  = 351051,
        NPC_DEAD_RIDER_40                  = 351052,
        NPC_TRIGGER_40                     = 351047,

        // Maexxna
        NPC_WEB_WRAP_40                    = 351079,
        NPC_MAEXXNA_SPIDERLING_40          = 351088,

        // Four horseman
        NPC_HIGHLORD_MOGRAINE_40           = 351037,
        NPC_SIR_ZELIEK_40                  = 351038,
        NPC_LADY_BLAUMEUX_40               = 351040,
        NPC_THANE_KORTHAZZ_40              = 351039,

        // Sapphiron
        NPC_SAPPHIRON_40                   = 351018,

        // Kel'Thuzad
        NPC_KELTHUZAD_40                      = 351019,
        NPC_SOLDIER_OF_THE_FROZEN_WASTES_40   = 351073,
        NPC_UNSTOPPABLE_ABOMINATION_40        = 351074,
        NPC_SOUL_WEAVER_40                    = 351075,
        NPC_GUARDIAN_OF_ICECROWN_40           = 351076,

        // Patchwerk
        NPC_PATCHWERK_40                   = 351028,
        NPC_PATCHWORK_GOLEM_40             = 351021,
        NPC_BILE_RETCHER_40                = 351022,
        NPC_MAD_SCIENTIST_40               = 351023,
        NPC_LIVING_MONSTROSITY_40          = 351024,
        NPC_SURGICAL_ASSIST_40             = 351025,
        NPC_SLUDGE_BELCHER_40              = 351029,

        // Heigan
        NPC_HEIGAN_40                      = 351005,
        NPC_ROTTING_MAGGOT_40              = 351034,
        NPC_DISEASED_MAGGOT_40             = 351033,
        NPC_EYE_STALK_40                   = 351090,

        // the other bosses (the self test, NikoCraft's lists)
        NPC_GROBBULUS_40                   = 351003,
        NPC_GLUTH_40                       = 351004,
        NPC_MAEXXNA_40                     = 351006,
        NPC_FAERLINA_40                    = 351007,
        NPC_NOTH_40                        = 351008,
        NPC_ANUBREKHAN_40                  = 351009,
        NPC_LOATHEB_40                     = 351020
    };

    // vanilla's attunement: The Dread Citadel - Naxxramas (Archmage Angela Dosantos, Light's Hope Chapel)
    enum NX40AttunementQuests
    {
        NAXX40_ATTUNEMENT_1  = 9121,
        NAXX40_ATTUNEMENT_2  = 9122,
        NAXX40_ATTUNEMENT_3  = 9123
    };

    template<typename AI, typename T>
    inline AI* GetNaxxramasAI(T* obj)
    {
        return GetInstanceAI<AI>(obj, NaxxramasScriptName);
    }
}

#endif
