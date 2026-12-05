/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Telegraphs (docs/TELEGRAPHS.md in the repack): every enemy's attack is announced before it lands, so that skill -
 * stepping out of it - beats stats. Trash, world creatures, bosses; their auto-attacks too. Players are exempt (their
 * attacks are as ever), and so are NPCBots and everything players own (pets, guardians, totems, what they charm).
 *
 * A telegraph is a wind-up and a shape. The wind-up is a real cast, so the game shows it: the cast bar on your target
 * frame, the creature stopping and committing - it neither moves nor turns while it winds up (it focuses itself, as a
 * creature casting at nothing does). When it ends, only what is still inside the shape is hit:
 * - auto-attacks: a swing becomes "Swing" (SPELL_SWING), a wind-up of 35% of the attack time (1-1.5 sec) and a cone in
 *   front of the creature (120 degrees, its melee reach and a yard); step aside or behind it and the swing is a dodge
 *   (your "after a dodge" talents go off). The swing timer goes on as before: no swing is lost, each comes a little later;
 * - spells, read from their data: an instant harmful one gets a wind-up (1 sec), one with a cast time keeps it. Its shape:
 *   a cone (the game's cones are 90 degrees), a circle around the caster (Thunder Clap), a circle at the target's spot
 *   (Blizzard, a Fireball at you - it lands where you stood when the cast began). Whoever is outside it when it lands
 *   dodges it. Triggered casts (procs, scripted effects) are left as they are.
 * Players have a dodge for them: Tumble (SPELL_TUMBLE, every character learns it at login) - an 8-yard dash the way you
 * move (moving: your own run, sped up for a third of a second - the server never turns you or your camera; standing
 * still: a hop back along the pathfinder's way, in the air a hop the way your keys point, your facing kept) and 0.6 sec
 * in which nothing hurts you; a telegraphed attack landing meanwhile is a dodge.
 * Each shows on the ground as it winds up (NikoCraft.Telegraphs.Ground): its shape under the enemy - a red rim and a
 * faint inside, the area - and a brighter fill growing from the enemy to the rim, reaching it as the attack lands, then
 * a flash (one flat object owned by the enemy, its fill the model's own animation - tools/telegraphs/ground.py; the
 * client patch has the models).
 * NPCBots step out too (NikoCraft.Telegraphs.BotDodge): an attack winding up with a bot inside its shape - a swing's
 * target, anyone in a spell's - sends it out, if it notices (its skill: casual 60%, veteran 85%, gladiator 97%) and as
 * quickly as it notices a cast to kick; at a run to the nearest spot clear of the shape (and of the other telegraphs
 * about) - too far to make it in time, it tumbles as a player would, just before the hit, so the hop carries it on out
 * and Tumble's moment of safety covers the hit (its own 5 sec cooldown). It is held there,
 * no cast and no move of its own, until the attack lands. A tank takes the swings aimed at it (it holds the enemy where
 * it is; NikoCraft.Telegraphs.BotDodge.TankSwings sends it out of those too), and guards a spell from in front when its
 * guard can take it (the tank kit, NikoCraftTanking::BotPlanGuard) - else it steps out like anyone.
 * Around a player the telegraphs go to its HUD (the NikoCraftTelegraphs addon: a radar of the shapes, a warning while
 * you stand in one) - "NCTG" addon messages, 10 a second while there are some near.
 *
 * Settings (npcbots.conf): NikoCraft.Telegraphs.Enable, .AutoAttacks, .Spells, .MeleeWindUpPct, .SpellWindUp, .Ground,
 * .SwingPace, .CasterPace, .TumbleReport, .BotDodge, .BotDodge.TankSwings.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_TELEGRAPH_H
#define NIKOCRAFT_TELEGRAPH_H

#include "Define.h"
#include "nikocraft_tanking.h"
#include "ObjectGuid.h"
#include "SharedDefines.h"
#include <string>

class AuraEffect;
struct Position;
class Creature;
class Player;
class Spell;
class SpellInfo;
struct MovementInfo;
class Unit;

namespace NikoCraftTelegraph
{
    constexpr uint32 SPELL_SWING = 111100;      // a creature's swing winding up (tools/telegraphs/telegraphs.py)
    // the other swings (heavy and light attacks, tank busters, combos): the same wind-up, named
    constexpr uint32 SPELL_HEAVY_BLOW = 111101;     // half a second longer, hits hard
    constexpr uint32 SPELL_CRUSHING_BLOW = 111102;  // a tank buster: no guard stops it - dodge it (elites, rares, bosses)
    constexpr uint32 SPELL_FLURRY = 111103;         // three quick strikes after one wind-up
    // what the fight does to the creature: off guard after a big attack; its attacks perfectly dodged or blocked (a stack
    // each - three and it is staggered); staggered
    constexpr uint32 SPELL_EXPOSED = 111104;
    constexpr uint32 SPELL_OFF_BALANCE = 111105;
    constexpr uint32 SPELL_STAGGERED = 111106;
    enum SwingKind : uint8
    {
        SWING_LIGHT    = 0,
        SWING_HEAVY    = 1,
        SWING_CRUSHING = 2,
        SWING_FLURRY   = 3,
    };
    bool IsSwing(uint32 spellId);               // one of the swings' wind-ups
    void Feedback(Unit* victim, uint32 kit);    // a look on a player: a dodge, a tumble through, a guard (KIT_FEEDBACK_*)
    // the moves by creature type: a signature move each kind of creature uses every 10-16 sec of a fight (not bosses) -
    // real spells, warned and dodged as any (tools/telegraphs/telegraphs.py)
    constexpr uint32 SPELL_LUNGE = 111110;      // wolves, cats, hyenas, raptors, rogues: leaps onto your spot
    constexpr uint32 SPELL_MAUL = 111111;       // bears, gorillas, crabs, scorpids, core hounds: a cone in front
    constexpr uint32 SPELL_GORE = 111112;       // boars, rhinos, tallstriders, crocolisks: charges onto your spot, knocks back
    constexpr uint32 SPELL_WEB_SPIT = 111113;   // spiders, silithids: roots you if you're on the spot
    constexpr uint32 SPELL_DIVE = 111114;       // birds, bats, wind serpents, wasps: dives onto your spot
    constexpr uint32 SPELL_STOMP = 111115;      // giants, demons, mechanicals, worms: a circle around it, knocks back
    constexpr uint32 SPELL_SHIELD_BASH = 111116;    // humanoid fighters: a short cone, cuts a cast short
    constexpr uint32 SPELL_GRASP = 111117;      // undead: roots you if you're on the spot
    constexpr uint32 SPELL_ERUPTION = 111118;   // elementals: the ground erupts at your spot
    constexpr uint32 SPELL_WING_BUFFET = 111119;    // dragonkin: a cone in front, knocks back
    // the looks the server plays itself (tools/telegraphs/telegraphs.py KIT_NAMES - SpellVisualKit ids): a swing's
    // impact on whoever it lands on; the feedback on you - a perfect guard, a dodge, an attack tumbled through, a guard
    constexpr uint32 KIT_IMPACT_LIGHT = 15605, KIT_IMPACT_CRUSHING = 15606, KIT_IMPACT_HEAVY = 437;
    constexpr uint32 KIT_FEEDBACK_PERFECT = 15617, KIT_FEEDBACK_DODGE = 15618, KIT_FEEDBACK_TUMBLE = 15619,
        KIT_FEEDBACK_BLOCK = 15620;
    constexpr uint32 SPELL_STEP_BACK = 111120;  // humanoid casters: hop away from whoever crowds them
    // AllCreatureScript::OnAllCreatureUpdate: a creature in a fight uses its move when it's due and it can
    void OnCreatureUpdate(Creature* creature, uint32 diff);
    // spell_nikocraft_move (AfterCast): a leap, a charge or a dive carries the creature to its spot; Step Back hops away
    void MoveLanded(Unit* caster, uint32 spellId, Position const* dest);
    uint32 MoveOf(Creature const* creature);    // its move (0: none - a critter, a boss, a pet...)
    constexpr uint32 SPELL_TUMBLE = 111014;     // the players' dodge (tools/classless/classless.py)
    // mob mentality: the creatures fighting one target take turns, keep a beat, surround it, follow each other's openers,
    // cut off its escape, herd it to a wall, read its habits, follow a leader and lose their nerve
    constexpr uint32 SPELL_PACK_LEADER = 111107;    // a buff: it leads its pack - its fall shakes the rest
    constexpr uint32 SPELL_SHAKEN = 111108;     // its leader fell, or two of its pack fell fast: it hesitates
    constexpr uint32 SPELL_DESPERATE = 111109;  // badly hurt with nowhere to run: it hits harder, rests less
    // the self test: what a target's pack did
    struct MobStats
    {
        uint32 gated = 0;                           // attacks held back (turns, the beat)
        uint32 maxWinding = 0;                      // most winding up at it at once
        uint32 maxEngaged = 0;                      // most called in to melee at once
        uint32 minBeat = 0xFFFFFFFF;                // shortest gap between two of them landing on it (ms)
        uint32 landed = 0, turns = 0;               // attacks landed; turns over (stepped back for another)
        uint32 comboCalls = 0, comboFromBehind = 0, combos = 0;   // follow-ups called, from behind, made
        uint32 flanks = 0, intercepts = 0, herds = 0;             // placed at your side/back, in your way, herding you
        uint32 holds = 0, punishes = 0, guardBreaks = 0, leads = 0, kicks = 0;   // your habits read
        uint32 shaken = 0, fled = 0;
        uint32 comboLost = 0, waits = 0;            // follow-ups lost (missed their moment, the follower unable); waiting ones held
        uint32 winded = 0;                          // creatures winded by a long chase (enemies tire: nikocraft_vigor.h)
        bool wall = false;                          // a wall near you found (herding), the world's way to it
        float wallAngle = 0.f;
    };
    // SmartAI::AttackStart: a creature its pack places (standing off, or at its angle round `who`) - its AI's own chase,
    // started each time it goes in or out of reach, would undo that
    bool MobHoldsPlace(Creature const* creature, Unit const* who);
    // a creature waiting its turn in its pack (it hits no one meanwhile: its threat doesn't fade - nikocraft_tanking.cpp)
    bool MobIsWaiting(Creature const* creature);
    // Unit::resetAttackTimer: this unit's swing was held back this tick (its pack's turn, its follow-up's moment) - its
    // short wait stays (the AI's reset to a whole swing would make it 2 sec late)
    bool HeldSwing(Unit const* unit);
    // the Vigor combos (nikocraft_combos.cpp): a boss (no knockdown for it), an attack put Off Balance, Exposed for a while
    bool IsBossLike(Unit const* unit);
    void PutOffBalance(Unit* unit);
    void ExposeFor(Unit* unit, uint32 ms);
    // what a guarded swing counts as for the procs (block, parry - both under Blade Wall)
    uint32 GuardProcEx(Unit const* victim, NikoCraftTanking::Guard kind);

    enum class Shape : uint8
    {
        Circle,
        Cone,
    };

    void LoadConfig();
    bool Enabled();
    void ForceSwing(ObjectGuid caster, uint8 kind);  // the self test: this creature's next swing is of this kind
    // Spell::cast: a creature's spell is let go (its cast bar done) - its rest runs from when it lands, a missile's
    // flight included: no wind-up starts while it's on its way (the overlap soak: Net, Frostbolt)
    void OnLaunch(Spell const* spell);
    // Spell::prepare: a creature's attack cast while it still rests after its last one waits out the rest - it is cast
    // then, its cast bar starting then (no attack the moment the last one lands - a spell's cast started at once and
    // only landed late). True: put off (this cast goes no further)
    bool DeferCast(Spell* spell);

    // one attack at a time (the overlap soak): an extra attack (a proc - Thrash) of a telegraphing creature isn't
    // made - it would land with no wind-up, on top of its swing (Unit::AttackerStateUpdate)
    bool DropsExtraAttack(Unit const* attacker);
    // Spell::prepare: a harmful instant a creature cast beside its swing's wind-up (one not telegraphed) - the swing
    // gives way (its wind-up cut), and the rest runs from the spell
    void AfterBesideCast(Unit* caster, SpellInfo const* info);
    // the self test, since Record: attacks seen (swings and spells), attacks at once (a swing landing while it casts, a
    // spell going off as it winds up a swing, one sooner than the rest after the other), melee hits with no wind-up; a few told
    // the self test: the screen's messages ("NCTI": an attack at you, cut short, a heavy hit, your dodge / guard) sent to
    // a player since Record
    // the self test: a creature's attacks as they came, since Record - (ms, what): "W<kind>" a wind-up started (its ms),
    // "C" a spell's cast started (its ms), "L" an attack landed (swing or spell), "R" a rest set (its ms)
    struct Beat
    {
        uint64 at = 0;
        char what = 0;
        uint32 value = 0;
        std::string note;
    };
    // the self test's view of a player's client: what the server tells it of the shapes on the ground - created (C),
    // destroyed (D), out of range (O) - so a test knows which shapes its screen still has
    // (Object::BuildCreateUpdateBlockForPlayer, DestroyForPlayer, the visibility updates)
    void ClientTold(Player* player, ObjectGuid object, char what);
    // does this unit telegraph its attacks (a creature no player or bot owns)
    bool Telegraphs(Unit const* unit);

    // Unit::AttackerStateUpdate: a telegraphing creature's swing winds up instead - true: the swing waits for it
    bool InterceptMelee(Unit* attacker, Unit* victim, WeaponAttackType attType);
    // the Swing's effect (its spell script): the swing lands if its target is still in the cone, else it was dodged
    void ResolveSwing(Unit* caster);
    // Spell::prepare, after the cast time: a creature's harmful cast gets its telegraph - `castTime` raised to the
    // wind-up for an instant one; `lockFacing`: it holds still and keeps facing where it faces now
    void OnPrepare(Spell* spell, int32& castTime, bool& lockFacing);
    // Spell::AddUnitTarget: is this target outside the telegraph now (it dodged)
    bool Dodged(Spell const* spell, Unit const* target);
    // ... or not dodged: did a guard stop it (NikoCraftTanking) - 0 no, 1 blocked, 2 parried
    uint8 Guarded(Spell const* spell, Unit* target);
    // Spell::finish: the cast is over, its telegraph goes
    void OnFinish(Spell const* spell, bool ok);     // ok: the cast went off (the attack landed); else it was cut short
    // a unit died or left the world (Unit::setDeathState, Unit::RemoveFromWorld): every shape of its goes at once, whatever
    // its attack was doing (screenshots, 2026-11-29: a cone left at a Crazed Wildkin's corpse)
    void OnDeath(Unit* unit);
    // the safety net: every shape on the ground is in a book (its owner, when it came, when its landing's fade ends);
    // each player's screen is checked ten times a second, and a shape on it that no attack means any more - its creature
    // dead or gone, its landing's fade over, its telegraph over - goes, and is said in the log. What it caught lately
    // (kept for every player, "why - shape - owner"); `clear` empties it
    // a shape hidden already (its model's hiding animation sent to the clients that show it), off the map half a second on
    // a shape's object (whole, or one of its pieces - ground.py), and the ones within `range` of `center` (the tests)
    bool IsGroundEntry(uint32 entry);

    // a player's update: the telegraphs near it go to its HUD (and a channel at it takes the spot of its next tick)
    void OnPlayerUpdate(Player* player, uint32 diff);
    // AuraEffect::PeriodicTick: a creature's channel at a player (Mind Flay, Drain Life, Arcane Missiles) - each tick
    // lands only where the player stood a moment before it (a small circle on the ground fills till then): moved off it,
    // tumbling or guarding, the tick misses (true: skip it)
    bool ChannelTickMisses(AuraEffect const* eff, Unit* caster);
    // the self test: a creature's beam - its spell, its next tick's spot (aimed yet), the ticks that hit and missed
    // (`why`: a letter a tick - H hit, U not aimed yet, O off its spot, E tumbling or feinting, G guarded)
    void OnLogout(Player* player);

    // Tumble, the dodge every character has: a quick roll the way it moves (back if it stands still) and 0.6 sec in
    // which nothing hurts it - a telegraphed attack landing meanwhile is a dodge
    bool Tumbling(Unit const* unit);
    // ... and Feint, a timed dodge (the tree pass): for 1 sec after it, a telegraphed attack that lands is dodged
    void Feinted(Unit* unit);
    bool Evading(Unit const* unit);             // tumbling or feinting: the telegraphs count it out of the shape
    float TumbleDirection(Unit const* unit);    // the roll's heading, from its movement keys
    void Tumble(Unit* unit);                    // the roll itself
    // a player's lunge: the push (yards a second across and up), how long it flies and where it comes down (to the unit)
    void TumbleArc(Unit const* unit, float heading, bool airborne, float& across, float& up, float& seconds, float& landing,
        float distance = 8.f);  // distance: 8 yards (a dive, sprinting: further - nikocraft_vigor.h)
    // the movement handler: the player's client says it came down (MSG_MOVE_FALL_LAND) - a lunge's real distance is told
    void OnLanded(Player* player, MovementInfo const& landing);
    // ... and took the push (CMSG_MOVE_KNOCK_BACK_ACK) - its movement flags then go to the log
    void OnKnockbackAck(Player* player, uint32 flags);

    // the pace (NikoCraft.Telegraphs.SwingPace, .CasterPace): Unit::CalculateMeleeDamage - a resolved swing's
    // damage, raised as much as the swings slowed
    uint32 SwingDamage(Unit const* attacker, uint32 damage);
    // SmartAI: the unit's only cast is a swing winding up (a spell that's due goes ahead of it), and a cast event's
    // timer for it (shorter for a telegraphing creature)
    bool OnlySwinging(Unit const* unit);
    // Spell::prepare: it winds up a telegraph now (an attack or a swing) - an instant spell it casts meanwhile (a buff, a
    // summon, a mechanic that must land) is cast beside it, not in its place
    bool WindingUp(Unit const* unit);
    uint32 CasterTimer(Unit const* unit, uint32 timer);
    int32 CastTimeFor(Unit const* unit, int32 castTime);   // a telegraphing creature's cast time: quicker, not under the wind-up

    // NPCBots stepping out (NikoCraft.Telegraphs.BotDodge): an attack winding up with a bot inside orders it out; the
    // bot's update carries the order out and holds it there - no move of its own, no cast on the way - till it lands
    void BotUpdate(Creature* bot);              // bot_ai::GlobalUpdate, every update
    bool BotHolds(Unit const* bot);             // bot_ai::BotMovement / GetInPosition: no move of its own now
    bool BotHoldsCast(Unit const* bot);         // bot_ai::doCast: no cast now (it's on its way out)

    // the self test: what a creature's telegraphs did so far, and the one up now
    struct Results
    {
        uint32 swingHits = 0, swingDodges = 0, spellHits = 0, spellDodges = 0;
        uint32 swingsStarted = 0, swingsResolved = 0, swingsEndedUnresolved = 0;   // what became of the wind-ups
        uint32 playerSpellHits = 0, playerSpellDodges = 0;                           // ... of the spells, on players
        uint32 groundLanded = 0, groundCut = 0;      // shapes on the ground gone after their flash / at once (cut short)
        uint32 nextSwingMs = 0;                      // the swing timer after the last swing resolved (the pace)
        uint32 botHits = 0, botDodges = 0;           // swings and spells on NPCBots
        // bots inside a shape as it started: sent out (of them with Tumble), didn't notice, no time, a tank holding,
        // no way out
        uint32 botsOrdered = 0, botsTumbled = 0, botsMissed = 0, botsLate = 0, botsHeld = 0, botsNoWay = 0;
        uint32 botsGuarded = 0;                      // ... a tank holding that raised its guard
        // the swings' kinds started, feints, and what the fight did to the creature
        uint32 heavyBlows = 0, crushingBlows = 0, flurries = 0, flurryHits = 0, feints = 0;
        uint32 exposed = 0, offBalance = 0, staggered = 0;
        uint32 lastRestMs = 0;                       // the rest its last attack left it (its attack timers)
        uint32 moves = 0;                            // its moves by creature type used of itself (OnCreatureUpdate)
        uint32 overlaps = 0;                         // attacks at once: a swing and a spell together, or too close (OnMeleeHit)
    };
    // ... the shape on the ground of the one up now (true: its object is there): the object, its fill animation's length
    // and the wait before the fill starts (the two make the wind-up) - and the setting
    bool Ground(ObjectGuid caster, ObjectGuid* shape, uint32* length = nullptr, uint32* wait = nullptr);
    void SetGround(bool on);
    // ... a volley's spots (a 2-yard circle where each target stood) and their shapes on the ground
}

#endif
