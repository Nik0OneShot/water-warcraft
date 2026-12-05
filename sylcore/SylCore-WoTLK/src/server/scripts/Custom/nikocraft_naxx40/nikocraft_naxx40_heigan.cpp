/*
 * This file is part of the AzerothCore Project. See AUTHORS file for Copyright information
 *
 * NikoCraft's 40-player Naxxramas (docs/NAXX40.md): Heigan the Unclean. Ported from mod-individual-progression's
 * naxx40Scripts/boss_heigan_40.cpp (Sogladev's Naxx 40 scripts; MIT, copyright (c) 2021 AzerothCore).
 * NikoCraft: in namespace NikoCraftNaxx40. Left out: upstream's player teleport (its spell sends players to Sapphiron's
 * lair - "this currently kills the players that get teleported", upstream's own note) and the hack that killed every
 * player south of the room on a reset (it reached Loatheb's wing too). Disruption reaches the 25 yards upstream meant
 * (its radius mod was a quarter: 7.5 yards). The bots dance with the instance's next safe section, as in the Wrath fight.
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

#include "Player.h"
#include "ScriptMgr.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "SpellAuraEffects.h"
#include "SpellInfo.h"
#include "SpellScript.h"
#include "SpellScriptLoader.h"
#include "nikocraft_naxx40.h"

namespace NikoCraftNaxx40
{
namespace
{
enum Says
{
    SAY_AGGRO                       = 0,
    SAY_SLAY                        = 1,
    SAY_TAUNT                       = 2,
    EMOTE_DEATH                     = 3,
    EMOTE_DANCE                     = 4,
    EMOTE_DANCE_END                 = 5,
    SAY_DANCE                       = 6
};

enum Spells
{
    // SPELL_DISRUPTION             = 29310,
    SPELL_DECREPIT_FEVER            = 29998,
    SPELL_PLAGUE_CLOUD              = 29350,
    SPELL_TELEPORT_SELF             = 30211,

    SPELL_SUMMON_PLAYER             = 25104,
};

enum Events
{
    EVENT_DISRUPTION                = 1,
    EVENT_DECEPIT_FEVER             = 2,
    EVENT_ERUPT_SECTION             = 3,
    EVENT_SWITCH_PHASE              = 4,
    EVENT_SAFETY_DANCE              = 5,
    EVENT_PLAGUE_CLOUD              = 6,
    EVENT_TELEPORT_PLAYER           = 7  // upstream's, unused here
};

enum Misc
{
    PHASE_SLOW_DANCE                = 0,
    PHASE_FAST_DANCE                = 1
};

class boss_heigan_40 : public CreatureScript
{
public:
    boss_heigan_40() : CreatureScript("boss_heigan_40") { }

    CreatureAI* GetAI(Creature* creature) const override
    {
        return GetNaxxramasAI<boss_heigan_40AI>(creature);
    }

    struct boss_heigan_40AI : public BossAI
    {
        explicit boss_heigan_40AI(Creature* c) : BossAI(c, BOSS_HEIGAN) {}

        uint8 _currentPhase{};
        uint8 _currentSection{};
        bool _moveRight{true};
        TaskScheduler _eruptionScheduler;


        void Reset() override
        {
            BossAI::Reset();
            _currentPhase = 0;
            _currentSection = 3;
            _moveRight = true;
            _eruptionScheduler.CancelAll();
        }

        void KilledUnit(Unit* who) override
        {
            if (!who->IsPlayer())
                return;

            Talk(SAY_SLAY);
            // instance->StorePersistentData(PERSISTENT_DATA_IMMORTAL_FAIL, 1);
        }

        void JustDied(Unit*  killer) override
        {
            _eruptionScheduler.CancelAll();
            BossAI::JustDied(killer);
            Talk(EMOTE_DEATH);
        }

        void JustEngagedWith(Unit* who) override
        {
            BossAI::JustEngagedWith(who);
            me->SetInCombatWithZone();
            Talk(SAY_AGGRO);
            StartFightPhase(PHASE_SLOW_DANCE);
        }

        void StartFightPhase(uint8 phase)
        {
            _currentSection = 3;
            _currentPhase = phase;
            scheduler.CancelAll();
            _eruptionScheduler.CancelAll();

            if (phase == PHASE_SLOW_DANCE)
            {
                me->CastStop();
                me->SetReactState(REACT_AGGRESSIVE);
                DoZoneInCombat();

                ScheduleTimedEvent(12s, 15s, [&] {
                    // DoCastSelf(SPELL_SPELL_DISRUPTION);
                    //NikoCraft: 25 yards of its 30 (the mod is a share in 1/10000s - upstream's 2500 made it 7.5)
                    me->CastCustomSpell(SPELL_DISRUPTION_40, SPELLVALUE_RADIUS_MOD, 8333, me, false);
                }, 10s);
                ScheduleTimedEvent(17s, [&] {
                    // DoCastSelf(SPELL_DECREPIT_FEVER);
                    int32 bp1 = 499;
                    me->CastCustomSpell(me, SPELL_DECREPIT_FEVER, 0, &bp1, 0, false, nullptr, nullptr, ObjectGuid::Empty);
                }, 22s, 25s);
                //NikoCraft: upstream's player teleport left out - its spell (29273) sends players to Sapphiron's lair, and
                // "this currently kills the players that get teleported" (upstream's note)

                _eruptionScheduler.Schedule(15s, [this](TaskContext context){
                    instance->SetData(DATA_HEIGAN_ERUPTION, _currentSection);
                    if (_currentSection == 3)
                        _moveRight = false;
                    else if (_currentSection == 0)
                        _moveRight = true;

                    _moveRight ? _currentSection++ : _currentSection--;
                    Talk(SAY_TAUNT);
                    context.Repeat(10s);
                }).Schedule(90s, [this](TaskContext /*context*/) {
                    StartFightPhase(PHASE_FAST_DANCE);
                });
            }
            else // if (phase == PHASE_FAST_DANCE)
            {
                Talk(EMOTE_DANCE);
                Talk(SAY_DANCE);
                me->AttackStop();
                me->StopMoving();
                me->SetReactState(REACT_PASSIVE);
                me->CastSpell(me, SPELL_TELEPORT_SELF, false);
                me->SetFacingTo(2.40f);

                scheduler.Schedule(1s, [this](TaskContext /*context*/) {
                    DoCastSelf(SPELL_PLAGUE_CLOUD);
                });

                _eruptionScheduler.Schedule(7s, [this](TaskContext context){
                    instance->SetData(DATA_HEIGAN_ERUPTION, _currentSection);
                    if (_currentSection == 3)
                        _moveRight = false;
                    else if (_currentSection == 0)
                        _moveRight = true;

                    _moveRight ? _currentSection++ : _currentSection--;
                    context.Repeat(4s);
                }).Schedule(45s, [this](TaskContext /*context*/) {
                    StartFightPhase(PHASE_SLOW_DANCE);
                    Talk(EMOTE_DANCE_END); // avoid play the emote on aggro
                });
            }
        }

        bool IsInRoom(Unit* who)
        {
            if (who->GetPositionX() > 2826 || who->GetPositionX() < 2723 || who->GetPositionY() > -3641 || who->GetPositionY() < -3736)
            {
                if (who->GetGUID() == me->GetGUID())
                    EnterEvadeMode();

                return false;
            }
            return true;
        }

        void UpdateAI(uint32 diff) override
        {
            if (!IsInRoom(me))
                return;

            if (!UpdateVictim())
                return;

            if (Unit* victim = me->GetVictim())
            {
                if (!me->IsWithinDistInMap(victim, VISIBILITY_DISTANCE_NORMAL))
                    me->CastSpell(victim, SPELL_SUMMON_PLAYER, true);
            }

            _eruptionScheduler.Update(diff);

            scheduler.Update(diff);

            DoMeleeAttackIfReady();
        }
    };
};
}
}

void AddSC_nikocraft_naxx40_heigan()
{
    using namespace NikoCraftNaxx40;
    new NikoCraftNaxx40::boss_heigan_40();
}
