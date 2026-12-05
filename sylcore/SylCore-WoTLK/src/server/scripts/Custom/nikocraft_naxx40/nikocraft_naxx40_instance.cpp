/*
 * This file is part of the AzerothCore Project. See AUTHORS file for Copyright information
 *
 * NikoCraft's 40-player Naxxramas (docs/NAXX40.md): the vanilla instance's script. Ported from mod-individual-progression's
 * naxx40Scripts/instance_naxxramas.cpp (Sogladev's Naxx 40 scripts; MIT, copyright (c) 2021 AzerothCore) - a fork of
 * AzerothCore's newer Naxxramas instance script. Map 533 keeps one instance script name ("instance_naxxramas"); its
 * Wrath instance script hands a 10-player heroic instance - the vanilla one - to CreateInstanceScript below
 * (scripts/Northrend/Naxxramas/instance_naxxramas.cpp, marked //NikoCraft).
 *
 * NikoCraft's changes: only the vanilla creatures (and the Lich King) are known; achievements never count here; the
 * Wrath numbers the Wrath scripts and the bots still ask any Naxxramas instance for are answered (the bots' Heigan
 * dance - the next safe section; the Thaddius greeting at the door, area trigger 4113, whose script is the Wrath one).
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

#include "AreaBoundary.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "EventMap.h"
#include "GameObject.h"
#include "InstanceScript.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "nikocraft_naxx40.h"
#include <algorithm>
#include <array>
#include <set>

namespace NikoCraftNaxx40
{
namespace
{
    BossBoundaryData const boundaries =
    {
        /* Arachnid Quarter */
        { BOSS_ANUB,      new CircleBoundary(Position(3273.376709f, -3475.876709f), Position(3195.668213f, -3475.930176f)) },
        { BOSS_FAERLINA,  new RectangleBoundary(3315.0f, 3402.0f, -3727.0f, -3590.0f) },
        { BOSS_FAERLINA,  new CircleBoundary(Position(3372.68f, -3648.2f), Position(3316.0f, -3704.26f)) },
        { BOSS_MAEXXNA,   new CircleBoundary(Position(3502.2587f, -3892.1697f), Position(3418.7422f, -3840.271f)) },

        /* Plague Quarter */
        { BOSS_NOTH,      new RectangleBoundary(2618.0f, 2754.0f, -3557.43f, -3450.0f) },
        { BOSS_HEIGAN,    new CircleBoundary(Position(2772.57f, -3685.28f), 56.0f) },
        { BOSS_HEIGAN,    new RectangleBoundary(2723.0f, 2826.0f, -3736.0f, -3641.0f) },
        { BOSS_LOATHEB,   new CircleBoundary(Position(2909.0f, -3997.41f), 57.0f) },

        /* Military Quarter */
        { BOSS_RAZUVIOUS, new ZRangeBoundary(260.0f, 287.0f) }, // will not chase onto the upper floor
        { BOSS_GOTHIK,    new RectangleBoundary(2627.0f, 2764.0f, -3440.0f, -3275.0f) },
        { BOSS_HORSEMAN,  new ParallelogramBoundary(Position(2646.0f, -2959.0f), Position(2529.0f, -3075.0f), Position(2506.0f, -2854.0f)) },

        /* Construct Quarter */
        { BOSS_PATCHWERK, new CircleBoundary(Position(3204.0f, -3241.4f), 240.0f) },
        { BOSS_PATCHWERK, new CircleBoundary(Position(3130.8576f, -3210.36f), Position(3085.37f, -3219.85f), true) }, // entrance slime circle blocker
        { BOSS_GROBBULUS, new CircleBoundary(Position(3204.0f, -3241.4f), 240.0f) },
        { BOSS_GROBBULUS, new RectangleBoundary(3295.0f, 3340.0f, -3254.2f, -3230.18f, true) }, // entrance door blocker
        { BOSS_GLUTH,     new CircleBoundary(Position(3293.0f, -3142.0f), 80.0) },
        { BOSS_GLUTH,     new ParallelogramBoundary(Position(3401.0f, -3149.0f), Position(3261.0f, -3028.0f), Position(3320.0f, -3267.0f)) },
        { BOSS_GLUTH,     new ZRangeBoundary(285.0f, 310.0f) },
        { BOSS_THADDIUS,  new ParallelogramBoundary(Position(3478.3f, -3070.0f), Position(3370.0f, -2961.5f), Position(3580.0f, -2961.5f)) },

        /* Frostwyrm Lair */
        { BOSS_SAPPHIRON, new CircleBoundary(Position(3517.627f, -5255.5f), 110.0) },
        { BOSS_KELTHUZAD, new CircleBoundary(Position(3716.0f, -5107.0f), 85.0) }
    };

    float const HeiganPos[2]
    {
        2796, -3707
    };

    float const HeiganEruptionSlope[3]
    {
        (-3685 - HeiganPos[1]) / (2724 - HeiganPos[0]),
        (-3647 - HeiganPos[1]) / (2749 - HeiganPos[0]),
        (-3637 - HeiganPos[1]) / (2771 - HeiganPos[0]),
    };

    constexpr std::array<uint32, HorsemanCount> HorsemanDataGroup
    {
        DATA_BARON_RIVENDARE_BOSS,
        DATA_SIR_ZELIEK_BOSS,
        DATA_LADY_BLAUMEUX_BOSS,
        DATA_THANE_KORTHAZZ_BOSS
    };

    DoorData const doorData[]
    {
        { GO_PATCHWERK_GATE,         BOSS_PATCHWERK,  DOOR_TYPE_PASSAGE },
        { GO_PATCHWERK_GATE,         BOSS_GROBBULUS,  DOOR_TYPE_ROOM    },
        { GO_GLUTH_GATE,             BOSS_GLUTH,      DOOR_TYPE_PASSAGE },
        { GO_THADDIUS_GATE,          BOSS_GLUTH,      DOOR_TYPE_PASSAGE },
        { GO_NOTH_ENTRY_GATE,        BOSS_NOTH,       DOOR_TYPE_ROOM    },
        { GO_NOTH_EXIT_GATE,         BOSS_NOTH,       DOOR_TYPE_PASSAGE },
        { GO_HEIGAN_ENTRY_GATE,      BOSS_NOTH,       DOOR_TYPE_PASSAGE },
        { GO_HEIGAN_ENTRY_GATE,      BOSS_HEIGAN,     DOOR_TYPE_ROOM    },
        { GO_HEIGAN_EXIT_GATE,       BOSS_HEIGAN,     DOOR_TYPE_PASSAGE },
        { GO_HEIGAN_EXIT_GATE_40,    BOSS_HEIGAN,     DOOR_TYPE_PASSAGE },
        { GO_LOATHEB_GATE,           BOSS_HEIGAN,     DOOR_TYPE_PASSAGE },
        { GO_LOATHEB_GATE,           BOSS_LOATHEB,    DOOR_TYPE_ROOM    },
        { GO_PLAGUE_EYE_PORTAL,      BOSS_LOATHEB,    DOOR_TYPE_PASSAGE },
        { GO_PLAG_EYE_RAMP_BOSS,     BOSS_LOATHEB,    DOOR_TYPE_PASSAGE },
        { GO_ANUB_GATE,              BOSS_ANUB,       DOOR_TYPE_ROOM    },
        { GO_ANUB_NEXT_GATE,         BOSS_ANUB,       DOOR_TYPE_PASSAGE },
        { GO_FAERLINA_WEB,           BOSS_FAERLINA,   DOOR_TYPE_ROOM    },
        { GO_FAERLINA_GATE,          BOSS_FAERLINA,   DOOR_TYPE_PASSAGE },
        { GO_MAEXXNA_GATE,           BOSS_FAERLINA,   DOOR_TYPE_PASSAGE },
        { GO_MAEXXNA_GATE,           BOSS_MAEXXNA,    DOOR_TYPE_ROOM    },
        { GO_SPIDER_EYE_PORTAL,      BOSS_MAEXXNA,    DOOR_TYPE_PASSAGE },
        { GO_ARAC_EYE_RAMP_BOSS,     BOSS_MAEXXNA,    DOOR_TYPE_PASSAGE },
        { GO_THADDIUS_GATE,          BOSS_THADDIUS,   DOOR_TYPE_ROOM    },
        { GO_ABOM_EYE_PORTAL,        BOSS_THADDIUS,   DOOR_TYPE_PASSAGE },
        { GO_CONS_EYE_RAMP_BOSS,     BOSS_THADDIUS,   DOOR_TYPE_PASSAGE },
        { GO_GOTHIK_ENTER_GATE,      BOSS_GOTHIK,     DOOR_TYPE_ROOM    },
        { GO_GOTHIK_INNER_GATE,      BOSS_GOTHIK,     DOOR_TYPE_ROOM    },
        { GO_GOTHIK_EXIT_GATE,       BOSS_GOTHIK,     DOOR_TYPE_PASSAGE },
        { GO_HORSEMEN_GATE,          BOSS_GOTHIK,     DOOR_TYPE_PASSAGE },
        { GO_HORSEMEN_GATE,          BOSS_HORSEMAN,   DOOR_TYPE_ROOM    },
        { GO_DEATHKNIGHT_EYE_PORTAL, BOSS_HORSEMAN,   DOOR_TYPE_PASSAGE },
        { GO_MILI_EYE_RAMP_BOSS,     BOSS_HORSEMAN,   DOOR_TYPE_PASSAGE },
        { GO_KELTHUZAD_GATE,         BOSS_KELTHUZAD,  DOOR_TYPE_ROOM    },
        { 0,                         0,               DOOR_TYPE_ROOM    }
    };

    // the vanilla bosses (upstream's creatureDataNX40) and the Lich King, who answers Kel'Thuzad in both versions
    ObjectData const creatureData[]
    {
        { NPC_PATCHWERK_40,         DATA_PATCHWERK_BOSS       },
        { NPC_STALAGG_40,           DATA_STALAGG_BOSS         },
        { NPC_FEUGEN_40,            DATA_FEUGEN_BOSS          },
        { NPC_THADDIUS_40,          DATA_THADDIUS_BOSS        },
        { NPC_RAZUVIOUS_40,         DATA_RAZUVIOUS_BOSS       },
        { NPC_GOTHIK_40,            DATA_GOTHIK_BOSS          },
        { NPC_HIGHLORD_MOGRAINE_40, DATA_BARON_RIVENDARE_BOSS },
        { NPC_SIR_ZELIEK_40,        DATA_SIR_ZELIEK_BOSS      },
        { NPC_LADY_BLAUMEUX_40,     DATA_LADY_BLAUMEUX_BOSS   },
        { NPC_THANE_KORTHAZZ_40,    DATA_THANE_KORTHAZZ_BOSS  },
        { NPC_SAPPHIRON_40,         DATA_SAPPHIRON_BOSS       },
        { NPC_KELTHUZAD_40,         DATA_KELTHUZAD_BOSS       },
        { NPC_LICH_KING,            DATA_LICH_KING_BOSS       },
        { 0,                        0                         }
    };

    ObjectData const gameObjectData[]
    {
        { GO_GOTHIK_INNER_GATE,  DATA_GOTHIK_INNER_GATE  },
        { GO_LOATHEB_PORTAL,     DATA_LOATHEB_PORTAL     },
        { GO_MAEXXNA_PORTAL,     DATA_MAEXXNA_PORTAL     },
        { GO_THADDIUS_PORTAL,    DATA_THADDIUS_PORTAL    },
        { GO_HORSEMAN_PORTAL,    DATA_HORSEMAN_PORTAL    },
        { GO_SAPPHIRON_GATE,     DATA_SAPPHIRON_GATE     },
        { GO_KELTHUZAD_FLOOR,    DATA_KELTHUZAD_FLOOR    },
        { GO_KELTHUZAD_GATE,     DATA_KELTHUZAD_GATE     },
        { GO_KELTHUZAD_PORTAL_1, DATA_KELTHUZAD_PORTAL_1 },
        { GO_KELTHUZAD_PORTAL_2, DATA_KELTHUZAD_PORTAL_2 },
        { GO_KELTHUZAD_PORTAL_3, DATA_KELTHUZAD_PORTAL_3 },
        { GO_KELTHUZAD_PORTAL_4, DATA_KELTHUZAD_PORTAL_4 },
        { 0,                     0                       }
    };

    class instance_naxxramas_40 : public InstanceScript
    {
    public:
        explicit instance_naxxramas_40(Map* map) : InstanceScript(map)
        {
            SetHeaders(Naxx40DataHeader);
            SetBossNumber(MAX_ENCOUNTERS);
            SetPersistentDataCount(PERSISTENT_DATA_COUNT);
            LoadDoorData(doorData);
            LoadObjectData(creatureData, gameObjectData);
            LoadBossBoundaries(boundaries);

            // GameObjects
            for (auto& i : _heiganEruption)
                i.clear();

            // NPCs
            _patchwerkRoomTrash.clear();
            _heiganBackRoomTrash.clear();

            // Controls
            _events.Reset();
            _currentWingTaunt = SAY_FIRST_WING_TAUNT;
            _horsemanLoaded = 0;
            _thaddiusScreams = false;
        }

        inline void CreatureTalk(uint32 dataCreature, uint8 dialog)
        {
            if (Creature* creature = GetCreature(dataCreature))
                creature->AI()->Talk(dialog);
        }

        inline void SetGoState(uint32 dataGameObject, GOState state)
        {
            if (GameObject* go = GetGameObject(dataGameObject))
                go->SetGoState(state);
        }

        inline void ActivateWingPortal(GameObject* go, EncounterState state)
        {
            if (!go || state != DONE)
                return;

            go->SetGoState(GO_STATE_ACTIVE);
            go->RemoveGameObjectFlag(GO_FLAG_NOT_SELECTABLE);
        }

        inline void ActivateWingPortal(uint32 wingPortal)
        {
            ActivateWingPortal(GetGameObject(wingPortal), DONE);
            _events.RescheduleEvent(EVENT_KELTHUZAD_WING_TAUNT, 6s);
        }

        static inline uint8 GetEruptionSection(float x, float y)
        {
            y -= HeiganPos[1];
            if (y < 1.0f)
                return 0;

            x -= HeiganPos[0];
            if (x > -1.0f)
                return 3;

            float slope = y / x;
            for (uint32 i = 0; i < 3; ++i)
                if (slope > HeiganEruptionSlope[i])
                    return i;

            return 3;
        }

        inline void HeiganEruptSections(uint32 section)
        {
            //NikoCraft: the bots' dance - which section stayed safe, and the one before (the Wrath instance does the same)
            _nikoHeiganPrevSafe = _nikoHeiganLastSafe;
            _nikoHeiganLastSafe = uint8(section);

            for (uint8 i = 0; i < HeiganEruptSectionCount; ++i)
            {
                if (i == section)
                    continue;

                for (GameObject* go : _heiganEruption[i])
                {
                    go->SendCustomAnim(go->GetGoAnimProgress());
                    go->CastSpell(nullptr, SPELL_ERUPTION);
                }
            }
        }

        void OnPlayerEnter(Player* player) override
        {
            InstanceScript::OnPlayerEnter(player);
            if (!_thaddiusScreams)
                _events.ScheduleEvent(EVENT_THADDIUS_SCREAMS, 2min, 2min + 30s);

            SetData(DATA_THADDIUS_SCREAMS, 0);
        }

        void OnCreatureCreate(Creature* creature) override
        {
            switch (creature->GetEntry())
            {
                case NPC_ROTTING_MAGGOT_40:
                case NPC_DISEASED_MAGGOT_40:
                case NPC_EYE_STALK_40:
                    _heiganBackRoomTrash.push_back(creature->GetGUID());
                    return;
                case NPC_LIVING_MONSTROSITY_40:
                case NPC_MAD_SCIENTIST_40:
                case NPC_PATCHWORK_GOLEM_40:
                case NPC_SURGICAL_ASSIST_40:
                    _patchwerkRoomTrash.push_back(creature->GetGUID());
                    return;
                case NPC_BILE_RETCHER_40:
                case NPC_SLUDGE_BELCHER_40:
                    if (creature->GetPositionY() > -3258.0f) // we want only those inside the room, not before
                        _patchwerkRoomTrash.push_back(creature->GetGUID());
                    return;
                case NPC_HIGHLORD_MOGRAINE_40:
                case NPC_SIR_ZELIEK_40:
                case NPC_LADY_BLAUMEUX_40:
                case NPC_THANE_KORTHAZZ_40:
                    if (++_horsemanLoaded == HorsemanCount)
                        SetBossState(BOSS_HORSEMAN, GetBossState(BOSS_HORSEMAN));
                    break;
                default:
                    break;
            }

            InstanceScript::OnCreatureCreate(creature);
        }

        void OnGameObjectCreate(GameObject* go) override
        {
            switch (go->GetGOInfo()->displayId)
            {
                case GO_DISPLAY_ID_HEIGAN_ERUPTION1:
                case GO_DISPLAY_ID_HEIGAN_ERUPTION2:
                    _heiganEruption[GetEruptionSection(go->GetPositionX(), go->GetPositionY())].insert(go);
                    break;
                default:
                    break;
            }

            switch (go->GetEntry())
            {
                case GO_SAPPHIRON_GATE:
                    if (GetBossState(BOSS_SAPPHIRON) == DONE)
                        go->SetGoState(GO_STATE_ACTIVE);
                    break;
                case GO_LOATHEB_PORTAL:
                    ActivateWingPortal(go, GetBossState(BOSS_LOATHEB));
                    break;
                case GO_THADDIUS_PORTAL:
                    ActivateWingPortal(go, GetBossState(BOSS_THADDIUS));
                    break;
                case GO_MAEXXNA_PORTAL:
                    ActivateWingPortal(go, GetBossState(BOSS_MAEXXNA));
                    break;
                case GO_HORSEMAN_PORTAL:
                    ActivateWingPortal(go, GetBossState(BOSS_HORSEMAN));
                    break;
                default:
                    break;
            }

            InstanceScript::OnGameObjectCreate(go);
        }

        void OnGameObjectRemove(GameObject* go) override
        {
            switch (go->GetGOInfo()->displayId)
            {
                case GO_DISPLAY_ID_HEIGAN_ERUPTION1:
                case GO_DISPLAY_ID_HEIGAN_ERUPTION2:
                    _heiganEruption[GetEruptionSection(go->GetPositionX(), go->GetPositionY())].erase(go);
                    break;
                default:
                    break;
            }

            switch (go->GetEntry())
            {
                case GO_SAPPHIRON_BIRTH:
                    if (Creature* cr = GetCreature(DATA_SAPPHIRON_BOSS))
                        cr->AI()->DoAction(ACTION_SAPPHIRON_BIRTH);
                    break;
                default:
                    break;
            }

            InstanceScript::OnGameObjectRemove(go);
        }

        // no achievements in Naxx 40
        bool CheckAchievementCriteriaMeet(uint32 /*criteria_id*/, Player const* /*source*/, Unit const* /*target*/, uint32 /*miscvalue1*/) override
        {
            return false;
        }

        void SetData(uint32 id, uint32 data) override
        {
            switch (id)
            {
                case DATA_THADDIUS_SCREAMS:
                    _thaddiusScreams = true;
                    return;
                case DATA_HEIGAN_ERUPTION:
                    HeiganEruptSections(data);
                    return;
                case WRATH_DATA_HAD_THADDIUS_GREET: //NikoCraft: the Wrath door script greets once
                    _nikoThaddiusGreeted = data != 0;
                    return;
                default:
                    return;
            }
        }

        uint32 GetData(uint32 id) const override
        {
            switch (id)
            {
                case WRATH_DATA_HAD_THADDIUS_GREET: //NikoCraft: the Wrath door script (area trigger 4113)
                    return _nikoThaddiusGreeted ? 1 : 0;
                case WRATH_DATA_HEIGAN_ERUPTION:
                {
                    //NikoCraft: the bots' Heigan dance (nikocraft_mechanics.cpp) - the next safe section + 1, as the
                    // Wrath instance answers it (the dance goes 3, 2, 1, 0, 1, 2, 3...)
                    if (GetBossState(BOSS_HEIGAN) != IN_PROGRESS)
                        return 0;
                    if (_nikoHeiganLastSafe > 3)
                        return 3 + 1;
                    uint8 next;
                    if (_nikoHeiganLastSafe == 3)
                        next = 2;
                    else if (_nikoHeiganLastSafe == 0)
                        next = 1;
                    else
                        next = (_nikoHeiganPrevSafe <= 3 && _nikoHeiganPrevSafe > _nikoHeiganLastSafe) ? _nikoHeiganLastSafe - 1 : _nikoHeiganLastSafe + 1;
                    return next + 1;
                }
                default:
                    return 0;
            }
        }

        ObjectGuid GetGuidData(uint32 id) const override
        {
            //NikoCraft: the Wrath door script asks for "Thaddius" by its own number
            if (id == WRATH_DATA_THADDIUS_BOSS)
                return GetObjectGuid(DATA_THADDIUS_BOSS);
            return InstanceScript::GetGuidData(id);
        }

        bool SetBossState(uint32 bossId, EncounterState state) override
        {
            switch (bossId)
            {
                case BOSS_PATCHWERK:
                {
                    if (state != IN_PROGRESS)
                        break;

                    // pull all the trash if not killed
                    if (Creature* patchwerk = GetCreature(DATA_PATCHWERK_BOSS))
                    {
                        for (auto& itr : _patchwerkRoomTrash)
                        {
                            Creature* trash = ObjectAccessor::GetCreature(*patchwerk, itr);
                            if (trash && trash->IsAlive() && !trash->IsInCombat())
                                trash->AI()->AttackStart(patchwerk->GetVictim());
                        }
                    }

                    break;
                }
                case BOSS_HEIGAN:
                {
                    if (state != IN_PROGRESS)
                        _nikoHeiganLastSafe = _nikoHeiganPrevSafe = 255; //NikoCraft: a new pull starts the dance over

                    if (state == DONE)
                        for (auto const& guid : _heiganBackRoomTrash)
                            if (Creature* creature = instance->GetCreature(guid))
                                creature->DespawnOrUnsummon();
                    break;
                }
                case BOSS_LOATHEB:
                {
                    if (state == DONE)
                        ActivateWingPortal(DATA_LOATHEB_PORTAL);
                    break;
                }
                case BOSS_MAEXXNA:
                {
                    if (state == DONE)
                        ActivateWingPortal(DATA_MAEXXNA_PORTAL);
                    break;
                }
                case BOSS_THADDIUS:
                {
                    if (state == DONE)
                        ActivateWingPortal(DATA_THADDIUS_PORTAL);
                    break;
                }
                case BOSS_HORSEMAN:
                {
                    uint32 horsemanKilled = std::count_if(HorsemanDataGroup.begin(), HorsemanDataGroup.end(), [this](auto&& entry)
                    {
                        Creature* cr = GetCreature(entry);
                        return cr && !cr->IsAlive();
                    });

                    switch (state)
                    {
                        case NOT_STARTED:
                        {
                            if (!horsemanKilled)
                                break;

                            for (auto&& entry : HorsemanDataGroup)
                            {
                                if (Creature* cr = GetCreature(entry))
                                {
                                    cr->SetPosition(cr->GetHomePosition());
                                    cr->Respawn();
                                }
                            }

                            break;
                        }
                        case IN_PROGRESS:
                        {
                            for (auto&& entry : HorsemanDataGroup)
                                if (Creature* cr = GetCreature(entry))
                                    cr->SetInCombatWithZone();

                            break;
                        }
                        case DONE:
                        {
                            if (horsemanKilled == 0)
                            {
                                ActivateWingPortal(DATA_HORSEMAN_PORTAL);
                                break;
                            }

                            if (horsemanKilled != HorsemanCount)
                                return false;

                            if (Creature* cr = GetCreature(DATA_BARON_RIVENDARE_BOSS))
                                cr->CastSpell(cr, SPELL_THE_FOUR_HORSEMAN_CREDIT, true);

                            ActivateWingPortal(DATA_HORSEMAN_PORTAL);
                            break;
                        }
                        default:
                            break;
                    }

                    break;
                }
                case BOSS_SAPPHIRON:
                {
                    if (state == DONE)
                    {
                        if (GetPersistentData(PERSISTENT_DATA_KELTHUZAD_DIALOG))
                            break;

                        StorePersistentData(PERSISTENT_DATA_KELTHUZAD_DIALOG, 1);
                        SetGoState(DATA_KELTHUZAD_GATE, GO_STATE_READY);
                        _events.ScheduleEvent(EVENT_FROSTWYRM_WATERFALL_DOOR, 5s);
                    }

                    break;
                }
                default:
                    break;
            }

            return InstanceScript::SetBossState(bossId, state);
        }

        void Update(uint32 diff) override
        {
            InstanceScript::Update(diff); // its task scheduler

            _events.Update(diff);

            switch (_events.ExecuteEvent())
            {
                case EVENT_THADDIUS_SCREAMS:
                {
                    if (GetBossState(BOSS_THADDIUS) == DONE)
                        break;

                    instance->PlayDirectSoundToMap(SOUND_SCREAM + urand(0, 3));
                    return _events.ScheduleEvent(EVENT_THADDIUS_SCREAMS, 2min, 2min + 30s);
                }
                case EVENT_KELTHUZAD_WING_TAUNT:
                    return CreatureTalk(DATA_KELTHUZAD_BOSS, _currentWingTaunt++);
                case EVENT_HORSEMEN_INTRO1:
                    CreatureTalk(DATA_THANE_KORTHAZZ_BOSS, SAY_HORSEMEN_DIALOG1);
                    return _events.ScheduleEvent(EVENT_HORSEMEN_INTRO2, 4500ms);
                case EVENT_HORSEMEN_INTRO2:
                    CreatureTalk(DATA_SIR_ZELIEK_BOSS, SAY_HORSEMEN_DIALOG1);
                    return _events.ScheduleEvent(EVENT_HORSEMEN_INTRO3, 6500ms);
                case EVENT_HORSEMEN_INTRO3:
                    CreatureTalk(DATA_LADY_BLAUMEUX_BOSS, SAY_HORSEMEN_DIALOG1);
                    return _events.ScheduleEvent(EVENT_HORSEMEN_INTRO4, 6500ms);
                case EVENT_HORSEMEN_INTRO4:
                    CreatureTalk(DATA_BARON_RIVENDARE_BOSS, SAY_HORSEMEN_DIALOG1);
                    return _events.ScheduleEvent(EVENT_HORSEMEN_INTRO5, 6500ms);
                case EVENT_HORSEMEN_INTRO5:
                    CreatureTalk(DATA_LADY_BLAUMEUX_BOSS, SAY_HORSEMEN_DIALOG2);
                    return _events.ScheduleEvent(EVENT_HORSEMEN_INTRO6, 6500ms);
                case EVENT_HORSEMEN_INTRO6:
                    CreatureTalk(DATA_SIR_ZELIEK_BOSS, SAY_HORSEMEN_DIALOG2);
                    return _events.ScheduleEvent(EVENT_HORSEMEN_INTRO7, 6500ms);
                case EVENT_HORSEMEN_INTRO7:
                    CreatureTalk(DATA_THANE_KORTHAZZ_BOSS, SAY_HORSEMEN_DIALOG2);
                    return _events.ScheduleEvent(EVENT_HORSEMEN_INTRO8, 6500ms);
                case EVENT_HORSEMEN_INTRO8:
                    return CreatureTalk(DATA_BARON_RIVENDARE_BOSS, SAY_HORSEMEN_DIALOG2);
                case EVENT_FROSTWYRM_WATERFALL_DOOR:
                    SetGoState(DATA_SAPPHIRON_GATE, GO_STATE_ACTIVE);
                    return _events.ScheduleEvent(EVENT_KELTHUZAD_LICH_KING_TALK1, 5s);
                case EVENT_KELTHUZAD_LICH_KING_TALK1:
                {
                    if (GetBossState(BOSS_KELTHUZAD) == DONE)
                        break;

                    CreatureTalk(DATA_KELTHUZAD_BOSS, SAY_SAPP_DIALOG1);
                    return _events.ScheduleEvent(EVENT_KELTHUZAD_LICH_KING_TALK2, 10s);
                }
                case EVENT_KELTHUZAD_LICH_KING_TALK2:
                    CreatureTalk(DATA_LICH_KING_BOSS, SAY_SAPP_DIALOG2_LICH);
                    return _events.ScheduleEvent(EVENT_KELTHUZAD_LICH_KING_TALK3, 14s);
                case EVENT_KELTHUZAD_LICH_KING_TALK3:
                    CreatureTalk(DATA_KELTHUZAD_BOSS, SAY_SAPP_DIALOG3);
                    return _events.ScheduleEvent(EVENT_KELTHUZAD_LICH_KING_TALK4, 10s);
                case EVENT_KELTHUZAD_LICH_KING_TALK4:
                    CreatureTalk(DATA_LICH_KING_BOSS, SAY_SAPP_DIALOG4_LICH);
                    return _events.ScheduleEvent(EVENT_KELTHUZAD_LICH_KING_TALK5, 12s);
                case EVENT_KELTHUZAD_LICH_KING_TALK5:
                    CreatureTalk(DATA_KELTHUZAD_BOSS, SAY_SAPP_DIALOG5);
                    return _events.ScheduleEvent(EVENT_KELTHUZAD_LICH_KING_TALK6, 5s);
                case EVENT_KELTHUZAD_LICH_KING_TALK6:
                    CreatureTalk(DATA_KELTHUZAD_BOSS, SAY_SAPP_DIALOG6);
                    return SetGoState(DATA_KELTHUZAD_GATE, GO_STATE_ACTIVE);
                default:
                    break;
            }
        }

    private:
        // Controls
        EventMap _events;
        uint8 _currentWingTaunt;
        uint8 _horsemanLoaded;
        bool _thaddiusScreams;

        // GameObjects
        std::set<GameObject*> _heiganEruption[HeiganEruptSectionCount];

        // NPCs
        GuidList _patchwerkRoomTrash;
        GuidList _heiganBackRoomTrash;

        //NikoCraft: the bots' Heigan dance and the Wrath door script's greeting
        uint8 _nikoHeiganLastSafe = 255;
        uint8 _nikoHeiganPrevSafe = 255;
        bool _nikoThaddiusGreeted = false;
    };
}

    InstanceScript* CreateInstanceScript(InstanceMap* map)
    {
        return new instance_naxxramas_40(map);
    }
}
