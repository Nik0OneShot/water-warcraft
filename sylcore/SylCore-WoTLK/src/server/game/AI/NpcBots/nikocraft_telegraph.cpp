/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Telegraphs - see nikocraft_telegraph.h and docs/TELEGRAPHS.md in the repack.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_telegraph.h"
#include "nikocraft_treasure.h"
#include "nikocraft_vigor.h"
#include "nikocraft_combos.h"
#include <fstream>
#include "nikocraft_tanking.h"
#include "bot_ai.h"
#include "CellImpl.h"
#include "Chat.h"
#include "PassiveAI.h"
#include "Config.h"
#include "Creature.h"
#include "GameTime.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Random.h"
#include "Timer.h"
#include "Map.h"
#include "MotionMaster.h"
#include "MoveSplineInit.h"
#include "PathGenerator.h"
#include "PointMovementGenerator.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "GameObject.h"
#include "WorldPacket.h"
#include "UpdateData.h"
#include "WorldSession.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
    using NikoCraftTelegraph::Shape;

    constexpr float PI = float(M_PI);
    constexpr float SWING_ARC = 2.f * PI / 3.f;     // a swing: 120 degrees in front
    constexpr float SWING_LEEWAY = 0.5f;            // ... its melee reach and half a yard
    constexpr float CONE_ARC = PI / 2.f;            // the game's cones (Spell::SelectImplicitConeTargets: 90 degrees)
    constexpr float SPOT_RADIUS = 2.f;              // a spell at you lands where you stood, this wide
    // ... where you stand this long before it lands: the circle follows you, then lands there - time to react and step out
    // (2 yards and your body at a run: under half a second), not to have walked off long before
    constexpr uint32 SPELL_AIM_LEAD = 900;
    // a channel at a player (Mind Flay, Drain Life, Arcane Missiles): each tick lands where the player stood a moment
    // before it - this wide, aimed this long before the tick (its period less a little, at most the max): keep moving
    // and it misses, even slowed
    constexpr float BEAM_RADIUS = 1.5f;
    constexpr uint32 BEAM_AIM_MAX = 800, BEAM_AIM_MIN = 250, BEAM_AIM_SLACK = 200;
    constexpr uint64 BEAM_SAME_TICK = 200;          // ms: a spell's other periodic effects tick with the first
    constexpr float MIN_AREA_RADIUS = 2.f;
    constexpr float DEFAULT_CONE_LENGTH = 8.f;
    constexpr uint32 MIN_MELEE_WINDUP = 1000, MAX_MELEE_WINDUP = 1500;  // 0.5-1 sec was too hectic
    // the swings (heavy and light attacks, tank busters, combos, an uneven rhythm, openings, stagger)
    constexpr uint32 HEAVY_EXTRA = 500;             // a Heavy Blow winds up this much longer than a swing
    constexpr uint32 CRUSHING_WINDUP = 2000;        // a Crushing Blow at least this long - no guard stops it: time to dodge
    constexpr uint32 SWING_PCT[4] = { 80, 180, 250, 50 };   // damage, % of a (paced) swing: a light one, a Heavy Blow, a
                                                    // Crushing Blow, each of a Flurry's strikes
    constexpr uint32 FLURRY_HITS = 3, FLURRY_GAP = 250;     // a Flurry's strikes, this far apart (ms)
    constexpr uint32 EXPOSED_MS = 1500;             // off guard after a heavy blow or a Crushing Blow
    constexpr uint32 STAGGER_MS = 2000, BOSS_STAGGER_MS = 3000;   // staggered: stunned (a boss: exposed that long instead)
    constexpr uint32 OFF_BALANCE_MS = 10000;        // its stacks last this long from the last one
    constexpr uint8 OFF_BALANCE_MAX = 3;            // ... at this many it is staggered
    constexpr uint32 CRUSHING_FIRST_MIN = 8000, CRUSHING_FIRST_MAX = 14000;   // a fight's first Crushing Blow comes then
    constexpr uint32 CRUSHING_EVERY_MIN = 16000, CRUSHING_EVERY_MAX = 24000;  // ... and the next ones as far apart
    constexpr uint64 RHYTHM_NEW_FIGHT = 12000;      // this long without a swing: the next one begins a new fight
    constexpr uint32 FEINT_CHANCE = 6, PAUSE_CHANCE = 12;   // % - a Heavy Blow cut short (a feint); a pause after an attack
    constexpr uint32 MOVE_FIRST_MIN = 4000, MOVE_FIRST_MAX = 8000;     // a fight's first move by creature type comes then
    constexpr uint32 MOVE_EVERY_MIN = 10000, MOVE_EVERY_MAX = 16000;   // ... the next ones as far apart
    constexpr uint32 MOVE_RETRY = 1000;             // it couldn't (out of reach, no sight): it looks again this soon
    constexpr uint64 MOVE_NEW_FIGHT = 5000;         // this long unseen in a fight: the next time, a new fight
    constexpr float MOVE_REACH = 25.f;              // a move at your spot from this far
    constexpr float STEP_BACK_YARDS = 8.f;
    constexpr float HUD_RANGE = 40.f;               // telegraphs this near a player go to its HUD
    constexpr uint32 HUD_INTERVAL = 100;            // ms
    constexpr uint64 STALE_AFTER = 10000;           // ms past its end: a leftover telegraph is dropped
    constexpr float TUMBLE_DISTANCE = 8.f;          // a roll of 8 yards...
    constexpr float TUMBLE_SPEED = 25.f;            // ... swimming or flying: straight on at this speed
    constexpr float TUMBLE_HOP_SPEED = 20.f;        // standing still or in the air: a hop the server moves, 0.4 sec...
    constexpr float TUMBLE_HOP = 1.2f;              // ... this high over the way (the game's jump - Disengage's look)
    constexpr float TUMBLE_GROUND_TIME = 0.35f;     // a player's lunge (a knockback) flies this long to level ground...
    constexpr float TUMBLE_GROUND_LIFT = 1.5f;      // ... lifting you at least this (yards a second up)
    constexpr float TUMBLE_AIR_TIME = 0.45f;        // ... mid-jump: this long ...
    constexpr float TUMBLE_AIR_LIFT = 2.f;          // ... and at least this
    constexpr uint64 TUMBLE_WATCH_MS = 1500;        // the lunge's landing awaited this long (then where you are counts)
    constexpr float GRAVITY = 19.2911f;             // the client's (yards a second squared)
    constexpr uint32 MOVE_REPORT_MAX = 600;         // ms: a moving player is carried on from its last report this long at most
    constexpr float TUMBLE_MIN = 1.f;               // less room than this: no roll (a wall right there)
    constexpr float TUMBLE_DETOUR = 1.25f;          // the way may run this much longer than the roll (around a crate)
    constexpr size_t HUD_MESSAGE_MAX = 240;         // an addon message's room
    // the shape on the ground (tools/telegraphs/ground.py): one object per telegraph - GO_GROUND_FIRST + shape (a circle,
    // the 90-degree cone, the 120-degree cone) * 3 + duration set; its model one yard across its radius (the object's
    // scale is the shape's radius), the area there at once and the fill growing to the rim in one of the model's own
    // animations (Custom0-3, each of a length in its set), then a flash - the hit
    constexpr uint32 GO_GROUND_FIRST = 930101;
    // ... laid in tiles (one flat shape can't lie on a curved floor): the tiles of a 6x6 grid over the shape's square that
    // hold any of it (piece = forward band * 6 + side band), each its own object laid on the floor right under it (Drape),
    // depth tested; each reaches a little into its neighbours, its alpha fading out there as theirs fades in so the two
    // make the shape's own (ground.py tile_alpha - tiles that only met, or overlapped, looked choppy). Entry:
    // GO_TILE_FIRST + ((tint / 10 * 3 + shape) * 3 + set) * TILES + piece; TILE_WHOLE: the one-piece model (a small shape)
    constexpr uint32 GO_TILE_FIRST = 934001;
    constexpr uint32 TILE_GRID = 6, TILES = TILE_GRID * TILE_GRID, TILE_WHOLE = TILES * 21;
    // ... and each tile's four halves (ground.py: piece TILES + tile * 4 + forward half * 2 + side half): a tile steeper
    // than TILE_SPLIT_SLOPE is laid as its halves
    constexpr uint32 TILE_PIECES = TILES * 21;      // (each half's four quarters too: TILES * 5 + half index * 4 + quarter)
    constexpr double TILE_SPLIT_SLOPE = 0.3;
    constexpr double TILE_SPLIT_BEND = 0.1;         // ... or whose floor bends more than this (yd) off its plane: a fold under
                                                    // a whole tile poked through it (the client test, 2026-11-29)
    constexpr uint32 GO_TILE_END = GO_TILE_FIRST + 8 * 3 * 3 * TILE_PIECES;
    constexpr float TILE_MIN_RADIUS = 2.5f;         // a smaller shape: one piece (FitPiece)
    constexpr float TILE_LIFT = 0.04f;              // a tile over the highest of its floor points ...
    constexpr int TILE_SUB = 5;                     // ... the floor found on a 5x5 grid of points over each tile ...
    constexpr double TILE_BUMP_MAX = 0.45;           // ... the tile lifted over all of them, this much at most (a taller bump pokes through, as a rock)
    constexpr uint32 GO_GROUND_FRIENDLY = 10;       // + this: the green shapes - a friendly creature's attack (drawn under the red)
    constexpr uint32 GO_GROUND_UNBLOCKABLE = 20;    // + this: the purple shapes - a Crushing Blow (no guard stops it)
    // ... what an attack does, by colour and pattern: a Heavy Blow orange; a spell that interrupts, stuns, silences or
    // scares yellow - one that knocks back with arrows pointing out, one that roots with a web; a Flurry's cone its three
    // bands
    constexpr uint32 GO_GROUND_HEAVY = 30, GO_GROUND_CONTROL = 40, GO_GROUND_KNOCKBACK = 50, GO_GROUND_ROOT = 60, GO_GROUND_FLURRY = 70;
    constexpr float HEAVY_REACH = 1.3f;             // a Heavy Blow's cone (and reach): this much longer
    constexpr uint32 GROUND_SETS[3][4] = { { 500, 600, 700, 800 }, { 900, 1000, 1250, 1500 }, { 2000, 2500, 3000, 4000 } };
    constexpr uint32 GROUND_GONE = 240;             // ms after the hit: the flash (120) and the fade (120) - the model's
                                                    // own; the object goes then (tools/telegraphs/ground.py FLASH_MS, FADE_MS)
    constexpr float GROUND_LIFT = 0.06f;            // over the floor (FitPiece; the shape is depth tested - no flicker at this)
    // the last FitPiece on this thread (the client test reports it): the floor's points, how far the highest stood over
    // the fitted plane, how far the shape was lifted, its slope, the points still over it (sunk parts), the rays cut short
    struct FitReport
    {
        float need = 0.f, lift = 0.f, slope = 0.f, rise = 0.f;
        uint32 points = 0, sunk = 0, cut = 0;
        uint32 tiles = 0;                           // tiles (Drape): how many, how far over their floor points (mean, most)
        float floatMean = 0.f, floatMax = 0.f;
    };
    thread_local FitReport t_lastFit;
    // ... and the last Drape's joins: how far apart the tiles meeting at a corner are drawn (most, and how many corners
    // over 0.1 yd), the floor's most over a tile (sunk), how many halves and quarters were laid
    struct GapReport { float gapMax = 0.f; uint32 gapsOver = 0; float sinkMax = 0.f; uint32 halves = 0, quarters = 0; };
    thread_local GapReport t_lastGaps;
    constexpr int FIT_RINGS = 6;                    // (pieces) the floor under a shape sampled on this many rings
    constexpr float FIT_ROCK = 1.f;                 // (pieces) a point higher over the fitted floor: a rock or a wall
    constexpr float FIT_STEP = 0.5f;                // a whole shape: the floor followed out from its middle this far a step
    constexpr float FIT_CLIMB = 2.f;                // ... each step's floor looked for under this much over the last one's
    constexpr float FIT_WALL_SLACK = 0.1f;          // (the floor's own roughness: this much more rise before a wall ...
    constexpr float FIT_DROP_SLACK = 0.3f;          // ... and more drop before a drop - a step down; past it the shape hangs
                                                    // level over the drop - followed down a cliff, tiles met 1.5 yd apart)
    constexpr float FIT_WALL = 1.0f;                // ... a rise steeper than this (45 degrees): a wall - the ray ends there
                                                    // (steeper, a bank the tiles can't tilt to: they kinked - the shape goes
                                                    // into it instead, hidden there as by a wall)
    constexpr double FIT_MAX_SLOPE = 1.25;           // the shape tilted 45 degrees at most
    constexpr double FIT_UPPER = 0.75;              // the plane leans a little to the floor's high points (an expectile fit)
    constexpr double FIT_COVER = 1.0;               // ... and is lifted over all of them (over 90%, the highest bumps cut
                                                    // notches out of it)
    constexpr float FIT_LIFT_MAX = 0.4f;            // ... this much at most (a taller one is a rock: it hides what is behind)
    constexpr float GROUND_SEEN = 80.f;             // shown only with a player this near
    constexpr uint32 GROUND_LINGER = 1000;          // ms past the wind-up a forgotten shape lives on (it goes at the hit)
    constexpr float BOT_EXIT_MARGIN = 1.f;          // a bot steps this far past a shape's edge (its body besides)
    constexpr uint32 BOT_DODGE_SLACK = 100;         // ms: a bot's way out must be done this long before the hit
    constexpr uint32 BOT_DODGE_LINGER = 250;        // ms past the hit a bot stays out
    constexpr uint32 BOT_DODGE_STALE = 5000;        // ms past that an order of a bot that went away is dropped
    constexpr uint32 TUMBLE_COOLDOWN = 5000;        // Tumble's (tools/classless/classless.py) - a bot keeps its own count
    // a circle is never quicker than walking out of it from the middle (the boss pass): its radius and a body at running
    // speed and a moment to react - 10 yards about 1.9 sec, 20 about 3.3 - at most this
    constexpr float WALK_SPEED = 7.f;               // yards a second: running
    constexpr float WALK_BODY = 1.25f;              // a body and a little margin past the rim
    constexpr uint32 WALK_REACT = 300, WALK_MAX = 4000;
    constexpr float CONE_LENGTH_MAX = 150.f;        // a cone's shape at most (its data may say 50000 yards)
    constexpr size_t VOLLEY_SPOTS_MAX = 25;         // a volley's targets given a spot (the rest: as it began, out of it)
    // a boss's warning cast with no shape of its own, whose blow a script lands when it ends: the cast shows the blow's
    // shape, for the cast's own time (no pace, no walk-out - the script's timing is the boss's) - the boss passes
    struct ShapeOf
    {
        uint32 cast, blow;
    };
    constexpr ShapeOf SHAPE_OF[] = {
        { 33923, 38795 },   // Murmur's Sonic Boom (Shadow Labyrinth): 5 sec to get 34 yards away
        { 29973, 29973 },   // the Shade of Aran's Arcane Explosion (Karazhan): its own 10 sec - after his Mass Slow, the
                            // 22 yards out take about 8 (the caster pace left 6.7)
        { 34172, 34190 },   // Void Reaver's Arcane Orb (the Eye): where the orb bursts, 20 yards wide
        { 38523, 38524 },   // Netherspite's Netherbreath (Karazhan): the cone its cast breathes as it ends
        { 41056, 41057 },   // the Ymirjar Battle-Maiden's Whirlwind (Icecrown and elsewhere): its 8 yards as it ends
        { 69679, 69680 },   // the gunship's Rocket Artillery (Icecrown): where the rocket lands
        { 28785, 28786 },   // Anub'Rekhan's Locust Swarm (Naxxramas): the 3 sec cast shows the swarm's 25 yards
        { 54021, 54022 },   // ... and its 30 in the 25-player raid
    };
    // a fight's mechanics, not attacks to step out of: cast as the game does - no shape, no dodge (spells that only pick
    // their targets for a script, put players in a phase or another shape, hold a ritual's victim, or shatter those a boss
    // turned to stone - the circle under each target would let anyone sidestep them) - the boss passes
    constexpr uint32 MUST_LAND[] = {
        20534, 20618,               // Majordomo Executus's Teleports (Molten Core: into the coals)
        20037,                      // Razorgore's Explode Orb (Blackwing Lair)
        21147,                      // Azuregos's Arcane Vacuum (pulls everyone near to him)
        21150, 24776,               // Summon Player (Azuregos, the Emerald dragons: whoever wanders off)
        23138,                      // Shazzrah's Gate (Molten Core: picks whom he blinks to)
        23427,                      // Nefarian's Summon Infernals (Blackwing Lair: the warlocks' class call)
        23642,                      // Nefarius's Corruption (Blackrock Spire: the Vaelastrasz event)
        30618,                      // Warbringer O'mrogg's Beatdown (Shattered Halls: picks whom he turns to)
        30738,                      // Kargath Bladefist's Blade Dance Targeting (Shattered Halls)
        31550,                      // Chrono Lord Deja's Banish Dragon Helper (the Black Morass)
        33336, 33337,               // Memory Wipe (Old Hillsbrad: the escape)
        33676,                      // Blackheart the Inciter's Incite Chaos (Shadow Labyrinth: the script charms)
        36859,                      // Harbinger Skyriss's Mind Rend (the Arcatraz: the warden's event)
        38194,                      // Talon King Ikiss's Blink (Sethekk Halls: picks where he blinks)
        44224, 44232,               // Kael'thas's Gravity Lapse and Clear Flight (Magisters' Terrace)
        46372,                      // Ahune's Ice Spear Target Picker
        47743,                      // Anomalus's Create Rift (the Nexus)
        24699,                      // Renataki's Vanish (Zul'Gurub)
        24721,                      // Buru's Transform (the Ruins of Ahn'Qiraj)
        48278,                      // the Ritual Channelers' Paralyze (Utgarde Pinnacle: Svala's sacrifice)
        49356, 53463,               // Tharon'ja's Decay Flesh and Return Flesh (Drak'Tharon Keep: skeletons and back)
        50810, 61546,               // Krystallus's Shatter (Halls of Stone: those turned to stone can't move)
        57496,                      // Herald Volazj's Insanity (Ahn'kahet: each player to a phase of their own)
        60291, 60293, 60294, 60295, // Herald Volazj's whispers
        66545,                      // Argent Confessor Paletress's Summon Memory (Trial of the Champion)
        68912,                      // the Devourer of Souls's Wailing Souls targeting (the Forge of Souls)
        68987,                      // Ick's Pursuit (Pit of Saron: whom he chases)
        // the Burning Crusade raids
        30004,                      // the Shade of Aran's Flame Wreath (Karazhan: the three who get the ring)
        30541,                      // Magtheridon's Blaze (whom the fire comes up under)
        30657,                      // Magtheridon's Quake (it shakes the room's triggers, not players)
        32111, 35354,               // Archimonde's Finger and Hand of Death (Hyjal: the leash near the tree, the enrage)
        33365,                      // Kael'thas's Select True Beam (the Eye: it picks among his advisors' beams)
        33525,                      // Gruul's Ground Slam (the pull, and the stoning his Shatter breaks)
        33654,                      // Gruul's Shatter (those turned to stone can't move anyway - as Krystallus's)
        35941,                      // Kael'thas's Gravity Lapse (the Eye: teleports and floats everyone)
        37676,                      // Leotheras's Insidious Whisper (Serpentshrine: who fights an inner demon)
        38028,                      // Morogrim's Watery Grave (Serpentshrine: the four sent to the graves)
        38215, 38216, 38217, 38218, 38231, 40584, // Hydross's Marks of Hydross (Serpentshrine: the marks are the
        38219, 38220, 38221, 38222, 38230, 40583, // fight's clock) and Marks of Corruption
        39992,                      // Najentus's Needle Spine targeting (Black Temple: picks three)
        40251,                      // Teron Gorefiend's Shadow of Death (Black Temple: the one he makes a spirit)
        40869,                      // Mother Shahraz's Fatal Attraction (Black Temple: teleports three together)
        40880, 40882, 40883, 40891, 40896, 40897, // Mother Shahraz's Prismatic Auras (a raid aura, not an attack)
        43152,                      // Zul'jin's Lynx Rush (Zul'Aman: a haste whose dummy reaches everyone)
        44869,                      // Kalecgos's Spectral Blast (Sunwell: whom he sends to the spectral realm)
        45892,                      // Kil'jaeden's Sinister Reflection (Sunwell: whom he copies - four in a row)
        // the Wrath raids
        28089,                      // Thaddius's Polarity Shift (Naxxramas: each player's charge - the fight)
        28832, 28833, 28834, 28835, // the Four Horsemen's Marks (Naxxramas: their stacks make the tanks swap)
        61968,                      // Hodir's Flash Freeze (Ulduar: only a snowdrift saves you - its 9 sec stay)
        62166, 63981,               // Kologarn's Stone Grip (Ulduar: the arm grabs whom it chose)
        62275, 62439, 62862, 62929, // Iron Roots (Ulduar: Freya's and Elder Ironbranch's - whom the roots hold)
        62301,                      // Algalon's Cosmic Smash (Ulduar: where the asteroids fall)
        62374,                      // Flame Leviathan's Pursued (Ulduar: the vehicle it chases)
        63009, 66351,               // Mimiron's Proximity Mines (Ulduar: a mine you step on - no fuse)
        63276,                      // General Vezax's Mark of the Faceless (Ulduar)
        63342,                      // Kologarn's Focused Eyebeam (Ulduar: whom the eyebeams follow)
        63801,                      // Mimiron's Bomb Bot (Ulduar: it dies as it casts - a wind-up never landed)
        63802,                      // Sara's Brain Link (Ulduar: links two players)
        64122,                      // Algalon's Black Hole Explosion (Ulduar: a collapsing star dying)
        64396,                      // Auriaya's Guardian Swarm (Ulduar: summoned on its target)
        64443,                      // Algalon's Big Bang (Ulduar: only a black hole saves you - its 8 sec stay)
        64487,                      // Algalon's Ascend to the Heavens (Ulduar: the enrage)
        64626, 65333,               // Mimiron's Frost Bomb (Ulduar: the bomb sat there 10 sec - run 30 yards, not 2)
        66017, 68753, 68754, 68755, // the Faction Champions' Death Grip (Trial of the Crusader: a pull)
        66336, 67076, 67077, 67078, // the Mistress of Pain's Kiss (Trial of the Crusader: picks a caster)
        72091, 72095,               // Toravon's Frozen Orb (Vault of Archavon: whom the orbs come by)
        74638,                      // Halion's Meteor Strike targeting (Ruby Sanctum: its mark on the ground is the warning)
        // Icecrown Citadel (every difficulty's id: the telegraph sees the one cast)
        68981, 74270, 74271, 74272, // the Lich King's Remorseless Winter (it reaches only the ice shards' objects)
        69030,                      // the Val'kyr Shadowguard's target search (whom she carries off)
        69140,                      // Lord Marrowgar's Coldflame (whom the line runs at)
        69200,                      // the Lich King's Raging Spirit (pulls the spirit out of its target)
        69278, 71221,               // Festergut's Gas Spore (the carriers - their burst inoculates)
        69674, 71224, 73022, 73023, // Rotface's Mutated Infection (the infected spawns the oozes the fight is about)
        69712,                      // Sindragosa's Ice Tomb (whom the frost beacons mark)
        69845, 71053, 71054, 71055, // Sindragosa's Frost Bomb (the falling bomb is the warning; an ice tomb the cover)
        70117,                      // Sindragosa's Icy Grip (the pull before Blistering Cold)
        70873, 71941,               // Valithria's Dream and Nightmare Clouds (a buff players fly into)
        71264,                      // Lana'thel's Swarming Shadows (its target leads them away)
        71340,                      // Lana'thel's Pact of the Darkfallen (links those who must meet - cast in a loop)
        71357,                      // the Frostwarden Handler's Order Whelp (whom a whelp attacks)
        71510,                      // Lana'thel's Blood Mirror (the link's visual)
        71726, 71727, 71728, 71729, // Lana'thel's Vampiric Bite (makes the first vampire)
        72293,                      // Deathbringer Saurfang's Mark of the Fallen Champion (his Blood Power, spent)
        72350,                      // the Lich King's Fury of Frostmourne (the outro: Terenas raises everyone)
        72405,                      // Broken Frostmourne's knockback (the outro)
    };
    constexpr uint32 TUMBLE_LEAD = 400;             // ms before the hit a bot that can't run out in time tumbles: its
                                                    // aura (0.6 sec of nothing hurting it) covers the hit either side
    std::string const HUD_PREFIX = "NCTG";
    // the screen's own (the addon's incoming bar, the target's nameplate bar, the flashes): an attack starting at you
    // or from your target, one cut short, a heavy hit on you, your dodge / guard
    std::string const INCOMING_PREFIX = "NCTI";

    std::atomic<bool> s_enabled{ true }, s_autoAttacks{ true }, s_spells{ true }, s_record{ false }, s_ground{ true };
    std::atomic<uint32> s_meleePct{ 35 }, s_spellWindUp{ 1000 };
    std::atomic<uint32> s_swingPace{ 200 }, s_casterPace{ 150 };      // % - swings that much slower (and harder), casters faster
    std::atomic<bool> s_tumbleReport{ true };                              // tell the player how far a Tumble really took it
    std::atomic<bool> s_botDodge{ true }, s_botTankSwings{ false };       // bots step out (a tank of the swings at it too)
    std::atomic<bool> s_mob{ true };                // mob mentality (NikoCraft.Telegraphs.MobMentality)
    std::atomic<bool> s_walkOut{ true };                                   // circles last long enough to walk out of them
    std::atomic<bool> s_channels{ true };                                  // channels: dodgeable ticks, areas warned first
    std::atomic<uint32> s_rest{ 1000 };                                    // ms a creature rests after an attack lands
    std::atomic<bool> s_variety{ true };                                   // the swings' kinds, rhythm, openings and stagger
    std::atomic<bool> s_moves{ true };                                     // the moves by creature type

    struct Telegraph
    {
        Spell const* spell = nullptr;   // the cast it belongs to (only compared)
        uint32 spellId = 0;
        ObjectGuid target;              // a swing's target, a spell's explicit one
        uint32 mapId = 0, instanceId = 0;
        Shape shape = Shape::Circle;
        float x = 0.f, y = 0.f;         // a circle's center, a cone's apex
        float z = 0.f;                  // ... its height (the shape on the ground lies there)
        float radius = 0.f;             // a circle's radius, a cone's length
        float arc = 0.f;                // a cone's width
        float orientation = 0.f;        // where a cone points
        uint32 windUp = 0;
        uint64 endsAt = 0;              // game time, ms
        bool swing = false;
        uint8 variant = 0;              // a spell's shape by what it does (GO_GROUND_CONTROL / KNOCKBACK / ROOT; 0 plain red)
        bool resolved = false;          // a swing that came to its end
        bool primaryHit = false;        // a chain spell: its main target was hit (its arcs follow), as it lands
        // a volley (missiles at every enemy around) or an area too big to walk out of: a 2-yard circle where each target
        // stood as it began - it lands there, as a spell at you does (the boss pass); none: the shape above
        struct Spot
        {
            ObjectGuid unit;
            float x = 0.f, y = 0.f;
        };
        std::vector<Spot> spots;
        std::vector<ObjectGuid> grounds;    // ... their shapes on the ground (`ground` the first)
        WeaponAttackType attType = BASE_ATTACK;
        ObjectGuid ground;              // its shape on the ground (an object)
        uint32 groundLength = 0;        // ... its fill's animation length, and the wait before it starts (ms)
        uint32 groundWait = 0;
        uint8 kind = 0;                 // a swing's kind (NikoCraftTelegraph::SwingKind)
        bool interrupts = false;        // a swing that cuts short a cast it lands on (mob mentality: you're casting)
    };
    // a creature's rhythm: its last swing (a long gap: a new fight), its next Crushing Blow, the rest its last attack left
    // it (a spell then lands that much later), the self test's next kind (0xFF: none) (s_lock)
    struct Rhythm
    {
        uint64 lastSwing = 0, nextCrushing = 0, restUntil = 0;
        uint8 forced = 0xFF;
        uint64 moveSeen = 0, nextMove = 0;          // its move by creature type: last seen in a fight, due then
        uint64 deferredUntil = 0;                   // a cast of its put off until its rest ends (DeferCast) - one at a time
    };
    std::unordered_map<ObjectGuid, Rhythm> s_rhythm;
    thread_local uint32 t_damagePct = 100;                                 // a resolving swing's damage, % (its kind's)
    // the self test's watch on attacks at once (Record on; s_lock): each creature's last melee hit and last spell
    struct AttackWatch
    {
        uint64 swingAt = 0, spellAt = 0;
        uint32 spellId = 0;
    };
    std::unordered_map<ObjectGuid, AttackWatch> s_attackWatch;
    uint32 s_attacksSeen = 0, s_overlaps = 0, s_unwarned = 0;
    std::unordered_map<ObjectGuid, std::vector<std::string>> s_incomingSent;   // the self test: the screen's messages
    std::unordered_map<ObjectGuid, std::vector<NikoCraftTelegraph::Beat>> s_timeline;   // the self test: each creature's beats
    // the self test: a player's client's shapes (what it was told), and what it was told of each, when
    std::unordered_map<ObjectGuid, std::unordered_set<ObjectGuid>> s_clientShapes;
    // every player's: the shapes its client was told were gone lately - told again a moment later (a destroy lost or come
    // before its create leaves the shape on the screen for good) (s_lock)
    struct GoneShape
    {
        ObjectGuid shape;
        uint64 at = 0;
        bool resent = false;
    };
    std::unordered_map<ObjectGuid, std::vector<GoneShape>> s_recentlyGone;
    std::unordered_map<ObjectGuid, uint32> s_sweepTimer;          // a player's next look for shapes left on its screen (s_lock)
    // every shape on the ground: whose, when it came, when its landing's fade ends (0: it hasn't landed) - the safety net's
    // book (s_lock)
    struct ShapeLife
    {
        ObjectGuid owner;
        uint64 bornAt = 0, goneAt = 0;
        uint64 removedAt = 0;                       // taken off already (RemoveGround): off the map at the update's end
        ObjectGuid leader;                          // a piece: the shape's first piece (it goes with it)
    };
    std::unordered_map<ObjectGuid, std::vector<ObjectGuid>> s_pieces;   // a shape's first piece: its other pieces (s_lock)
    std::unordered_map<ObjectGuid, ShapeLife> s_shapes;
    std::vector<std::string> s_netCatches;          // what the net caught lately (s_lock)
    uint32 s_netTold = 0;                           // ... said in the log this minute (s_lock)
    uint64 s_netMinute = 0;
    constexpr uint32 SHAPE_CHECK = 100;             // ms between the checks of the shapes on a player's screen
    constexpr uint64 SHAPE_SETTLE = 300;            // a new shape's grace: its attack is still being written down
    constexpr uint64 SHAPE_FADE_SLACK = 150;        // a landed shape's fade (GroundGone) may come this late
    constexpr uint64 SHAPE_FORGET = 120000;         // a book entry this old goes (its shape went some other way)
    constexpr uint64 SHAPE_REMOVED_KEPT = 5000;     // ... and one taken off this long ago
    constexpr uint64 GONE_RESEND = 400, GONE_FORGET = 2000;     // ms after the destroy: told again, then forgotten
    std::vector<std::string> s_overlapTold;
    constexpr uint64 OVERLAP_SLACK = 150;           // the rest may come up this much short (timers tick with world updates)
    constexpr size_t OVERLAP_TOLD = 40;

    std::mutex s_lock;
    std::unordered_map<ObjectGuid, Telegraph> s_active;                     // a caster's telegraph (one cast at a time)
    // a creature's channel at a player: the spot its next tick aims at, its circle on the ground (s_beamLock)
    struct Beam
    {
        ObjectGuid target;
        uint32 spellId = 0;
        uint32 aimAhead = 0;            // ms before a tick its spot is taken
        uint64 until = 0;               // game time: past this a beam left behind is dropped
        bool aimed = false;
        float x = 0.f, y = 0.f;         // where the next tick lands
        ObjectGuid ground;
        uint64 judgedAt = 0;            // the last tick's moment, and whether it missed (the spell's other effects follow it)
        bool missed = false;
        uint32 hits = 0, misses = 0;    // the self test
        std::string why;                // ... and why each tick went as it did (a letter each: H hit, U not aimed yet,
                                        // O off its spot, E tumbling or feinting, G guarded)
    };
    std::mutex s_beamLock;
    std::unordered_map<ObjectGuid, Beam> s_beams;                           // by caster (one channel at a time)
    std::atomic<uint32> s_beaming{ 0 };
    std::unordered_map<ObjectGuid, NikoCraftTelegraph::Results> s_results;  // the self test's tally (while recording)
    std::unordered_map<ObjectGuid, uint32> s_hudTimer;                      // a player: ms to its next HUD message
    std::unordered_map<ObjectGuid, bool> s_hudShown;                        // ... and whether its HUD shows any
    thread_local int32 t_windUpFailed = -1;          // the last wind-up that couldn't start: why (a SpellCastResult)
    thread_local bool t_deferredCast = false;       // a cast put off by its rest, going now (not put off again)
    thread_local uint32 t_preparing = 0;            // the self test: the spell last being prepared (what cut a swing), and when
    thread_local uint64 t_preparingAt = 0;
    thread_local bool t_resolving = false;                                 // a wind-up's own swing going through
    std::mutex s_tumbleLock;
    std::string s_lastTumble;                                               // the self test: what the last Tumble did (s_tumbleLock)
    uint32 s_tumbles = 0;                                                   // ... how many so far (s_tumbleLock)
    // a player's lunge, watched until its client says where it came down - the distance it really went (the server can't
    // fly the lunge itself: the client does; three versions of Tumble passed the self test and did nothing in the game)
    struct TumbleWatch
    {
        float x = 0.f, y = 0.f, heading = 0.f;
        uint64 at = 0;
        float z = 0.f, across = 0.f, up = 0.f, seconds = 0.f, landing = 0.f;   // the lunge, for the log
        uint32 castFlags = 0, ackFlags = 0;     // the client's movement flags as it lunged, and as it took the push
    };
    std::unordered_map<ObjectGuid, TumbleWatch> s_watch;                    // (s_tumbleLock)
    std::unordered_map<ObjectGuid, uint64> s_rekey;                         // a player to root and free again, when (s_tumbleLock)
    std::atomic<uint32> s_watching{ 0 };
    std::string s_lastReport;                                               // (s_tumbleLock)

    // a bot stepping out of a telegraph: WarnBots orders it as the attack starts winding up, the bot's own update
    // (BotUpdate) carries it out - all on the bot's map (a creature's attack and the bots in it share one)
    struct BotDodge
    {
        Telegraph t;                    // the attack
        ObjectGuid caster;
        float x = 0.f, y = 0.f, z = 0.f;   // the way out
        float heading = 0.f;            // ... from where it stood (a Tumble's)
        uint64 reactAt = 0, until = 0;  // it moves then; it stays out until (the hit and a moment)
        uint64 tumbleAt = 0;            // ... it tumbles then, if it is still inside (0: no Tumble)
        uint8 step = 0;                 // 0 noticed, 1 tumbling, 2 running, 3 out
        uint8 tries = 0;                // runs started (stopped on the way by something: again)
        bool tumble = false;
    };
    std::mutex s_dodgeLock;
    std::unordered_map<ObjectGuid, BotDodge> s_botDodges;                   // (s_dodgeLock)
    std::unordered_map<ObjectGuid, uint64> s_botTumbleReady;                // a bot's Tumble ready again then (s_dodgeLock)
    std::atomic<uint32> s_botDodging{ 0 };                                  // orders out (none: nothing to look up)
    // Feint's timed dodge: a unit, its window's end (game time, ms) (s_tumbleLock)
    std::unordered_map<ObjectGuid, uint64> s_feint;
    constexpr uint32 FEINT_WINDOW = 1000;

    void NoteTumble(Unit const* unit, std::string const& what)
    {
        std::lock_guard<std::mutex> guard(s_tumbleLock);
        s_lastTumble = Acore::StringFormat("#{} (movement flags 0x{:X}, the map's in water {}) ", ++s_tumbles, unit->GetUnitMovementFlags(),
            unit->IsInWater()) + what;
    }

    uint64 Now()
    {
        return uint64(GameTime::GetGameTimeMS().count());
    }

    // a swing its pack held back (mob mentality), this tick: its AI resets the swing timer to a whole swing right after
    // (UnitAI::DoMeleeAttackIfReady) - the short wait is kept instead (a follow-up held for its moment came 2 sec late)
    thread_local Unit const* t_heldUnit = nullptr;
    thread_local uint64 t_heldTick = 0;

    // the fill's cue: the model's Custom animation `anim` (SMSG_GAMEOBJECT_CUSTOM_ANIM) - it grows the fill to the rim
    // over its length and flashes; started so that it reaches the rim on the hit
    class GroundCue : public BasicEvent
    {
    public:
        GroundCue(GameObject* shape, uint32 anim) : _shape(shape), _anim(anim) { }

        bool Execute(uint64 /*time*/, uint32 /*diff*/) override
        {
            {
                // hidden already (cut before its cue): its fill would show it again
                std::lock_guard<std::mutex> guard(s_lock);
                auto const life = s_shapes.find(_shape->GetGUID());
                if (life != s_shapes.end() && life->second.removedAt)
                    return true;
            }
            _shape->SendCustomAnim(_anim);
            return true;
        }

    private:
        GameObject* _shape;
        uint32 _anim;
    };

    // the fill animation for a wind-up: the longest length not over it ({set, its Custom index, length}); shorter than
    // all of them: the shortest (it ends a little after the hit)
    void GroundLength(uint32 windUp, uint32& set, uint32& anim, uint32& length)
    {
        set = 0;
        anim = 0;
        length = GROUND_SETS[0][0];
        for (uint32 s = 0; s < 3; ++s)
            for (uint32 k = 0; k < 4; ++k)
                if (GROUND_SETS[s][k] <= windUp && GROUND_SETS[s][k] >= length)
                {
                    set = s;
                    anim = k;
                    length = GROUND_SETS[s][k];
                }
    }

    // a telegraph's shape on the ground, under the enemy - one object, owned by the enemy (so the client takes it as a
    // new object and shows it at once - a creature fades in), sized and turned before anyone sees it: the area at once,
    // the fill growing to the rim in the model's own animation (smooth: the client draws it), the flash on the hit
    // the self test: one of a creature's beats (s_lock held)
    void AddBeat(ObjectGuid caster, char what, uint32 value, std::string note = {})
    {
        if (!s_record)
            return;
        std::vector<NikoCraftTelegraph::Beat>& line = s_timeline[caster];
        if (line.size() < 400)
            line.push_back({ Now(), what, value, std::move(note) });
    }

    bool Inside(Telegraph const& t, Unit const* unit);
    // a cast of its put off and about to go (DeferCast): no swing or move begins meanwhile
    bool CastWaiting(Unit const* unit)
    {
        uint64 const now = Now();
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_rhythm.find(unit->GetGUID());
        return it != s_rhythm.end() && it->second.deferredUntil && now < it->second.deferredUntil + 500;
    }
    void SendIncoming(Player* player, std::string const& body);
    // what kind of attack, for the screen: l a swing, h a Heavy Blow, c a Crushing Blow, f a Flurry, s a spell, y a spell
    // that roots, knocks back, interrupts or stuns
    char KindCode(Telegraph const& t)
    {
        if (t.swing)
            return t.kind == NikoCraftTelegraph::SWING_HEAVY ? 'h' : t.kind == NikoCraftTelegraph::SWING_CRUSHING ? 'c' :
                t.kind == NikoCraftTelegraph::SWING_FLURRY ? 'f' : 'l';
        return t.variant ? 'y' : 's';
    }

    // the floor under a shape: a plane fitted to the floor's height at points over the shape (it tilts with the slope),
    // raised to the highest of them - the shape is drawn with the depth test (walls hide it), so it must lie on the
    // floor, not in it (a flat shape sank into the cave's floor and couldn't be seen). `z` in: the floor at its middle;
    // out: the shape's height. `rot` in: its turn about the vertical; out: tilted with the floor a piece's square in
    // model space (x forward, -1..1): the grid's piece, or the whole (ground.py tile_rect)
    void PieceRect(uint32 /*piece*/, float (&rect)[4])
    {
        rect[0] = rect[1] = -1.f;                   // the whole square (the only piece there is)
        rect[2] = rect[3] = 1.f;
    }

    // a point of the model's square inside its shape (kind 0 a circle, 1 the 90-degree cone, 2 the 120-degree one)
    bool InShape(uint32 kind, float mx, float my)
    {
        float const r = std::sqrt(mx * mx + my * my);
        if (r > 1.05f)
            return false;
        if (kind == 0 || r < 0.05f)
            return true;
        float const half = (kind == 1 ? CONE_ARC : SWING_ARC) / 2.f;
        return std::fabs(std::atan2(my, mx)) <= half + 0.1f;
    }

    void FitPiece(Map* map, uint32 phase, float cx, float cy, float& z, float radius, float yaw, float const (&rect)[4], uint32 kind, G3D::Quat& rot)
    {
        float const base = z;
        float const cosY = std::cos(yaw), sinY = std::sin(yaw);
        // the floor at a point: the nearest floor under a little over the shape's (a model's floor - a cave's - or the
        // terrain); a hill higher than that: the terrain's height (no ceiling over terrain)
        auto const floorAt = [&](float x, float y) {
            float const h = map->GetHeight(phase, x, y, base + 2.5f, true, 8.f);
            if (h > INVALID_HEIGHT && std::fabs(h - base) <= 5.f)
                return h;
            float const g = map->GetGridHeight(x, y);
            return (g > INVALID_HEIGHT && g - base <= 6.f && g - base >= -5.f) ? g : INVALID_HEIGHT;
        };
        std::vector<std::array<float, 3>> pts, all;     // dx, dy, the floor's height there above the middle's
        auto const sample = [&](float mx, float my) {
            float const dx = (mx * cosY - my * sinY) * radius, dy = (mx * sinY + my * cosY) * radius;
            float const h = floorAt(cx + dx, cy + dy);
            if (h <= INVALID_HEIGHT)
                return;
            all.push_back({ dx, dy, h - base });
            if (InShape(kind, mx, my))
                pts.push_back({ dx, dy, h - base });
        };
        bool const whole = rect[0] <= -1.f && rect[2] >= 1.f;
        uint32 cut = 0;
        if (whole)
        {
            // the whole shape: the floor followed out from its middle along rays over the shape (a cone's arc only), each
            // step's floor looked for just over the last one's - up a ramp as a creature walks it, under a cave's ceiling
            // (a cone sank into a slope rising across it - the floor was looked for only up to 2.5 yd over the creature's
            // feet, and the rising side was left out as rocks). A rise steeper than a wall's ends the ray (a wall, a
            // rock: it hides what is behind it), and so does a drop (the shape hangs over it)
            pts.push_back({ 0.f, 0.f, 0.f });
            float const half = kind == 0 ? PI : (kind == 1 ? CONE_ARC : SWING_ARC) / 2.f;
            int const rays = kind == 0 ? 24 : 15;
            int const steps = std::clamp(int(std::ceil(radius / FIT_STEP)), 2, 20);
            float const stepLen = radius / float(steps);
            for (int j = 0; j < rays; ++j)
            {
                float const ang = yaw + (kind == 0 ? 2.f * PI * float(j) / float(rays) : -half + 2.f * half * float(j) / float(rays - 1));
                float const ca = std::cos(ang), sa = std::sin(ang);
                float prev = base;
                for (int i = 1; i <= steps; ++i)
                {
                    float const d = stepLen * float(i);
                    float const h = map->GetHeight(phase, cx + d * ca, cy + d * sa, prev + FIT_CLIMB, true, FIT_CLIMB + 4.f);
                    if (h <= INVALID_HEIGHT || h - prev > FIT_WALL * stepLen + 0.2f || prev - h > FIT_WALL * stepLen + 1.f)
                    {
                        ++cut;
                        break;
                    }
                    pts.push_back({ d * ca, d * sa, h - base });
                    prev = h;
                }
            }
        }
        else
            for (int i = 0; i <= 4; ++i)
                for (int j = 0; j <= 4; ++j)
                    sample(rect[0] + (rect[2] - rect[0]) * float(i) / 4.f, rect[1] + (rect[3] - rect[1]) * float(j) / 4.f);
        if (pts.size() < 3 && all.size() >= 3)
            pts = all;
        // dz = a + b dx + c dy, least squares (weighted); pieces: twice, the second time without the points far over the
        // first plane (a rock, a wall in the shape: they hide what is behind them, as they should, and lift nothing)
        double a = 0, b = 0, c = 0;
        std::vector<double> weights;
        double const maxSlope = whole ? FIT_MAX_SLOPE : 0.7;
        auto const fit = [&](std::vector<std::array<float, 3>> const& use) {
            double sn = 0, sx = 0, sy = 0, sxx = 0, sxy = 0, syy = 0, sz = 0, sxz = 0, syz = 0;
            for (size_t i = 0; i < use.size(); ++i)
            {
                auto const& p = use[i];
                double const w = i < weights.size() ? weights[i] : 1.0;
                sn += w; sx += w * p[0]; sy += w * p[1]; sxx += w * p[0] * p[0]; sxy += w * p[0] * p[1]; syy += w * p[1] * p[1];
                sz += w * p[2]; sxz += w * p[0] * p[2]; syz += w * p[1] * p[2];
            }
            a = sn > 0 ? sz / sn : 0;
            b = c = 0;
            double const det = sn * (sxx * syy - sxy * sxy) - sx * (sx * syy - sxy * sy) + sy * (sx * sxy - sxx * sy);
            if (use.size() >= 4 && std::fabs(det) > 1e-6)
            {
                a = (sz * (sxx * syy - sxy * sxy) - sx * (sxz * syy - sxy * syz) + sy * (sxz * sxy - sxx * syz)) / det;
                b = (sn * (sxz * syy - sxy * syz) - sz * (sx * syy - sxy * sy) + sy * (sx * syz - sxz * sy)) / det;
                c = (sn * (sxx * syz - sxz * sxy) - sx * (sx * syz - sxz * sy) + sz * (sx * sxy - sxx * sy)) / det;
            }
            double const slope = std::sqrt(b * b + c * c);
            if (slope > maxSlope)                       // steeper: a wall or a ledge in it - tilted only that far
            {
                b *= maxSlope / slope;
                c *= maxSlope / slope;
                a = sn > 0 ? (sz - b * sx - c * sy) / sn : 0;
            }
        };
        std::vector<std::array<float, 3>> floor;
        double liftMax = FIT_ROCK;
        if (whole)
        {
            // leaning to the floor's high points (the plane is lifted over the highest anyway - the less it then floats
            // over the low ones the better): points over the plane weigh 0.9, under it 0.1, a few rounds
            fit(pts);
            for (int round = 0; round < 8; ++round)
            {
                weights.resize(pts.size());
                for (size_t i = 0; i < pts.size(); ++i)
                    weights[i] = pts[i][2] - (a + b * pts[i][0] + c * pts[i][1]) > 0 ? FIT_UPPER : 1.0 - FIT_UPPER;
                fit(pts);
            }
            floor = pts;
            liftMax = FIT_LIFT_MAX;
        }
        else
        {
            fit(pts);
            for (auto const& p : pts)
                if (p[2] - (a + b * p[0] + c * p[1]) <= FIT_ROCK)
                    floor.push_back(p);
            if (floor.size() >= 3 && floor.size() < pts.size())
                fit(floor);
            else
                floor = pts;
        }
        double over = 0;                                // how far over the plane the floor stands: raised over it
        float rise = 0.f;
        std::vector<double> above;
        for (auto const& p : floor)
        {
            above.push_back(p[2] - (a + b * p[0] + c * p[1]));
            rise = std::max(rise, p[2]);
        }
        if (!above.empty())
        {
            std::sort(above.begin(), above.end());
            // a whole shape: over most of the floor, the highest bumps through it; a piece: over all of it
            size_t const at = whole ? std::min(above.size() - 1, size_t(double(above.size() - 1) * FIT_COVER + 0.5)) : above.size() - 1;
            over = above[at];
        }
        double const lift = std::clamp(over, 0.0, liftMax);
        z = base + float(a + lift) + GROUND_LIFT;
        uint32 sunk = 0;                                // floor points still over the shape (where it sinks in)
        for (auto const& p : floor)
            if (p[2] - (a + b * p[0] + c * p[1]) > lift + GROUND_LIFT)
                ++sunk;
        t_lastFit = { float(over), float(lift), float(std::sqrt(b * b + c * c)), rise, uint32(pts.size()), sunk, cut };
        // tilted: the model's up turned to the plane's normal, after its turn about the vertical
        G3D::Vector3 const up = G3D::Vector3(float(-b), float(-c), 1.f).direction();
        G3D::Vector3 const axis(-up.y, up.x, 0.f);
        float const sinHalf = std::sin(std::acos(std::clamp(up.z, -1.f, 1.f)) / 2.f);
        if (axis.length() > 1e-4f)
        {
            G3D::Vector3 const ax = axis.direction();
            G3D::Quat const tilt(ax.x * sinHalf, ax.y * sinHalf, 0.f, std::cos(std::acos(std::clamp(up.z, -1.f, 1.f)) / 2.f));
            rot = tilt * rot;
        }
    }

    // the yaw turn, then tilted with the plane dz = b dx + c dy (the model's up turned to the plane's normal)
    G3D::Quat Tilted(float yaw, double b, double c)
    {
        G3D::Quat rot(0.f, 0.f, std::sin(yaw / 2.f), std::cos(yaw / 2.f));
        G3D::Vector3 const up = G3D::Vector3(float(-b), float(-c), 1.f).direction();
        G3D::Vector3 const axis(-up.y, up.x, 0.f);
        if (axis.length() > 1e-4f)
        {
            float const angle = std::acos(std::clamp(up.z, -1.f, 1.f));
            G3D::Vector3 const ax = axis.direction();
            G3D::Quat const tilt(ax.x * std::sin(angle / 2.f), ax.y * std::sin(angle / 2.f), 0.f, std::cos(angle / 2.f));
            rot = tilt * rot;
        }
        return rot;
    }

    G3D::Vector3 Rotated(G3D::Quat const& q, G3D::Vector3 const& v)
    {
        G3D::Vector3 const u(q.x, q.y, q.z);
        G3D::Vector3 const t = u.cross(v) * 2.f;
        return v + t * q.w + u.cross(t);
    }

    struct Tile { uint32 piece; float x, y, z; G3D::Quat rot; float scale; };

    // a shape laid on the floor in tiles: the floor found at the corners of the 6x6 grid over the shape's square, out
    // from its middle corner to corner (each one looked for just over its neighbour's - up a ramp, under a cave's
    // ceiling; a wall-steep rise, a drop or no floor: level with the neighbour - a wall hides that part, the shape hangs
    // over a drop), and at each tile's middle. Each tile is the plane through its four corners and middle, a hair over
    // the highest - neighbours share corners, so their edges meet and the shape bends with the floor. Tilted about its
    // own middle (about the shape's middle, far tiles slid off). A tile's object stands where the shape's middle would
    // be for that tile (its model is drawn from there)
    std::vector<Tile> Drape(Map* map, uint32 phase, float cx, float cy, float base, float radius, float yaw, uint32 kind)
    {
        constexpr int N = int(TILE_GRID);
        float const cosY = std::cos(yaw), sinY = std::sin(yaw);
        float const cell = 2.f * radius / float(N);
        float const step = 2.f / float(N);                          // a tile in model space
        auto const worldX = [&](float mx, float my) { return cx + (mx * cosY - my * sinY) * radius; };
        auto const worldY = [&](float mx, float my) { return cy + (mx * sinY + my * cosY) * radius; };
        uint32 walls = 0, points = 0;
        // the floor at a point, `dist` yd from where `ref` was found: a rise steeper than FIT_WALL over that distance is a
        // wall, a drop of more than that and a yard a drop - level with `ref` there (scaled with the distance: with one
        // threshold for all, two quarter-tile corners 0.4 yd apart could rise 1.9 yd - a tile can't tilt so far, and its
        // neighbours were drawn up to 1.6 yd from it - the client test, 2026-11-29)
        auto const floorFrom = [&](float x, float y, float ref, float dist) {
            ++points;
            float const f = map->GetHeight(phase, x, y, ref + FIT_CLIMB, true, FIT_CLIMB + 4.f);
            if (f <= INVALID_HEIGHT || f - ref > FIT_WALL * dist + FIT_WALL_SLACK || ref - f > FIT_WALL * dist + FIT_DROP_SLACK)
            {
                ++walls;
                return ref;
            }
            return f;
        };
        // the tiles holding any of the shape, and their corners
        bool need[N][N] = {};
        bool used[N + 1][N + 1] = {};
        for (int i = 0; i < N; ++i)
            for (int j = 0; j < N; ++j)
            {
                float const x0 = -1.f + float(i) * step, y0 = -1.f + float(j) * step;
                for (int a = 0; a <= 4 && !need[i][j]; ++a)
                    for (int b = 0; b <= 4 && !need[i][j]; ++b)
                        need[i][j] = InShape(kind, x0 + step * float(a) / 4.f, y0 + step * float(b) / 4.f);
                if (need[i][j])
                    used[i][j] = used[i + 1][j] = used[i][j + 1] = used[i + 1][j + 1] = true;
            }
        // the corners' floor, out from the middle corner
        float h[N + 1][N + 1];
        bool known[N + 1][N + 1] = {};
        std::vector<std::pair<int, int>> queue;
        queue.emplace_back(N / 2, N / 2);
        h[N / 2][N / 2] = base;
        known[N / 2][N / 2] = true;
        used[N / 2][N / 2] = true;
        for (size_t q = 0; q < queue.size(); ++q)
        {
            auto const [i, j] = queue[q];
            int const next[4][2] = { { i + 1, j }, { i - 1, j }, { i, j + 1 }, { i, j - 1 } };
            for (auto const& n : next)
            {
                int const a = n[0], b = n[1];
                if (a < 0 || b < 0 || a > N || b > N || !used[a][b] || known[a][b])
                    continue;
                float const mx = -1.f + float(a) * step, my = -1.f + float(b) * step;
                h[a][b] = floorFrom(worldX(mx, my), worldY(mx, my), h[i][j], cell);
                known[a][b] = true;
                queue.emplace_back(a, b);
            }
        }
        std::vector<Tile> tiles;
        float steepest = 0.f, floatSum = 0.f, floatMax = 0.f;
        uint32 floatCount = 0;
        // the plane z = a + b u + c v through points (u, v, z), least squares, its slope capped
        auto const planeFit = [](std::vector<std::array<float, 3>> const& use, double& a, double& b, double& c) {
            double sn = 0, su = 0, sv = 0, suu = 0, suv = 0, svv = 0, sz = 0, suz = 0, svz = 0;
            for (auto const& p : use)
            {
                sn += 1; su += p[0]; sv += p[1]; suu += p[0] * p[0]; suv += p[0] * p[1]; svv += p[1] * p[1];
                sz += p[2]; suz += p[0] * p[2]; svz += p[1] * p[2];
            }
            a = sn > 0 ? sz / sn : 0;
            b = c = 0;
            double const det = sn * (suu * svv - suv * suv) - su * (su * svv - suv * sv) + sv * (su * suv - suu * sv);
            if (std::fabs(det) > 1e-9)
            {
                a = (sz * (suu * svv - suv * suv) - su * (suz * svv - suv * svz) + sv * (suz * suv - suu * svz)) / det;
                b = (sn * (suz * svv - suv * svz) - sz * (su * svv - suv * sv) + sv * (su * svz - suz * sv)) / det;
                c = (sn * (suu * svz - suz * suv) - su * (su * svz - suz * sv) + sz * (su * suv - suu * sv)) / det;
            }
            double const slope = std::sqrt(b * b + c * c);
            if (slope > FIT_MAX_SLOPE)
            {
                b *= FIT_MAX_SLOPE / slope;
                c *= FIT_MAX_SLOPE / slope;
                a = sn > 0 ? (sz - b * su - c * sv) / sn : 0;
            }
        };
        // the tiles are laid as a tree: a whole tile, or its four halves, each of those whole or its four quarters - on a
        // corner grid four times as fine (FN = 4N), a tile's corner (fi, fj) and its size `span` (4 whole, 2 half, 1
        // quarter) in its cells (on a steep bank the tiles kinked; at a ledge's edge the rim jogged - one flat tile can't
        // bend at a fold, its edges no longer meet its neighbours')
        constexpr int FN = 4 * N;
        float const fstep = step / 4.f;
        float fh[FN + 1][FN + 1];
        bool fknown[FN + 1][FN + 1] = {};
        for (int i = 0; i <= N; ++i)
            for (int j = 0; j <= N; ++j)
            {
                fh[4 * i][4 * j] = known[i][j] ? h[i][j] : base;
                fknown[4 * i][4 * j] = true;
            }
        // a fine corner's floor, looked for just over `ref`
        auto const fineFloor = [&](int fi, int fj, float ref, float dist) {
            if (fknown[fi][fj])
                return;
            float const mx = -1.f + float(fi) * fstep, my = -1.f + float(fj) * fstep;
            fh[fi][fj] = floorFrom(worldX(mx, my), worldY(mx, my), ref, dist);
            fknown[fi][fj] = true;
        };
        struct TileFit
        {
            int fi, fj, span;
            uint32 piece;
            float ccx, ccy, mxc, myc;
            std::vector<std::array<float, 3>> pts;
            double need, slope, bend;
        };
        // a tile: its points - a TILE_SUB x TILE_SUB grid over it (its corners from fh; the floor's bulges between its
        // corners poked through it), as world offsets from its middle - the plane through them, and how far that must
        // rise to clear them all
        auto const fitTile = [&](int fi, int fj, int span, uint32 piece) {
            TileFit f;
            f.fi = fi;
            f.fj = fj;
            f.span = span;
            f.piece = piece;
            f.mxc = -1.f + (float(fi) + float(span) / 2.f) * fstep;
            f.myc = -1.f + (float(fj) + float(span) / 2.f) * fstep;
            f.ccx = worldX(f.mxc, f.myc);
            f.ccy = worldY(f.mxc, f.myc);
            float corner[2][2];
            for (int a = 0; a <= 1; ++a)
                for (int b = 0; b <= 1; ++b)
                    corner[a][b] = fh[fi + a * span][fj + b * span];
            for (int a = 0; a < TILE_SUB; ++a)
                for (int b = 0; b < TILE_SUB; ++b)
                {
                    float const fa = float(a) / float(TILE_SUB - 1), fb = float(b) / float(TILE_SUB - 1);
                    float const mx = -1.f + (float(fi) + fa * float(span)) * fstep, my = -1.f + (float(fj) + fb * float(span)) * fstep;
                    float const ref = corner[0][0] * (1 - fa) * (1 - fb) + corner[1][0] * fa * (1 - fb) + corner[0][1] * (1 - fa) * fb +
                        corner[1][1] * fa * fb;
                    bool const isCorner = (a == 0 || a == TILE_SUB - 1) && (b == 0 || b == TILE_SUB - 1);
                    float const hz = isCorner ? ref : floorFrom(worldX(mx, my), worldY(mx, my), ref, float(span) * fstep * radius * 0.71f);
                    f.pts.push_back({ worldX(mx, my) - f.ccx, worldY(mx, my) - f.ccy, hz });
                }
            double pa, pb, pc;
            planeFit(f.pts, pa, pb, pc);
            f.slope = std::sqrt(pb * pb + pc * pc);
            f.bend = 0;                                 // how far its floor bends off a plane (the split's measure)
            for (auto const& q : f.pts)
                f.bend = std::max(f.bend, double(q[2]) - (pa + pb * q[0] + pc * q[1]));
            // its need: how far its floor rises over the plane through its own corners - its corners are lifted by it
            // (shared: so is every tile there), never the tile alone past them (a tile raised on its own broke the joins)
            std::vector<std::array<float, 3>> cs;
            int const last = TILE_SUB - 1;
            for (int a = 0; a <= 1; ++a)
                for (int b = 0; b <= 1; ++b)
                    cs.push_back(f.pts[size_t((a ? last : 0) * TILE_SUB + (b ? last : 0))]);
            planeFit(cs, pa, pb, pc);
            f.need = 0;
            for (auto const& q : f.pts)
                f.need = std::max(f.need, double(q[2]) - (pa + pb * q[0] + pc * q[1]));
            f.need = std::min(f.need, TILE_BUMP_MAX);
            return f;
        };
        // a tile's child pieces: a whole tile's halves, a half's quarters
        auto const childPiece = [&](uint32 piece, int a, int b) -> uint32 {
            if (piece < TILES)
                return TILES + piece * 4 + uint32(a * 2 + b);
            return TILES * 5 + (piece - TILES) * 4 + uint32(a * 2 + b);
        };
        std::vector<TileFit> leaves;
        for (int i = 0; i < N; ++i)
            for (int j = 0; j < N; ++j)
                if (need[i][j])
                    leaves.push_back(fitTile(4 * i, 4 * j, 4, uint32(i * N + j)));
        // split: a whole tile steeper than TILE_SPLIT_SLOPE or bending more than TILE_SPLIT_BEND off its plane; a half
        // steeper than twice that or bending more than half as much
        for (int level = 0; level < 2; ++level)
        {
            std::vector<TileFit> next;
            for (TileFit& f : leaves)
            {
                int const span = f.span;
                bool const steep = level == 0 ? (f.slope > TILE_SPLIT_SLOPE || f.bend > TILE_SPLIT_BEND) :
                    (f.slope > 2.0 * TILE_SPLIT_SLOPE || f.bend > TILE_SPLIT_BEND / 2.0);
                if (span != (level == 0 ? 4 : 2) || !steep)
                {
                    next.push_back(std::move(f));
                    continue;
                }
                int const hs = span / 2;
                float const c00 = fh[f.fi][f.fj], c10 = fh[f.fi + span][f.fj], c01 = fh[f.fi][f.fj + span], c11 = fh[f.fi + span][f.fj + span];
                float const halfLen = float(hs) * fstep * radius;
                fineFloor(f.fi + hs, f.fj, (c00 + c10) / 2.f, halfLen);
                fineFloor(f.fi + hs, f.fj + span, (c01 + c11) / 2.f, halfLen);
                fineFloor(f.fi, f.fj + hs, (c00 + c01) / 2.f, halfLen);
                fineFloor(f.fi + span, f.fj + hs, (c10 + c11) / 2.f, halfLen);
                fineFloor(f.fi + hs, f.fj + hs, (c00 + c10 + c01 + c11) / 4.f, halfLen * 1.41f);
                for (int a = 0; a <= 1; ++a)
                    for (int b = 0; b <= 1; ++b)
                    {
                        // a child holding none of the shape: left out
                        float const x0 = -1.f + float(f.fi + a * hs) * fstep, y0 = -1.f + float(f.fj + b * hs) * fstep, w = float(hs) * fstep;
                        bool any = false;
                        for (int u = 0; u <= 4 && !any; ++u)
                            for (int v = 0; v <= 4 && !any; ++v)
                                any = InShape(kind, x0 + w * float(u) / 4.f, y0 + w * float(v) / 4.f);
                        if (any)
                            next.push_back(fitTile(f.fi + a * hs, f.fj + b * hs, hs, childPiece(f.piece, a, b)));
                    }
            }
            leaves = std::move(next);
        }
        // no cracks: a corner of a smaller tile that lies on a bigger tile's edge stays on that edge (its floor height
        // and, below, its lift halfway along it) - so the two meet. Bigger tiles first (their own corners may lie on a
        // still bigger one's edge)
        bool corner[FN + 1][FN + 1] = {};
        for (TileFit const& f : leaves)
            for (int a = 0; a <= 1; ++a)
                for (int b = 0; b <= 1; ++b)
                    corner[f.fi + a * f.span][f.fj + b * f.span] = true;
        struct OnEdge { int vi, vj, ai, aj, bi, bj; float t; };
        std::vector<OnEdge> onEdges;
        std::vector<size_t> order(leaves.size());
        for (size_t k = 0; k < order.size(); ++k)
            order[k] = k;
        std::stable_sort(order.begin(), order.end(), [&](size_t x, size_t y) { return leaves[x].span > leaves[y].span; });
        for (size_t k : order)
        {
            TileFit const& f = leaves[k];
            int const fi = f.fi, fj = f.fj, sp = f.span;
            int const edges[4][4] = { { fi, fj, fi + sp, fj }, { fi, fj + sp, fi + sp, fj + sp }, { fi, fj, fi, fj + sp }, { fi + sp, fj, fi + sp, fj + sp } };
            for (auto const& e : edges)
                for (int s2 = 1; s2 < sp; ++s2)
                {
                    float const t = float(s2) / float(sp);
                    int const vi = e[0] + (e[2] - e[0]) * s2 / sp, vj = e[1] + (e[3] - e[1]) * s2 / sp;
                    if (!corner[vi][vj])
                        continue;
                    fh[vi][vj] = fh[e[0]][e[1]] * (1.f - t) + fh[e[2]][e[3]] * t;
                    fknown[vi][vj] = true;
                    onEdges.push_back({ vi, vj, e[0], e[1], e[2], e[3], t });
                }
        }
        for (TileFit& f : leaves)
            f = fitTile(f.fi, f.fj, f.span, f.piece);           // (their corners where they now are)
        // every corner lifted by the most any tile at it needs - tiles that meet there share the height, so their
        // edges stay level with each other; a corner on a bigger tile's edge: that edge's ends raised to it first
        // (smaller tiles first), then it is set halfway along the edge again (bigger first)
        double lift[FN + 1][FN + 1] = {};
        for (TileFit const& f : leaves)
            for (int a = 0; a <= 1; ++a)
                for (int b = 0; b <= 1; ++b)
                    lift[f.fi + a * f.span][f.fj + b * f.span] = std::max(lift[f.fi + a * f.span][f.fj + b * f.span], f.need);
        for (auto it = onEdges.rbegin(); it != onEdges.rend(); ++it)
        {
            lift[it->ai][it->aj] = std::max(lift[it->ai][it->aj], lift[it->vi][it->vj]);
            lift[it->bi][it->bj] = std::max(lift[it->bi][it->bj], lift[it->vi][it->vj]);
        }
        for (OnEdge const& e : onEdges)
            lift[e.vi][e.vj] = lift[e.ai][e.aj] * (1.0 - e.t) + lift[e.bi][e.bj] * e.t;
        // what the client draws at each corner (the test's measure): the box around every tile's drawn corner there
        float boxLo[FN + 1][FN + 1][3], boxHi[FN + 1][FN + 1][3];
        bool boxed[FN + 1][FN + 1] = {};
        auto const drawnAt = [&](int vi, int vj, G3D::Vector3 const& w) {
            if (!boxed[vi][vj])
            {
                for (int k = 0; k < 3; ++k)
                    boxLo[vi][vj][k] = boxHi[vi][vj][k] = w[k];
                boxed[vi][vj] = true;
                return;
            }
            for (int k = 0; k < 3; ++k)
            {
                boxLo[vi][vj][k] = std::min(boxLo[vi][vj][k], w[k]);
                boxHi[vi][vj][k] = std::max(boxHi[vi][vj][k], w[k]);
            }
        };
        float sinkMax = 0.f;
        for (TileFit const& f : leaves)
        {
            // the tile: the plane through its four lifted corners - and a little higher where its own floor still rises
            // over that (its middle)
            std::vector<std::array<float, 3>> corners;
            int const last = TILE_SUB - 1;
            for (int a = 0; a <= 1; ++a)
                for (int b = 0; b <= 1; ++b)
                {
                    auto const& q = f.pts[size_t((a ? last : 0) * TILE_SUB + (b ? last : 0))];
                    corners.push_back({ q[0], q[1], q[2] + float(lift[f.fi + a * f.span][f.fj + b * f.span]) });
                }
            double a, b, c;
            planeFit(corners, a, b, c);
            float const top = float(a) + TILE_LIFT;                     // the tile's height at its middle
            for (auto const& p : f.pts)
            {
                float const gap = top + float(b * p[0] + c * p[1]) - p[2];
                floatSum += gap;
                floatMax = std::max(floatMax, gap);
                sinkMax = std::max(sinkMax, -gap);
                ++floatCount;
            }
            double const tilt = std::min(std::sqrt(b * b + c * c), FIT_MAX_SLOPE);
            steepest = std::max(steepest, float(tilt));
            G3D::Quat const rot = Tilted(yaw, b, c);
            // a tilted tile is foreshortened along its slope (its picture shrinks toward its middle by the slope's
            // cosine): neighbours drew the same ring apart - a second line (the client test, 2026-11-29). Grown by the
            // square root of that: half the offset along the slope, half across it (a tile only scales evenly)
            float const scale = radius * float(std::pow(1.0 + tilt * tilt, 0.25));
            // where the shape's middle stands for this tile: its middle (in the model, at mxc, myc times the scale)
            // lands on the tile's middle
            G3D::Vector3 const origin = G3D::Vector3(f.ccx, f.ccy, top) - Rotated(rot, G3D::Vector3(f.mxc * scale, f.myc * scale, 0.f));
            tiles.push_back({ f.piece, origin.x, origin.y, origin.z, rot, scale });
            // its drawn corners, and the points along its edges where smaller tiles' corners are
            G3D::Vector3 drawn[2][2];
            for (int u = 0; u <= 1; ++u)
                for (int v = 0; v <= 1; ++v)
                {
                    float const mx = -1.f + float(f.fi + u * f.span) * fstep, my = -1.f + float(f.fj + v * f.span) * fstep;
                    drawn[u][v] = origin + Rotated(rot, G3D::Vector3(mx * scale, my * scale, 0.f));
                    drawnAt(f.fi + u * f.span, f.fj + v * f.span, drawn[u][v]);
                }
            for (int s2 = 1; s2 < f.span; ++s2)
            {
                float const t = float(s2) / float(f.span);
                int const sp = f.span;
                if (corner[f.fi + s2][f.fj]) drawnAt(f.fi + s2, f.fj, drawn[0][0] * (1.f - t) + drawn[1][0] * t);
                if (corner[f.fi + s2][f.fj + sp]) drawnAt(f.fi + s2, f.fj + sp, drawn[0][1] * (1.f - t) + drawn[1][1] * t);
                if (corner[f.fi][f.fj + s2]) drawnAt(f.fi, f.fj + s2, drawn[0][0] * (1.f - t) + drawn[0][1] * t);
                if (corner[f.fi + sp][f.fj + s2]) drawnAt(f.fi + sp, f.fj + s2, drawn[1][0] * (1.f - t) + drawn[1][1] * t);
            }
        }
        float gapMax = 0.f;
        uint32 gapsOver = 0;
        for (int vi = 0; vi <= FN; ++vi)
            for (int vj = 0; vj <= FN; ++vj)
                if (boxed[vi][vj])
                {
                    float const dx = boxHi[vi][vj][0] - boxLo[vi][vj][0], dy = boxHi[vi][vj][1] - boxLo[vi][vj][1], dz = boxHi[vi][vj][2] - boxLo[vi][vj][2];
                    float const g = std::sqrt(dx * dx + dy * dy + dz * dz);
                    gapMax = std::max(gapMax, g);
                    gapsOver += g > 0.1f ? 1 : 0;
                }
        uint32 halves = 0, quarters = 0;
        for (TileFit const& f : leaves)
        {
            halves += f.span == 2 ? 1 : 0;
            quarters += f.span == 1 ? 1 : 0;
        }
        t_lastGaps = { gapMax, gapsOver, sinkMax, halves, quarters };
        t_lastFit = FitReport();
        t_lastFit.points = points;
        t_lastFit.cut = walls;
        t_lastFit.slope = steepest;
        t_lastFit.tiles = uint32(tiles.size());
        t_lastFit.floatMean = floatCount ? floatSum / float(floatCount) : 0.f;
        t_lastFit.floatMax = floatMax;
        return tiles;
    }

    void ShowGround(Unit* caster, Telegraph& t)
    {
        if (!s_ground || !caster->IsInWorld() || t.radius <= 0.f)
            return;
        Map* map = caster->GetMap();
        // seen by a player near it - and the nearest says whose side it is on: a creature friendly to that player (a
        // guard, an escort) shows its attacks green
        Player const* nearest = nullptr;
        float nearestDist = GROUND_SEEN;
        for (MapReference const& ref : map->GetPlayers())
            if (Player const* player = ref.GetSource())
                if (player->IsInWorld())
                {
                    float const d = player->GetExactDist2d(t.x, t.y);
                    if (d <= nearestDist)
                    {
                        nearest = player;
                        nearestDist = d;
                    }
                }
        if (!nearest)
            return;
        uint32 tint = t.variant;
        if (caster->IsFriendlyTo(nearest))
            tint = GO_GROUND_FRIENDLY;
        else if (t.swing)
            tint = t.kind == NikoCraftTelegraph::SWING_CRUSHING ? GO_GROUND_UNBLOCKABLE : t.kind == NikoCraftTelegraph::SWING_HEAVY ?
                GO_GROUND_HEAVY : t.kind == NikoCraftTelegraph::SWING_FLURRY ? GO_GROUND_FLURRY : 0;
        uint32 const kind = t.shape == Shape::Circle ? 0 : (t.arc > (CONE_ARC + SWING_ARC) / 2.f ? 2 : 1);
        float z = t.z;
        float const floor = map->GetHeight(caster->GetPhaseMask(), t.x, t.y, z + 2.f, true, 6.f);
        if (floor > INVALID_HEIGHT)
            z = floor;
        uint32 set = 0, anim = 0, length = 0;
        GroundLength(t.windUp, set, anim, length);
        uint32 const wait = t.windUp > length ? t.windUp - length : 0;
        float const yaw = t.shape == Shape::Cone ? t.orientation : 0.f;
        // one piece of a shape (the whole, or a tile), where it goes; the first is the shape's (its guid the telegraph's)
        auto const placePiece = [&](float x, float y, float height, G3D::Quat const& rot, float radius, uint32 piece, ObjectGuid leader) -> ObjectGuid {
            uint32 const entry = piece == TILE_WHOLE ? GO_GROUND_FIRST + tint + kind * 3 + set :
                GO_TILE_FIRST + ((tint / 10 * 3 + kind) * 3 + set) * TILE_PIECES + piece;
            GameObject* shape = new GameObject();
            if (!shape->Create(map->GenerateLowGuid<HighGuid::GameObject>(), entry, map, caster->GetPhaseMask(),
                x, y, height, yaw, rot, 100, GO_STATE_READY))
            {
                delete shape;
                return ObjectGuid::Empty;
            }
            // its tilt: GameObject::Create keeps only the facing (an old core workaround for spawns without rotation data -
            // no shape was ever tilted on the client: the client test, 2026-11-29)
            shape->SetLocalRotation(rot);
            shape->SetObjectScale(radius);
            if (s_record && leader.IsEmpty())
            {
                std::lock_guard<std::mutex> guard(s_lock);
                AddBeat(caster->GetGUID(), 'G', entry);
            }
            shape->SetRespawnTime(int32((t.windUp + GROUND_LINGER) / 1000 + 1));   // seconds: a forgotten one goes by itself
            shape->SetSpawnedByDefault(false);
            caster->AddGameObject(shape);
            if (!map->AddToMap(shape))
            {
                caster->RemoveGameObject(shape, false);
                delete shape;
                return ObjectGuid::Empty;
            }
            {
                std::lock_guard<std::mutex> guard(s_lock);
                uint64 const now = Now();
                for (auto it = s_shapes.begin(); it != s_shapes.end();)
                {
                    if ((it->second.removedAt && now > it->second.removedAt + SHAPE_REMOVED_KEPT) || now > it->second.bornAt + SHAPE_FORGET)
                        it = s_shapes.erase(it);
                    else
                        ++it;
                }
                s_shapes[shape->GetGUID()] = { caster->GetGUID(), now, 0, 0, leader };
            }
            if (wait == 0)
                shape->SendCustomAnim(anim);
            else
                shape->m_Events.AddEvent(new GroundCue(shape, anim), shape->m_Events.CalculateTime(wait));
            return shape->GetGUID();
        };
        // a shape: laid in tiles on the floor (Drape); a small one in one piece, tilted with the floor (FitPiece)
        auto const place = [&](float x, float y, float height, float radius) -> ObjectGuid {
            ObjectGuid leader;
            std::vector<ObjectGuid> pieces;
            std::vector<Tile> tiles;
            if (radius < TILE_MIN_RADIUS)
            {
                float rect[4];
                PieceRect(TILE_WHOLE, rect);
                G3D::Quat rot(0.f, 0.f, std::sin(yaw / 2.f), std::cos(yaw / 2.f));
                float fz = height;
                FitPiece(map, caster->GetPhaseMask(), x, y, fz, radius, yaw, rect, kind, rot);
                tiles.push_back({ TILE_WHOLE, x, y, fz, rot, radius });
            }
            else
                tiles = Drape(map, caster->GetPhaseMask(), x, y, height, radius, yaw, kind);
            for (Tile const& tile : tiles)
            {
                ObjectGuid const g = placePiece(tile.x, tile.y, tile.z, tile.rot, tile.scale, tile.piece, leader);
                if (g.IsEmpty())
                    continue;
                if (leader.IsEmpty())
                    leader = g;
                else
                    pieces.push_back(g);
            }
            if (!pieces.empty())
            {
                std::lock_guard<std::mutex> guard(s_lock);
                s_pieces[leader] = std::move(pieces);
            }
            return leader;
        };
        if (t.spots.empty())
            t.ground = place(t.x, t.y, z, t.radius);
        else
            for (Telegraph::Spot const& spot : t.spots)
            {
                float const sz = map->GetHeight(caster->GetPhaseMask(), spot.x, spot.y, z + 6.f, true, 12.f);
                ObjectGuid const g = place(spot.x, spot.y, sz > INVALID_HEIGHT ? sz : z, SPOT_RADIUS);
                if (g.IsEmpty())
                    continue;
                t.grounds.push_back(g);
                if (t.ground.IsEmpty())
                    t.ground = g;
            }
        t.groundLength = length;
        t.groundWait = wait;
    }

    // the object off the map at once - not GameObject::Delete or DespawnOrUnsummon: they send the despawn animation, a
    // slow fade the client plays out (the shape's own quick fade is in its model)

    // a shape shrunk to nothing on every client that shows it, sent to each at once (not with the next world update):
    // whatever the client then does with the destroy - a fade, a destroy lost - there is nothing left to see
    void HideOnClients(GameObject* shape)
    {
        if (!shape->IsInWorld())
            return;
        // its model shows nothing in Opened (the state active) and Despawn (ground.py HIDDEN): both sent to each client now
        shape->SetGoState(GO_STATE_ACTIVE);
        shape->SetObjectScale(0.001f);
        std::list<Player*> watchers;
        Acore::AnyPlayerInObjectRangeCheck check(shape, shape->GetVisibilityRange() + VISIBILITY_COMPENSATION, false);
        Acore::PlayerListSearcher<Acore::AnyPlayerInObjectRangeCheck> searcher(shape, watchers, check);
        Cell::VisitWorldObjects(shape, searcher, shape->GetVisibilityRange());
        for (Player* player : watchers)
        {
            if (!player->HaveAtClient(shape) || !player->GetSession())
                continue;
            UpdateData data;
            shape->BuildValuesUpdateBlockForPlayer(&data, player);
            WorldPacket packet;
            data.BuildPacket(packet);
            player->SendDirectMessage(&packet);
            WorldPacket despawn(SMSG_GAMEOBJECT_DESPAWN_ANIM, 8);
            despawn << shape->GetGUID();
            player->SendDirectMessage(&despawn);
            NikoCraftTelegraph::ClientTold(player, shape->GetGUID(), 'H');
        }
    }

    // ... off the map, half a second after it was hidden (the client plays the hiding animation first: a visible object
    // the destroy takes stays frozen on the screen)
    constexpr uint32 GROUND_OFF_AFTER = 500;
    class GroundOff : public BasicEvent
    {
    public:
        explicit GroundOff(GameObject* shape) : _shape(shape) { }

        bool Execute(uint64 /*time*/, uint32 /*diff*/) override
        {
            if (_shape->IsInWorld())
                _shape->AddObjectToRemoveList();
            return true;
        }

    private:
        GameObject* _shape;
    };

    void RemoveGround(GameObject* shape)
    {
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const life = s_shapes.find(shape->GetGUID());
            if (life != s_shapes.end())
            {
                if (life->second.removedAt)
                    return;                             // hidden already, its removal set
                life->second.removedAt = Now();
            }
        }
        HideOnClients(shape);
        if (Unit* owner = shape->GetOwner())
        {
            if (s_record)
            {
                std::lock_guard<std::mutex> guard(s_lock);
                AddBeat(owner->GetGUID(), 'g', shape->GetEntry());
            }
            owner->RemoveGameObject(shape, false);
        }
        shape->SetRespawnTime(0);
        shape->m_Events.AddEvent(new GroundOff(shape), shape->m_Events.CalculateTime(GROUND_OFF_AFTER));
        // its other pieces with it
        std::vector<ObjectGuid> pieces;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_pieces.find(shape->GetGUID());
            if (it != s_pieces.end())
            {
                pieces = std::move(it->second);
                s_pieces.erase(it);
            }
        }
        for (ObjectGuid const& g : pieces)
            if (GameObject* piece = ObjectAccessor::GetGameObject(*shape, g))
                if (piece->IsInWorld())
                    RemoveGround(piece);
    }

    bool HiddenShape(ObjectGuid shape)
    {
        std::lock_guard<std::mutex> guard(s_lock);
        auto const life = s_shapes.find(shape);
        return life != s_shapes.end() && life->second.removedAt;
    }

    class GroundGone : public BasicEvent
    {
    public:
        explicit GroundGone(GameObject* shape) : _shape(shape) { }

        bool Execute(uint64 /*time*/, uint32 /*diff*/) override
        {
            RemoveGround(_shape);
            return true;
        }

    private:
        GameObject* _shape;
    };

    // ... gone - on the caster's own map: the attack landed (`landed`): after its flash and fade; the wind-up was cut
    // short (the enemy stunned, killed, interrupted...): at once, no flash - the interrupt shows
    void HideGround(Unit const* caster, Telegraph const& t, bool landed)
    {
        if (t.ground.IsEmpty())
            return;
        // a volley's shapes, one under each target - the first is `ground` too
        std::vector<ObjectGuid> all = t.grounds;
        if (all.empty())
            all.push_back(t.ground);
        bool any = false;
        for (ObjectGuid const& guid : all)
            if (GameObject* shape = ObjectAccessor::GetGameObject(*caster, guid))
            {
                any = true;
                if (landed)
                {
                    shape->m_Events.AddEvent(new GroundGone(shape), shape->m_Events.CalculateTime(GROUND_GONE));
                    std::lock_guard<std::mutex> guard(s_lock);
                    auto const life = s_shapes.find(guid);
                    if (life != s_shapes.end() && !life->second.goneAt)
                        life->second.goneAt = Now() + GROUND_GONE;
                }
                else
                    RemoveGround(shape);
            }
        if (!any)
            return;
        if (s_record)
        {
            std::lock_guard<std::mutex> guard(s_lock);
            ++(landed ? s_results[caster->GetGUID()].groundLanded : s_results[caster->GetGUID()].groundCut);
        }
    }

    // why a shape on the ground should be gone by now (empty: an attack still means it) - the safety net's rules
    std::string StaleShape(GameObject* shape)
    {
        uint64 const now = Now();
        ObjectGuid const g = shape->GetGUID();
        ShapeLife life;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_shapes.find(g);
            if (it == s_shapes.end())
                return "a shape not in the book";
            life = it->second;
        }
        if (life.removedAt)
            return {};                                  // taken off already: off the map at this update's end
        if (life.goneAt && now > life.goneAt + SHAPE_FADE_SLACK)
            return Acore::StringFormat("its attack landed and its fade was over {} ms before", now - life.goneAt);
        Unit* owner = ObjectAccessor::GetUnit(*shape, life.owner);
        if (!owner || !owner->IsInWorld())
            return "its creature is gone";
        if (!owner->IsAlive())
            return "its creature is dead";
        if (!life.leader.IsEmpty())
        {
            GameObject const* lead = ObjectAccessor::GetGameObject(*shape, life.leader);
            if (lead && lead->IsInWorld() && !HiddenShape(life.leader))
                return {};
            return now < life.bornAt + SHAPE_SETTLE ? std::string() : std::string("its shape's first piece is gone");
        }
        if (life.goneAt || now < life.bornAt + SHAPE_SETTLE)
            return {};
        // still its attack's: its telegraph's shape (one of a volley's), or its channel's spot
        bool meant = false, cutSwing = false;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_active.find(life.owner);
            if (it != s_active.end() && (it->second.ground == g ||
                std::find(it->second.grounds.begin(), it->second.grounds.end(), g) != it->second.grounds.end()))
            {
                meant = true;
                // a swing whose wind-up isn't running any more, its end never told: over
                cutSwing = it->second.swing && !it->second.resolved && it->second.spell &&
                    owner->GetCurrentSpell(CURRENT_GENERIC_SPELL) != it->second.spell;
                if (cutSwing)
                    s_active.erase(it);
            }
        }
        if (cutSwing)
            return "its swing's wind-up ended, and its end was never told";
        if (!meant)
        {
            std::lock_guard<std::mutex> guard(s_beamLock);
            auto const it = s_beams.find(life.owner);
            meant = it != s_beams.end() && it->second.ground == g;
        }
        return meant ? std::string() : std::string("no attack of its means it any more");
    }

    // the net caught one: in the log (twenty a minute at most) and in the test's list
    void NetCaught(Player const* player, GameObject const* shape, std::string const& why)
    {
        ObjectGuid owner;
        uint64 age = 0;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_shapes.find(shape->GetGUID());
            if (it != s_shapes.end())
            {
                owner = it->second.owner;
                age = Now() - it->second.bornAt;
            }
        }
        Unit const* unit = owner.IsEmpty() ? nullptr : ObjectAccessor::GetUnit(*shape, owner);
        std::string const line = Acore::StringFormat("{} - shape {} ({} ms old) of {} [{}]{}", why, shape->GetEntry(), age,
            unit ? unit->GetName() : std::string("?"), owner.GetEntry(), player ? Acore::StringFormat(", on {}'s screen", player->GetName()) : std::string());
        bool say = false;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            if (s_netCatches.size() >= 200)
                s_netCatches.erase(s_netCatches.begin());
            s_netCatches.push_back(line);
            uint64 const minute = Now() / 60000;
            if (minute != s_netMinute)
            {
                s_netMinute = minute;
                s_netTold = 0;
            }
            say = ++s_netTold <= 20;
        }
        if (say)
            LOG_INFO("server", "NikoCraft telegraphs: a shape stayed past its attack ({}) - removed", line);
    }

    float Normalize180(float a)
    {
        while (a > PI)
            a -= 2.f * PI;
        while (a < -PI)
            a += 2.f * PI;
        return a;
    }

    // where a unit is now. A moving player is where its last movement report put it, carried on at its speed the way its
    // keys (or its jump) take it for the time since - the client reports a moving player only twice a second, and a step
    // out at the last moment counted for nothing. The report's time is the server's clock (WorldSession turns the
    // client's into it). Bots and creatures move by the server's own splines: their position is current
    void Whereabouts(Unit const* unit, float& x, float& y)
    {
        x = unit->GetPositionX();
        y = unit->GetPositionY();
        Player const* player = unit->ToPlayer();
        if (!player)
            return;
        MovementInfo const& m = player->m_movementInfo;
        uint32 const elapsed = std::min<uint32>(getMSTimeDiff(m.time, getMSTime()), MOVE_REPORT_MAX);
        if (!elapsed || m.HasMovementFlag(MOVEMENTFLAG_ROOT))
            return;
        float speed = 0.f, angle = 0.f;
        if (m.HasMovementFlag(MOVEMENTFLAG_FALLING))
        {
            speed = m.jump.xyspeed;
            angle = std::atan2(m.jump.sinAngle, m.jump.cosAngle);
        }
        else
        {
            int const ahead = (m.HasMovementFlag(MOVEMENTFLAG_FORWARD) ? 1 : 0) - (m.HasMovementFlag(MOVEMENTFLAG_BACKWARD) ? 1 : 0);
            int const left = (m.HasMovementFlag(MOVEMENTFLAG_STRAFE_LEFT) ? 1 : 0) - (m.HasMovementFlag(MOVEMENTFLAG_STRAFE_RIGHT) ? 1 : 0);
            if (!ahead && !left)
                return;
            angle = unit->GetOrientation() + std::atan2(float(left), float(ahead));
            UnitMoveType type = ahead < 0 ? MOVE_RUN_BACK : (m.HasMovementFlag(MOVEMENTFLAG_WALKING) ? MOVE_WALK : MOVE_RUN);
            if (m.HasMovementFlag(MOVEMENTFLAG_SWIMMING))
                type = ahead < 0 ? MOVE_SWIM_BACK : MOVE_SWIM;
            else if (m.HasMovementFlag(MOVEMENTFLAG_FLYING))
                type = ahead < 0 ? MOVE_FLIGHT_BACK : MOVE_FLIGHT;
            speed = player->GetSpeed(type);
            if (m.HasMovementFlag(MOVEMENTFLAG_SWIMMING) || m.HasMovementFlag(MOVEMENTFLAG_FLYING))
                speed *= std::cos(m.pitch);
        }
        float const d = speed * float(elapsed) / 1000.f;
        x += d * std::cos(angle);
        y += d * std::sin(angle);
    }

    // how much higher than its last report a jumping player is now: the report's height carried on with the jump's speed
    // up at that moment (the client's: jump.zspeed, negative up, less the fall time's gravity) for the time since - the
    // lunge was worked out from the jump's take-off and flew yards long (11-18 yards, jumping then dodging)
    float RisenSinceReport(Unit const* unit)
    {
        Player const* player = unit->ToPlayer();
        if (!player || !player->m_movementInfo.HasMovementFlag(MOVEMENTFLAG_FALLING))
            return 0.f;
        MovementInfo const& m = player->m_movementInfo;
        float const dt = float(std::min<uint32>(getMSTimeDiff(m.time, getMSTime()), MOVE_REPORT_MAX)) / 1000.f;
        float const up = -m.jump.zspeed - GRAVITY * float(m.fallTime) / 1000.f;
        return up * dt - GRAVITY * dt * dt / 2.f;
    }

    // a spell that arcs from its target to others (Chain Lightning, Chained Bolt)
    bool IsChain(SpellInfo const* info)
    {
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
            if (info->Effects[i].IsEffect() && info->Effects[i].ChainTarget > 1)
                return true;
        return false;
    }

    // a unit's body: half its combat reach, at most 0.75 yards
    float BodyOf(Unit const* unit)
    {
        return std::min(unit->GetCombatReach(), 1.5f) * 0.5f;
    }

    // is a body this wide at (x, y) inside the telegraph (a volley: in any target's spot)
    bool InsideAt(Telegraph const& t, float x, float y, float body)
    {
        if (!t.spots.empty())
        {
            for (Telegraph::Spot const& spot : t.spots)
                if ((x - spot.x) * (x - spot.x) + (y - spot.y) * (y - spot.y) <= (SPOT_RADIUS + body) * (SPOT_RADIUS + body))
                    return true;
            return false;
        }
        float const dx = x - t.x, dy = y - t.y;
        float const dist = std::sqrt(dx * dx + dy * dy);
        if (dist > t.radius + body)
            return false;
        if (t.shape == Shape::Circle || dist < 0.5f)
            return true;
        return std::fabs(Normalize180(std::atan2(dy, dx) - t.orientation)) <= t.arc / 2.f;
    }

    // is `unit` inside the telegraph - where it is now (Whereabouts), its body counting
    bool Inside(Telegraph const& t, Unit const* unit)
    {
        float ux = 0.f, uy = 0.f;
        Whereabouts(unit, ux, uy);
        if (!t.spots.empty())
        {
            // a volley: in its own spot - one who wasn't there as it began isn't a target
            float const body = BodyOf(unit);
            for (Telegraph::Spot const& spot : t.spots)
                if (spot.unit == unit->GetGUID())
                    return (ux - spot.x) * (ux - spot.x) + (uy - spot.y) * (uy - spot.y) <= (SPOT_RADIUS + body) * (SPOT_RADIUS + body);
            return false;
        }
        return InsideAt(t, ux, uy, BodyOf(unit));
    }

    void Tally(ObjectGuid caster, bool swing, bool hit, bool onPlayer = false, bool onBot = false)
    {
        if (!s_record)
            return;
        NikoCraftTelegraph::Results& r = s_results[caster];
        if (swing)
            ++(hit ? r.swingHits : r.swingDodges);
        else
        {
            ++(hit ? r.spellHits : r.spellDodges);
            if (onPlayer)
                ++(hit ? r.playerSpellHits : r.playerSpellDodges);
        }
        if (onBot)
            ++(hit ? r.botHits : r.botDodges);
    }

    // what a swing would deal `victim` (a guard's cost and threat): its weapon's damage, paced (SwingDamage), less armor
    uint32 SwingEstimate(Unit* caster, Unit* victim, WeaponAttackType attType)
    {
        float const lo = caster->GetWeaponDamageRange(attType, MINDAMAGE), hi = caster->GetWeaponDamageRange(attType, MAXDAMAGE);
        uint32 const raw = uint32(std::max(1.f, (lo + std::max(lo, hi)) / 2.f));
        uint32 const paced = NikoCraftTelegraph::SwingDamage(caster, raw);
        return std::max<uint32>(1, Unit::CalcArmorReducedDamage(caster, victim, paced, nullptr, 0, attType));
    }

    // ... and a spell: its damage effects' values (a damage over time: all its ticks), else a tenth of the target's health
    uint32 SpellEstimate(Spell const* spell, Unit* caster, Unit* victim)
    {
        SpellInfo const* info = spell->GetSpellInfo();
        int64 total = 0;
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            SpellEffectInfo const& eff = info->Effects[i];
            switch (eff.Effect)
            {
                case SPELL_EFFECT_SCHOOL_DAMAGE:
                case SPELL_EFFECT_HEALTH_LEECH:
                case SPELL_EFFECT_ENVIRONMENTAL_DAMAGE:
                    total += std::max(0, eff.CalcValue(caster, nullptr, victim));
                    break;
                case SPELL_EFFECT_WEAPON_DAMAGE:
                case SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL:
                case SPELL_EFFECT_NORMALIZED_WEAPON_DMG:
                case SPELL_EFFECT_WEAPON_PERCENT_DAMAGE:
                    total += SwingEstimate(caster, victim, BASE_ATTACK);
                    break;
                case SPELL_EFFECT_APPLY_AURA:
                    if ((eff.ApplyAuraName == SPELL_AURA_PERIODIC_DAMAGE || eff.ApplyAuraName == SPELL_AURA_PERIODIC_LEECH) && eff.Amplitude > 0)
                        total += int64(std::max(0, eff.CalcValue(caster, nullptr, victim))) * std::max<int64>(1, int64(info->GetMaxDuration()) / int64(eff.Amplitude));
                    break;
                default:
                    break;
            }
        }
        if (total <= 0)
            total = victim->GetMaxHealth() / 10;
        return uint32(std::min<int64>(total, int64(UINT32_MAX)));
    }

    // ---- NPCBots stepping out (NikoCraft.Telegraphs.BotDodge) ----

    // a bot's skill: 0 casual .. 0.5 veteran .. 1 gladiator (as nikocraft_bot_skill.cpp blends them)
    float Lerp3(float v, float casual, float veteran, float gladiator)
    {
        return v <= 0.5f ? casual + (veteran - casual) * v * 2.f : veteran + (gladiator - veteran) * (v - 0.5f) * 2.f;
    }

    void TallyBot(ObjectGuid caster, uint32 NikoCraftTelegraph::Results::* field)
    {
        if (!s_record)
            return;
        std::lock_guard<std::mutex> guard(s_lock);
        ++(s_results[caster].*field);
    }

    // the way out of `t` for a bot: the nearest spot past its edge (its body and a yard clear) that it can walk to and
    // that lies in no other telegraph about. A circle: straight out from its middle, else turned a little at a time. A
    // cone: square across the nearer side (the short way for one close to the caster - a swing's target slips round its
    // flank), the other side, then out the far end
    bool BotExit(Telegraph const& t, Creature const* bot, std::vector<Telegraph> const& others, Position& out, float& length)
    {
        float const body = BodyOf(bot);
        float const bx = bot->GetPositionX(), by = bot->GetPositionY(), bz = bot->GetPositionZ();
        float const dx = bx - t.x, dy = by - t.y;
        float const d = std::sqrt(dx * dx + dy * dy);
        float const side = (bot->GetGUID().GetCounter() & 1) ? 1.f : -1.f;      // right at the middle: one way or the other
        float const away = d > 0.3f ? std::atan2(dy, dx) : (t.shape == Shape::Cone ? t.orientation : bot->GetOrientation()) + side * PI / 2.f;
        float const clear = body + BOT_EXIT_MARGIN;
        std::vector<std::pair<float, float>> spots;
        if (t.shape == Shape::Circle)
        {
            float const r = t.radius + clear;
            spots.emplace_back(t.x + r * std::cos(away), t.y + r * std::sin(away));
            for (int k = 1; k <= 6; ++k)
                for (float s : { 1.f, -1.f })
                {
                    float const a = away + s * float(k) * PI / 6.f;
                    spots.emplace_back(t.x + r * std::cos(a), t.y + r * std::sin(a));
                }
        }
        else
        {
            float const rel = d > 0.3f ? Normalize180(std::atan2(dy, dx) - t.orientation) : side;
            float const first = rel >= 0.f ? 1.f : -1.f;
            for (float s : { first, -first })
            {
                float const edge = t.orientation + s * t.arc / 2.f;
                float const along = std::clamp(dx * std::cos(edge) + dy * std::sin(edge), 0.5f, t.radius);
                float const normal = edge + s * PI / 2.f;                       // square off the edge, outward
                spots.emplace_back(t.x + along * std::cos(edge) + clear * std::cos(normal), t.y + along * std::sin(edge) + clear * std::sin(normal));
            }
            float const r = t.radius + clear;
            spots.emplace_back(t.x + r * std::cos(away), t.y + r * std::sin(away));
        }
        std::stable_sort(spots.begin(), spots.end(), [bx, by](std::pair<float, float> const& a, std::pair<float, float> const& b) {
            return (a.first - bx) * (a.first - bx) + (a.second - by) * (a.second - by) <
                (b.first - bx) * (b.first - bx) + (b.second - by) * (b.second - by);
        });
        Map* map = bot->GetMap();
        for (std::pair<float, float> const& spot : spots)
        {
            float const x = spot.first, y = spot.second;
            if (InsideAt(t, x, y, body) ||
                std::any_of(others.begin(), others.end(), [x, y, body](Telegraph const& o) { return InsideAt(o, x, y, body); }))
                continue;
            float const z = map->GetHeight(bot->GetPhaseMask(), x, y, bz + 4.f, true, 12.f);
            if (z <= INVALID_HEIGHT || std::fabs(z - bz) > 5.f)
                continue;
            float const straight = std::sqrt((x - bx) * (x - bx) + (y - by) * (y - by));
            PathGenerator path(bot);
            path.SetPathLengthLimit(straight * 1.5f + 3.f);
            if (!path.CalculatePath(x, y, z, false) || (path.GetPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE)))
                continue;
            float const walk = std::max(path.getPathLength(), straight);
            if (walk > straight * 1.5f + 2.f)
                continue;                               // a long way round (a wall between)
            out.Relocate(x, y, z);
            length = walk;
            return true;
        }
        return false;
    }

    // a bot inside an attack that is winding up: it is sent out - if it notices (its skill), and if it can make it in
    // time, at a run or, too far for that, with Tumble
    void WarnBot(Unit* caster, Telegraph const& t, Creature* bot, std::vector<Telegraph> const& others)
    {
        bot_ai* ai = bot->GetBotAI();
        if (!ai || !bot->IsAlive() || !bot->IsInWorld() || bot->GetVehicle() || bot->IsInWater() || bot->IsFlying() ||
            !caster->IsValidAttackTarget(bot))
            return;
        if (!t.spots.empty())
        {
            // a volley: its own spot is its shape (a 2-yard circle where it stood)
            for (Telegraph::Spot const& spot : t.spots)
                if (spot.unit == bot->GetGUID())
                {
                    Telegraph own = t;
                    own.spots.clear();
                    own.grounds.clear();
                    own.shape = Shape::Circle;
                    own.x = spot.x;
                    own.y = spot.y;
                    own.radius = SPOT_RADIUS;
                    WarnBot(caster, own, bot, others);
                    return;
                }
            return;
        }
        float const body = BodyOf(bot);
        if (!InsideAt(t, bot->GetPositionX(), bot->GetPositionY(), body + 0.3f))
            return;                                     // (a little more than its body: it may be drifting in)
        ObjectGuid const by = caster->GetGUID();
        uint64 const now = Now();
        if (t.endsAt <= now)
            return;
        uint32 const msLeft = uint32(t.endsAt - now);
        float const v = ai->GetSkillValue();
        // a tank takes the swings aimed at it - it holds the enemy where it is (the setting sends it out of those too) -
        // and guards them (NikoCraftTanking), if it notices: raised before the hit by its skill - a gladiator a moment
        // before (a perfect block, nearly always), a veteran a little early, a casual one early.
        //NikoCraft: tanking - the tank kit for bots (2026-11-28): a spell from in front with the tank inside is guarded
        // too - it doesn't drag the enemy about stepping out of every breath (a boss's warning cast isn't: its blow is
        // another spell, which no guard takes) - and either only when the guard holds (NikoCraftTanking::BotPlanGuard: a
        // perfect block, a block cooldown up or about to be, a bar that takes it); else the tank steps out as anyone does
        // rather than let its guard break. No guard for it (none to raise, from behind, its own cast bar running): a
        // swing it takes as before
        bool const tankSwing = t.swing && ai->IsTank() && !s_botTankSwings && t.kind != NikoCraftTelegraph::SWING_CRUSHING;
        bool const tankSpell = !t.swing && ai->IsTank() && t.spell &&
            std::none_of(std::begin(SHAPE_OF), std::end(SHAPE_OF), [&t](ShapeOf const& s) { return s.cast == t.spellId; });
        // its skill: whether it notices (casual 60%, veteran 85%, gladiator 97%) and how soon - as soon as it notices a
        // cast to interrupt (casual 0.25-0.55 sec, veteran 0.08-0.22, gladiator within 0.05)
        bool const notices = roll_chance_f(Lerp3(v, 60.f, 85.f, 97.f));
        if ((tankSwing || tankSpell) && notices)
        {
            uint32 const lead = std::min(msLeft, urand(uint32(Lerp3(v, 300.f, 150.f, 50.f)), uint32(Lerp3(v, 900.f, 500.f, 200.f))));
            uint32 const would = t.swing ? SwingEstimate(caster, bot, t.attType) : SpellEstimate(t.spell, caster, bot);
            NikoCraftTanking::BotPlan const plan = NikoCraftTanking::BotPlanGuard(bot, caster, would, !t.swing, t.endsAt - lead, t.endsAt);
            if (plan == NikoCraftTanking::BotPlan::Guard || (plan == NikoCraftTanking::BotPlan::NoGuard && tankSwing))
            {
                TallyBot(by, &NikoCraftTelegraph::Results::botsHeld);
                if (plan == NikoCraftTanking::BotPlan::Guard)
                    TallyBot(by, &NikoCraftTelegraph::Results::botsGuarded);
                return;
            }
            // (the guard wouldn't hold, or a spell it can't guard: out it goes, as below)
        }
        else if (tankSwing)
        {
            TallyBot(by, &NikoCraftTelegraph::Results::botsHeld);   // it didn't notice: it takes the swing
            return;
        }
        if (!notices)
        {
            TallyBot(by, &NikoCraftTelegraph::Results::botsMissed);
            return;
        }
        uint32 const react = urand(uint32(Lerp3(v, 250.f, 80.f, 0.f)), uint32(Lerp3(v, 550.f, 220.f, 50.f)));
        Position exit;
        float length = 0.f;
        if (!BotExit(t, bot, others, exit, length))
        {
            TallyBot(by, &NikoCraftTelegraph::Results::botsNoWay);
            return;
        }
        float const speed = std::max(bot->GetSpeed(MOVE_RUN), 1.f);
        bool tumble = false;
        if (react + uint32(length / speed * 1000.f) + BOT_DODGE_SLACK > msLeft)
        {
            // too far to run in time: it runs, and tumbles as a player would - timed just before the hit, so the 8-yard
            // hop takes it on out and the 0.6 sec in which nothing hurts it covers the hit, even short of the edge -
            // when Tumble is ready (a bot's own 5 sec) and the bot thinks of it (casual 30%, veteran 80%, gladiator
            // always). It needs a moment before the hit to do it
            bool const inTime = react + BOT_DODGE_SLACK / 2 <= msLeft;
            bool ready = true;
            {
                std::lock_guard<std::mutex> guard(s_dodgeLock);
                auto const it = s_botTumbleReady.find(bot->GetGUID());
                ready = it == s_botTumbleReady.end() || it->second <= now;
            }
            if (!inTime || !ready || !roll_chance_f(Lerp3(v, 30.f, 80.f, 100.f)))
            {
                TallyBot(by, &NikoCraftTelegraph::Results::botsLate);
                return;
            }
            tumble = true;
        }
        BotDodge d;
        d.t = t;
        d.caster = by;
        d.x = exit.GetPositionX();
        d.y = exit.GetPositionY();
        d.z = exit.GetPositionZ();
        d.heading = std::atan2(d.y - bot->GetPositionY(), d.x - bot->GetPositionX());
        d.reactAt = now + react;
        d.until = t.endsAt + BOT_DODGE_LINGER;
        d.tumble = tumble;
        if (tumble)
            d.tumbleAt = std::max(d.reactAt, t.endsAt > TUMBLE_LEAD ? t.endsAt - TUMBLE_LEAD : 0);
        {
            std::lock_guard<std::mutex> guard(s_dodgeLock);
            // orders of bots that went away (their update ran no more)
            for (auto it = s_botDodges.begin(); it != s_botDodges.end();)
                it = it->second.until + BOT_DODGE_STALE < now ? s_botDodges.erase(it) : std::next(it);
            auto const it = s_botDodges.find(bot->GetGUID());
            if (it != s_botDodges.end() && it->second.step != 0 && !InsideAt(t, it->second.x, it->second.y, body))
                it->second.until = std::max(it->second.until, d.until);     // on its way out of another, clear of this too
            else
            {
                if (it != s_botDodges.end() && it->second.step != 0)
                    d.reactAt = now;                    // on the move already: no second start
                s_botDodges[bot->GetGUID()] = d;
            }
            s_botDodging = uint32(s_botDodges.size());
        }
        TallyBot(by, &NikoCraftTelegraph::Results::botsOrdered);
        if (tumble)
            TallyBot(by, &NikoCraftTelegraph::Results::botsTumbled);
    }

    // an attack started winding up: the bots inside it are sent out - a swing's target alone (a swing hits nobody
    // else), every bot in a spell's shape
    // ---- the swings' kinds, rhythm, openings and stagger ----

    uint32 SpellOfKind(uint8 kind)
    {
        switch (kind)
        {
            case NikoCraftTelegraph::SWING_HEAVY: return NikoCraftTelegraph::SPELL_HEAVY_BLOW;
            case NikoCraftTelegraph::SWING_CRUSHING: return NikoCraftTelegraph::SPELL_CRUSHING_BLOW;
            case NikoCraftTelegraph::SWING_FLURRY: return NikoCraftTelegraph::SPELL_FLURRY;
            default: return NikoCraftTelegraph::SPELL_SWING;
        }
    }

    // an elite, a rare, a boss: it has Crushing Blows
    bool BigFoe(Unit const* unit)
    {
        Creature const* c = unit ? unit->ToCreature() : nullptr;
        return c && (c->GetCreatureTemplate()->rank != CREATURE_ELITE_NORMAL || c->IsDungeonBoss() || c->isWorldBoss());
    }

    bool BossLike(Unit const* unit)
    {
        Creature const* c = unit ? unit->ToCreature() : nullptr;
        return c && (c->IsDungeonBoss() || c->isWorldBoss());
    }

    // the next swing's kind: a Crushing Blow when one is due (elites, rares, bosses - the first a little into the fight,
    // then every 16-24 sec); else light (55%), a Heavy Blow (25%) or a Flurry (15%)
    uint8 PickKind(Unit const* attacker)
    {
        uint64 const now = Now();
        std::lock_guard<std::mutex> guard(s_lock);
        if (s_rhythm.size() > 2048)                 // the creatures long out of a fight
            for (auto it = s_rhythm.begin(); it != s_rhythm.end();)
                it = (std::max(it->second.lastSwing, it->second.moveSeen) + 120000 < now && it->second.restUntil < now) ? s_rhythm.erase(it) : std::next(it);
        Rhythm& r = s_rhythm[attacker->GetGUID()];
        bool const newFight = !r.lastSwing || now - r.lastSwing > RHYTHM_NEW_FIGHT;
        r.lastSwing = now;
        if (r.forced != 0xFF)
        {
            uint8 const kind = r.forced;
            r.forced = 0xFF;
            return kind;
        }
        if (BigFoe(attacker))
        {
            if (newFight)
                r.nextCrushing = now + urand(CRUSHING_FIRST_MIN, CRUSHING_FIRST_MAX);
            else if (r.nextCrushing && now >= r.nextCrushing)
            {
                r.nextCrushing = now + urand(CRUSHING_EVERY_MIN, CRUSHING_EVERY_MAX);
                return NikoCraftTelegraph::SWING_CRUSHING;
            }
        }
        uint32 const roll = urand(0, 99);
        return roll < 55 ? NikoCraftTelegraph::SWING_LIGHT : roll < 80 ? NikoCraftTelegraph::SWING_HEAVY :
            roll < 95 ? NikoCraftTelegraph::SWING_FLURRY : NikoCraftTelegraph::SWING_LIGHT;
    }


    // its next attack not before `ms` from now: both hands' swing timers, and its spells (OnPrepare)
    void Rest(Unit* unit, uint32 ms)
    {
        if (!unit)
            return;
        if (unit->HasAura(NikoCraftTelegraph::SPELL_SHAKEN))
            ms = ms * 16 / 10;                          // mob mentality: shaken - it hesitates
        else if (unit->HasAura(NikoCraftTelegraph::SPELL_DESPERATE))
            ms = ms * 3 / 4;                            // ... desperate - it presses
        for (WeaponAttackType type : { BASE_ATTACK, OFF_ATTACK })
            unit->setAttackTimer(type, std::max<uint32>(unit->getAttackTimer(type), ms));
        std::lock_guard<std::mutex> guard(s_lock);
        Rhythm& r = s_rhythm[unit->GetGUID()];
        r.restUntil = std::max<uint64>(r.restUntil, Now() + ms);
        if (s_record)
            s_results[unit->GetGUID()].lastRestMs = ms;
        AddBeat(unit->GetGUID(), 'R', ms);
    }

    // a debuff the fight put on it, for `ms` (put on again: as long again)
    void TimedAura(Unit* unit, uint32 spellId, uint32 ms)
    {
        if (!unit || !unit->IsAlive() || !sSpellMgr->GetSpellInfo(spellId))
            return;
        Aura* aura = unit->GetAura(spellId);
        if (!aura)
            aura = unit->AddAura(spellId, unit);
        if (!aura)
            return;
        aura->SetMaxDuration(int32(ms));
        aura->SetDuration(int32(ms));
    }

    // its attack perfectly dodged (tumbled through) or blocked: a stack of Off Balance - at three, Staggered (stunned 2
    // sec; a boss, or one that can't be stunned: Exposed 3 sec instead)
    void OffBalance(Unit* unit)
    {
        if (!unit || !unit->IsAlive() || !s_variety || !NikoCraftTelegraph::Telegraphs(unit))
            return;
        Aura* aura = unit->GetAura(NikoCraftTelegraph::SPELL_OFF_BALANCE);
        uint8 const stacks = aura ? aura->GetStackAmount() : 0;
        if (stacks + 1 >= OFF_BALANCE_MAX)
        {
            unit->RemoveAurasDueToSpell(NikoCraftTelegraph::SPELL_OFF_BALANCE);
            bool stunned = false;
            if (!BossLike(unit))
            {
                TimedAura(unit, NikoCraftTelegraph::SPELL_STAGGERED, STAGGER_MS);
                stunned = unit->HasAura(NikoCraftTelegraph::SPELL_STAGGERED);
            }
            if (!stunned)
                TimedAura(unit, NikoCraftTelegraph::SPELL_EXPOSED, BOSS_STAGGER_MS);
            if (s_record)
            {
                std::lock_guard<std::mutex> guard(s_lock);
                ++s_results[unit->GetGUID()].staggered;
            }
            return;
        }
        if (aura)
        {
            aura->ModStackAmount(1);
            aura->SetDuration(int32(OFF_BALANCE_MS));
        }
        else
            TimedAura(unit, NikoCraftTelegraph::SPELL_OFF_BALANCE, OFF_BALANCE_MS);
        if (s_record)
        {
            std::lock_guard<std::mutex> guard(s_lock);
            ++s_results[unit->GetGUID()].offBalance;
        }
    }

    // ... a moment later (from inside a spell's own resolution: no aura or stun put on its caster there)
    void OffBalanceSoon(Unit const* unit)
    {
        if (!unit || !s_variety)
            return;
        Unit* u = const_cast<Unit*>(unit);
        u->m_Events.AddEventAtOffset([u]() { OffBalance(u); }, 1ms);
    }

    void WarnBots(Unit* caster, Telegraph const& t)
    {
        if (!s_botDodge || !caster || !caster->IsInWorld())
            return;
        std::list<Creature*> bots;
        if (t.swing)
        {
            if (Creature* target = ObjectAccessor::GetCreature(*caster, t.target))
                if (target->IsNPCBot())
                    bots.push_back(target);
        }
        else
        {
            float const reach = caster->GetExactDist2d(t.x, t.y) + t.radius + 3.f;
            auto check = [](Creature* c) { return c->IsNPCBot() && c->IsAlive(); };
            Acore::CreatureListSearcher searcher(caster, bots, check);
            Cell::VisitAllObjects(caster, searcher, reach);
        }
        if (bots.empty())
            return;
        // the other telegraphs about: no way out leads into one
        std::vector<Telegraph> others;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            for (auto const& [guid, o] : s_active)
                if (guid != caster->GetGUID() && !o.swing && o.mapId == t.mapId && o.instanceId == t.instanceId &&
                    std::fabs(o.x - t.x) < 60.f && std::fabs(o.y - t.y) < 60.f)
                    others.push_back(o);
        }
        for (Creature* bot : bots)
            WarnBot(caster, t, bot, others);
    }

    void SendHud(Player* player, std::string const& body)
    {
        std::string const msg = HUD_PREFIX + "\t" + body;
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player, player, msg);
        player->SendDirectMessage(&data);
    }

    void SendIncoming(Player* player, std::string const& body)
    {
        if (!player || !player->GetSession())
            return;
        std::string const msg = INCOMING_PREFIX + "\t" + body;
        if (s_record)
        {
            std::lock_guard<std::mutex> guard(s_lock);
            std::vector<std::string>& sent = s_incomingSent[player->GetGUID()];
            if (sent.size() < 200)
                sent.push_back(body);
        }
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player, player, msg);
        player->SendDirectMessage(&data);
    }

}

namespace NikoCraftTelegraph
{
    void ReportTumble(Player* player, float x, float y, char const* how, float z = 0.f, uint32 landFlags = 0, bool landed = false);
    // channels (below)
    SpellInfo const* AreaSpellOf(SpellInfo const* info);
    void StartBeam(Unit* caster, Spell const* spell);
    void EndBeam(Unit const* caster, uint32 spellId);
    void AimBeams(Player* player);

    void LoadConfig()
    {
        s_enabled = sConfigMgr->GetOption<bool>("NikoCraft.Telegraphs.Enable", true);
        s_autoAttacks = sConfigMgr->GetOption<bool>("NikoCraft.Telegraphs.AutoAttacks", true);
        s_spells = sConfigMgr->GetOption<bool>("NikoCraft.Telegraphs.Spells", true);
        s_meleePct = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Telegraphs.MeleeWindUpPct", 35), 10, 90);
        s_spellWindUp = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Telegraphs.SpellWindUp", 1000), 200, 5000);
        s_ground = sConfigMgr->GetOption<bool>("NikoCraft.Telegraphs.Ground", true);
        s_swingPace = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Telegraphs.SwingPace", 200), 50, 400);
        s_casterPace = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Telegraphs.CasterPace", 150), 50, 400);
        s_tumbleReport = sConfigMgr->GetOption<bool>("NikoCraft.Telegraphs.TumbleReport", true);
        s_walkOut = sConfigMgr->GetOption<bool>("NikoCraft.Telegraphs.WalkOut", true);
        s_channels = sConfigMgr->GetOption<bool>("NikoCraft.Telegraphs.Channels", true);
        s_rest = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Telegraphs.Rest", 1000), 5000);
        s_variety = sConfigMgr->GetOption<bool>("NikoCraft.Telegraphs.Variety", true);
        s_moves = sConfigMgr->GetOption<bool>("NikoCraft.Telegraphs.Moves", true);
        s_botDodge = sConfigMgr->GetOption<bool>("NikoCraft.Telegraphs.BotDodge", true);
        s_botTankSwings = sConfigMgr->GetOption<bool>("NikoCraft.Telegraphs.BotDodge.TankSwings", false);
        s_mob = sConfigMgr->GetOption<bool>("NikoCraft.Telegraphs.MobMentality", true);
    }

    bool Enabled()
    {
        return s_enabled;
    }

    void ForceSwing(ObjectGuid caster, uint8 kind)
    {
        std::lock_guard<std::mutex> guard(s_lock);
        s_rhythm[caster].forced = kind;
    }

    uint32 MoveOf(Creature const* creature)
    {
        if (!creature || BossLike(creature))
            return 0;
        CreatureTemplate const* t = creature->GetCreatureTemplate();
        switch (t->type)
        {
            case CREATURE_TYPE_BEAST:
                switch (t->family)
                {
                    case CREATURE_FAMILY_BEAR: case CREATURE_FAMILY_GORILLA: case CREATURE_FAMILY_CRAB: case CREATURE_FAMILY_SCORPID:
                    case CREATURE_FAMILY_TURTLE: case CREATURE_FAMILY_DEVILSAUR: case CREATURE_FAMILY_CORE_HOUND: case CREATURE_FAMILY_CHIMAERA:
                        return SPELL_MAUL;
                    case CREATURE_FAMILY_BOAR: case CREATURE_FAMILY_RHINO: case CREATURE_FAMILY_TALLSTRIDER: case CREATURE_FAMILY_CROCOLISK:
                        return SPELL_GORE;
                    case CREATURE_FAMILY_SPIDER: case CREATURE_FAMILY_SILITHID:
                        return SPELL_WEB_SPIT;
                    case CREATURE_FAMILY_CARRION_BIRD: case CREATURE_FAMILY_BAT: case CREATURE_FAMILY_BIRD_OF_PREY: case CREATURE_FAMILY_WIND_SERPENT:
                    case CREATURE_FAMILY_DRAGONHAWK: case CREATURE_FAMILY_NETHER_RAY: case CREATURE_FAMILY_MOTH: case CREATURE_FAMILY_WASP:
                    case CREATURE_FAMILY_SPOREBAT:
                        return SPELL_DIVE;
                    case CREATURE_FAMILY_WORM:
                        return SPELL_STOMP;
                    default:
                        return SPELL_LUNGE;             // wolves, cats, hyenas, raptors, ravagers, warp stalkers, serpents...
                }
            case CREATURE_TYPE_UNDEAD:
                return SPELL_GRASP;
            case CREATURE_TYPE_DEMON:
            case CREATURE_TYPE_GIANT:
            case CREATURE_TYPE_MECHANICAL:
                return SPELL_STOMP;
            case CREATURE_TYPE_ELEMENTAL:
                return SPELL_ERUPTION;
            case CREATURE_TYPE_DRAGONKIN:
                return SPELL_WING_BUFFET;
            case CREATURE_TYPE_HUMANOID:
                return t->unit_class == UNIT_CLASS_MAGE ? SPELL_STEP_BACK : t->unit_class == UNIT_CLASS_ROGUE ? SPELL_LUNGE : SPELL_SHIELD_BASH;
            default:
                return 0;                               // critters, totems, pets, clouds
        }
    }

    namespace
    {
        bool AtSpot(uint32 move)
        {
            return move == SPELL_LUNGE || move == SPELL_GORE || move == SPELL_DIVE || move == SPELL_WEB_SPIT || move == SPELL_GRASP ||
                move == SPELL_ERUPTION;
        }

        bool Leaps(uint32 move)
        {
            return move == SPELL_LUNGE || move == SPELL_GORE || move == SPELL_DIVE;
        }

        // can it use the move on its target now: a move at your spot from up to 25 yards (in sight; a leap not rooted), a
        // cone in melee reach, a stomp with you close, a hop away when you crowd a caster
        bool CanMove(Creature* creature, Unit* victim, uint32 move)
        {
            if (!victim || !victim->IsAlive() || !victim->IsInWorld() || victim->GetMap() != creature->GetMap())
                return false;
            if (AtSpot(move))
                return creature->GetExactDist(victim) <= MOVE_REACH && creature->IsWithinLOSInMap(victim) &&
                    !(Leaps(move) && creature->HasUnitState(UNIT_STATE_ROOT));
            if (move == SPELL_STOMP)
                return creature->GetExactDist2d(victim) <= 5.f;
            if (move == SPELL_STEP_BACK)
                return creature->IsWithinMeleeRange(victim) && !creature->HasUnitState(UNIT_STATE_ROOT);
            return creature->IsWithinMeleeRange(victim);
        }

        // a leap a moment later - from the move's own end (its spell still running) the jump didn't take
        void JumpSoon(Unit* unit, Position const& to, float speedXY, float speedZ)
        {
            float const x = to.GetPositionX(), y = to.GetPositionY(), z = to.GetPositionZ();
            unit->m_Events.AddEventAtOffset([unit, x, y, z, speedXY, speedZ]() {
                if (unit->IsAlive() && !unit->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED))
                    unit->GetMotionMaster()->MoveJump(x, y, z, speedXY, speedZ);
            }, 1ms);
        }

        // a spot to hop to, at `angle` (the world's) from the unit: on the ground, in sight - walked out to the first thing in
        // the way, else the plain ground there; eight yards, else five. False: nowhere to go (a wall at its back)
        bool HopSpot(Unit* unit, float angle, Position& to)
        {
            for (float yards : { STEP_BACK_YARDS, STEP_BACK_YARDS * 0.6f })
            {
                to = unit->GetPosition();
                unit->MovePositionToFirstCollision(to, yards, angle - unit->GetOrientation());
                if (unit->GetExactDist2d(&to) >= yards * 0.5f)
                    return true;
                float const x = unit->GetPositionX() + yards * std::cos(angle), y = unit->GetPositionY() + yards * std::sin(angle);
                float const z = unit->GetMap()->GetHeight(unit->GetPhaseMask(), x, y, unit->GetPositionZ() + 3.f);
                if (z > INVALID_HEIGHT && std::fabs(z - unit->GetPositionZ()) < 4.f && unit->IsWithinLOS(x, y, z + 1.f))
                {
                    to.Relocate(x, y, z);
                    return true;
                }
            }
            return false;
        }

        bool CastMove(Creature* creature, Unit* victim, uint32 move)
        {
            SpellCastResult result;
            if (AtSpot(move))
                result = creature->CastSpell(victim->GetPositionX(), victim->GetPositionY(), victim->GetPositionZ(), move, false);
            else if (move == SPELL_STOMP || move == SPELL_STEP_BACK)
                result = creature->CastSpell(creature, move, false);
            else
            {
                creature->SetFacingToObject(victim);
                result = creature->CastSpell(victim, move, false);
            }
            return result == SPELL_CAST_OK;
        }
    }

    namespace
    {
        // its move by creature type if one is due and it can: cast, the next one timed (false: none now) - in place of a
        // swing (its swing timer up: its rest is over - the two clocks may differ by a world update, so the rest isn't
        // asked again)
        bool TryMove(Creature* creature, Unit* victim, bool forSwing = false)
        {
            if (!s_moves || !s_spells)
                return false;
            uint32 const move = MoveOf(creature);
            if (!move || !sSpellMgr->GetSpellInfo(move))
                return false;
            uint64 const now = Now();
            {
                std::lock_guard<std::mutex> guard(s_lock);
                Rhythm& r = s_rhythm[creature->GetGUID()];
                if (!r.moveSeen || now < r.nextMove || (!forSwing && now < r.restUntil))
                    return false;                       // (moveSeen: OnCreatureUpdate has seen this fight start)
                r.nextMove = now + MOVE_RETRY;
            }
            if (!CanMove(creature, victim, move) || !CastMove(creature, victim, move))
                return false;
            std::lock_guard<std::mutex> guard(s_lock);
            s_rhythm[creature->GetGUID()].nextMove = now + urand(MOVE_EVERY_MIN, MOVE_EVERY_MAX);
            if (s_record)
                ++s_results[creature->GetGUID()].moves;
            return true;
        }
    }

    // ---- mob mentality (a big horde spamming attack after attack was too hectic: they keep each other in mind, attack in
    // combos, cut off escape routes and back you up against a wall): the creatures fighting one target are its pack. They take turns (two winding up at it at once, three in
    // melee - the rest circle a few yards out, waiting their turn), space their hits into a beat, surround it, follow one
    // another's openers (a combo), cut off its escape, read its habits, follow a leader and lose their nerve. How much of
    // that a creature does is its cunning: humanoids most, pack hunters flank, the mindless (undead, elementals,
    // mechanicals) just press in; elites and dungeons coordinate best, plain world creatures barely ----
    namespace
    {
        constexpr uint32 MOB_TOKENS = 2;            // winding up at one target at once (a tank; anyone else: one)
        constexpr uint32 MOB_ENGAGED = 3;           // in melee with one target at once - the rest circle, waiting their turn
                                                    // (a tank; anyone else: two)
        constexpr uint32 MOB_BEAT = 450;            // ms at least between two attacks landing on one target
        constexpr uint32 MOB_GATE_MAX = 1500;       // a creature held back this long at most at a time
        constexpr uint32 MOB_TURN_HITS = 2;         // attacks in a turn ...
        constexpr uint32 MOB_TURN_MIN = 2500;       // ... (and this long at least) ...
        constexpr uint32 MOB_TURN_MAX = 6000;       // ... or this long: then it steps back, if another one waits
        constexpr uint32 MOB_THINK = 400;           // a creature's place thought over this often
        constexpr float MOB_RANGE = 40.f;           // a pack: the creatures fighting the same target within this
        constexpr uint32 MOB_COMBO_GAP = 500;      // a follow-up lands this long after its opener (a beat's worth: readable)
        constexpr uint32 MOB_PUNISH_MS = 4000;      // after you Tumble (its 5 sec cooldown): the pack presses this long
        constexpr uint32 MOB_HOLD_MAX = 2500;       // your Tumble ready and you use it a lot: held back this long at most
        constexpr uint32 MOB_SHAKEN_MS = 6000;      // its leader fallen, or two of it fallen fast: it hesitates this long
        constexpr uint32 MOB_KICK_EVERY = 8000;     // a cast of yours bashed at most this often by one creature
        constexpr float MOB_WALL = 8.f;             // a wall this near you: the pack herds you toward it
        constexpr uint32 MOB_STANDOFF_POINT = 0x4D4F42;
        constexpr uint32 MOB_TURN_GAP = 900;        // turns change one at a time, this far apart
        constexpr uint32 MOB_WINDED_MS = 4000;      // a creature winded by a long chase: this long ...
        constexpr int32 MOB_WINDED_SLOW = 35;       // ... this much slower
        constexpr uint32 MOB_LEAVING = 1500;
        constexpr uint32 MOB_MANAGED_MS = 1500;     // a member its pack hasn't placed this long fights on its own again
        // a waiting one follows you and stays near (past the hitboxes): the chase closes in once it is past MAX and stops
        // at TOL - just out of melee (5 yards at least: 6.5 from your middle); it NEVER backs away
        constexpr float MOB_HOVER_MIN = 0.f, MOB_HOVER_TOL = 3.5f, MOB_HOVER_MAX = 5.f;        // one whose turn ended keeps its place this long at most, while in reach    // the point movement's id: a waiting one's spot

        enum class MobRole : uint8 { Bruiser, Skirmisher, Ranged, Shield };
        struct MobProfile
        {
            MobRole role = MobRole::Bruiser;
            float cunning = 0.f;
            bool mindless = false, packHunter = false, fleesHurt = false, elite = false;
        };
        // a creature's own place in its pack (s_lock)
        struct MobMember
        {
            ObjectGuid victim;
            uint64 nextThink = 0;
            uint64 calledAt = 0;                    // called in to melee (0: waiting its turn)
            uint64 leftAt = 0;                      // its turn ended then (it walks out: its place stays taken a moment)
            uint32 chaseMs = 0;                     // chasing its target out of reach this long (it tires: Vigor)
            uint64 thoughtAt = 0;                   // its pack last placed it then (none for a while: it fights on its own)
            uint32 turnHits = 0;
            uint64 waitingSince = 0;
            uint64 holdSince = 0;                   // held back while your Tumble is ready
            uint64 lastKick = 0;
            bool fled = false;
            int8 told = -1;                         // the chase last told: 0 standing off, 1 in melee
            float toldAngle = 0.f;                  // (the world's way round its target it was sent)
            uint64 toldAt = 0;
            bool angled = false;                    // its chase holds an angle to your facing (on its way round to its place)
        };
        // a target's pack (s_lock)
        struct MobPack
        {
            uint64 seen = 0, rotateAt = 0, wallAt = 0, habitAt = 0;
            uint64 turnAt = 0;                      // its last turn change: one at a time
            bool othersWait = false;                // melee ones wait their turn (a turn that's over ends)
            ObjectGuid leader;
            float cunning = 0.f;                    // its most cunning member's
            uint64 shakenUntil = 0, shakenAgain = 0, punishUntil = 0;
            std::vector<uint64> deaths;
            ObjectGuid comboBy;                     // the follow-up it was told to make, and when it lands
            uint64 comboLandAt = 0;
            uint8 comboKind = 0;
            float guard = 0.f, tumbles = 0.f;       // your habits: the share of its attacks you guard, your Tumbles lately
            bool wall = false;
            float wallAngle = 0.f;                  // the world's way to it from you
            uint64 lastLand = 0;
            ObjectGuid lastLander;
            NikoCraftTelegraph::MobStats stats;
            std::deque<std::pair<uint64, float>> facings;   // its target's facing lately (a creature sees it a moment late)
        };

        // its target's facing as it was `ago` ms back (the oldest kept, if none that old)
        float SeenFacing(MobPack const& pack, uint64 now, uint32 ago, float current)
        {
            float seen = pack.facings.empty() ? current : pack.facings.front().second;
            for (auto it = pack.facings.rbegin(); it != pack.facings.rend(); ++it)
                if (it->first + ago <= now)
                {
                    seen = it->second;
                    break;
                }
            return seen;
        }
        // a creature's reaction: your facing as it was this long ago (650-1150 ms, each its own) ...
        uint32 MobReaction(ObjectGuid g)
        {
            return 650 + uint32((uint64(g.GetCounter()) * 2654435761ull) % 500);
        }

        // ... and its place round you thought over this often at most (1.8-2.8 sec): in place, it stays as you turn
        uint32 MobCommit(ObjectGuid g)
        {
            return 1800 + uint32((uint64(g.GetCounter()) * 40503ull) % 1000);
        }

        // a target with nothing to guard with (no shield, no parry guard) - a caster, a damage dealer: fewer at once a
        // fight mob mentality runs: one with a player or a player's own (its bots, its pets) - never one with an NPC
        bool PlayerSide(Unit const* u)
        {
            return u && (u->IsPlayer() || u->IsNPCBotOrPet() || u->GetCharmerOrOwnerPlayerOrPlayerItself());
        }

        bool Tanks(Unit const* victim)
        {
            return victim && NikoCraftTanking::KindOf(victim) != NikoCraftTanking::Guard::None;
        }

        std::unordered_map<ObjectGuid, MobProfile> s_mobProfiles;
        std::unordered_map<ObjectGuid, MobMember> s_mobMembers;
        std::unordered_map<ObjectGuid, MobPack> s_packs;
        std::unordered_map<ObjectGuid, float> s_mobCunningForTest;

        bool Roll(float chance)
        {
            return frand(0.f, 1.f) < chance;
        }

        float AngleGap(float a, float b)
        {
            float d = std::fmod(std::fabs(a - b), 2.f * float(M_PI));
            return d > float(M_PI) ? 2.f * float(M_PI) - d : d;
        }

        // what kind of fighter it is (s_lock)
        MobProfile const& Profile(Creature const* c)
        {
            auto const it = s_mobProfiles.find(c->GetGUID());
            if (it != s_mobProfiles.end())
                return it->second;
            MobProfile p;
            CreatureTemplate const* t = c->GetCreatureTemplate();
            uint32 const type = c->GetCreatureType();
            p.elite = t->rank != CREATURE_ELITE_NORMAL;
            p.mindless = type == CREATURE_TYPE_UNDEAD || type == CREATURE_TYPE_ELEMENTAL || type == CREATURE_TYPE_MECHANICAL;
            p.packHunter = type == CREATURE_TYPE_BEAST && (t->family == CREATURE_FAMILY_WOLF || t->family == CREATURE_FAMILY_CAT ||
                t->family == CREATURE_FAMILY_RAPTOR || t->family == CREATURE_FAMILY_HYENA);
            float const base = p.mindless ? 0.2f : type == CREATURE_TYPE_HUMANOID ? 1.f : p.packHunter ? 0.9f :
                (type == CREATURE_TYPE_DEMON || type == CREATURE_TYPE_DRAGONKIN || type == CREATURE_TYPE_GIANT) ? 0.8f :
                type == CREATURE_TYPE_BEAST ? 0.6f : 0.5f;
            float const place = c->GetMap()->IsDungeon() ? 1.f : p.elite ? 0.85f : 0.45f;
            p.cunning = base * place;
            auto const forced = s_mobCunningForTest.find(c->GetGUID());
            if (forced != s_mobCunningForTest.end())
                p.cunning = forced->second;
            p.fleesHurt = !p.mindless && !p.elite && (type == CREATURE_TYPE_BEAST || type == CREATURE_TYPE_HUMANOID);
            // its role: a shield in its off hand guards the casters; a rogue or a pack hunter flanks; a mage stands back (its
            // own AI keeps its distance)
            uint32 const offhand = c->GetUInt32Value(UNIT_VIRTUAL_ITEM_SLOT_ID + 1);
            ItemTemplate const* oh = offhand ? sObjectMgr->GetItemTemplate(offhand) : nullptr;
            if (oh && oh->InventoryType == INVTYPE_SHIELD)
                p.role = MobRole::Shield;
            else if (t->unit_class == UNIT_CLASS_MAGE)
                p.role = MobRole::Ranged;
            else if (t->unit_class == UNIT_CLASS_ROGUE || p.packHunter)
                p.role = MobRole::Skirmisher;
            return s_mobProfiles[c->GetGUID()] = p;
        }

        // the creatures fighting `victim` now (ones that telegraph, not bosses) - in its map's thread
        std::vector<Creature*> PackOf(Unit* victim)
        {
            std::vector<Creature*> out;
            for (Unit* u : victim->getAttackers())
                if (Creature* c = u ? u->ToCreature() : nullptr)
                    if (c->IsAlive() && c->IsInCombat() && c->GetVictim() == victim && Telegraphs(c) && !BossLike(c) &&
                        c->GetMap() == victim->GetMap() && c->GetExactDist2d(victim) < MOB_RANGE)
                        out.push_back(c);
            std::sort(out.begin(), out.end(), [](Creature const* a, Creature const* b) { return a->GetGUID() < b->GetGUID(); });
            return out;
        }

        // its pack places it now: it thought with its pack lately (one that fell out of its pack - its target out of
        // range, its target someone else - fights as it would without one, never held waiting)
        bool Managed(MobMember const& mm, uint64 now)
        {
            return mm.thoughtAt && now - mm.thoughtAt < MOB_MANAGED_MS;
        }

        // its turn is over (it has had its hits, or long enough)
        bool TurnDue(MobMember const& mm, uint64 now)
        {
            return mm.calledAt && ((mm.turnHits >= MOB_TURN_HITS && now - mm.calledAt > MOB_TURN_MIN) || now - mm.calledAt > MOB_TURN_MAX);
        }

        bool Chasing(Creature const* c)
        {
            return c->GetMotionMaster()->GetCurrentMovementGeneratorType() == CHASE_MOTION_TYPE;
        }

        // one of the pack's melee fighters (s_lock): not a caster - chasing, or standing off where its pack sent it, or
        // called in (mid-leap, mid-move: still its turn)
        bool MeleeMember(Creature const* c, MobProfile const& p, MobMember const& mm)
        {
            return p.role != MobRole::Ranged && (Chasing(c) || mm.calledAt || mm.told == 0);
        }

        // a swing's wind-up (as InterceptMelee works it out)
        uint32 SwingWindUp(Unit const* attacker, uint8 kind)
        {
            uint32 w = std::clamp<uint32>(attacker->GetAttackTime(BASE_ATTACK) * s_swingPace / 100 * s_meleePct / 100, MIN_MELEE_WINDUP,
                MAX_MELEE_WINDUP);
            if (kind == SWING_HEAVY)
                w += HEAVY_EXTRA;
            else if (kind == SWING_CRUSHING)
                w = std::max(CRUSHING_WINDUP, w + HEAVY_EXTRA);
            return w;
        }

        // a wall near `victim` (a rock, a ridge, a building: the first thing in the way, or the ground falling away): the
        // world's way to the nearest within MOB_WALL
        bool WallNear(Unit* victim, float& angle)
        {
            float best = MOB_WALL;
            for (int i = 0; i < 12; ++i)
            {
                float const a = 2.f * float(M_PI) * float(i) / 12.f;
                Position to = victim->GetPosition();
                victim->MovePositionToFirstCollision(to, MOB_WALL + 1.f, a - victim->GetOrientation());
                float const d = victim->GetExactDist2d(&to);
                if (d < best)
                {
                    best = d;
                    angle = a;
                }
            }
            return best < MOB_WALL;
        }

        // the way `unit` is moving (the world's), and how fast - false: standing
        bool Heading(Unit const* unit, float& angle, float& speed)
        {
            uint32 const flags = unit->GetUnitMovementFlags();
            float x = 0.f, y = 0.f;
            if (flags & MOVEMENTFLAG_FORWARD)
                x += 1.f;
            if (flags & MOVEMENTFLAG_BACKWARD)
                x -= 1.f;
            if (flags & MOVEMENTFLAG_STRAFE_LEFT)
                y += 1.f;
            if (flags & MOVEMENTFLAG_STRAFE_RIGHT)
                y -= 1.f;
            if (x == 0.f && y == 0.f)
            {
                if (!unit->IsPlayer() && unit->isMoving())
                    x = 1.f;
                else
                    return false;
            }
            angle = Position::NormalizeOrientation(unit->GetOrientation() + std::atan2(y, x));
            speed = unit->GetSpeed((flags & MOVEMENTFLAG_WALKING) ? MOVE_WALK : (x < 0.f ? MOVE_RUN_BACK : MOVE_RUN));
            return true;
        }

        struct MobGate
        {
            uint32 delay = 0;                       // held back this long (0: it goes)
            uint8 kind = 0xFF;                      // its swing's kind (0xFF: its own pick)
            bool interrupts = false;                // it cuts short a cast it lands on
        };

        // may `attacker` start an attack at `victim` now (landing `windUp` from now)? - its pack's turn-taking, the beat,
        // the combo it was told to make, the habits it read
        MobGate GateAttack(Creature* attacker, Unit* victim, uint32 windUp, bool spell)
        {
            MobGate g;
            if (!s_mob || !attacker || !victim || BossLike(attacker) || !PlayerSide(victim))
                return g;
            uint64 const now = Now();
            std::lock_guard<std::mutex> guard(s_lock);
            MobProfile const& prof = Profile(attacker);
            auto const pit = s_packs.find(victim->GetGUID());
            if (pit == s_packs.end())
                return g;                           // no pack yet (its first update makes it)
            MobPack& pack = pit->second;
            MobMember& me = s_mobMembers[attacker->GetGUID()];
            uint64 const land = now + windUp;
            // the follow-up it was told to make: early - wait for its moment; on time - it goes, whatever else is up
            if (!spell && pack.comboBy == attacker->GetGUID() && pack.comboLandAt)
            {
                uint64 const comboLand = now + SwingWindUp(attacker, pack.comboKind);
                if (comboLand + 60 < pack.comboLandAt)
                {
                    g.delay = uint32(std::min<uint64>(pack.comboLandAt - comboLand, MOB_GATE_MAX));
                    return g;
                }
                if (comboLand <= pack.comboLandAt + 900)
                {
                    g.kind = pack.comboKind;
                    ++pack.stats.combos;
                    pack.comboBy.Clear();
                    pack.comboLandAt = 0;
                    return g;
                }
                pack.comboBy.Clear();               // missed its moment
                pack.comboLandAt = 0;
                ++pack.stats.comboLost;
            }
            // its turn over and others waiting: no new swing - it steps back between swings
            if (pack.othersWait && Managed(me, now) && TurnDue(me, now))
            {
                g.delay = 400;
                ++pack.stats.waits;
                return g;
            }
            // waiting its turn: no attack (in reach still, it swung - and a wind-up kept it from walking out)
            if (me.told == 0 && !me.calledAt && Managed(me, now))
            {
                g.delay = 600;
                ++pack.stats.waits;
                return g;
            }
            // the others winding up at it, and when theirs land (a Flurry's strikes: to its last)
            uint32 winding = 0;
            uint64 firstEnd = UINT64_MAX;
            std::vector<uint64> lands;
            for (auto const& [caster, t] : s_active)
            {
                if (caster == attacker->GetGUID() || t.target != victim->GetGUID() || t.resolved)
                    continue;
                uint64 const last = t.endsAt + (t.swing && t.kind == SWING_FLURRY ? FLURRY_GAP * (FLURRY_HITS - 1) : 0);
                if (last <= now)
                    continue;
                ++winding;
                firstEnd = std::min(firstEnd, last);
                lands.push_back(t.endsAt);
                if (last != t.endsAt)
                    lands.push_back(last);
            }
            uint32 tokens = Tanks(victim) ? MOB_TOKENS : 1;     // one winding up at a time at someone who can't guard
            if (now < pack.punishUntil)
                ++tokens;                           // your dodge is down: they press
            if (now < pack.shakenUntil)
                tokens = 1;                         // shaken: one at a time
            if (winding >= tokens)
            {
                g.delay = uint32(std::clamp<int64>(int64(firstEnd + MOB_BEAT) - int64(now), 150, MOB_GATE_MAX));
                ++pack.stats.gated;
                return g;
            }
            // a follow-up called: its moment is taken (an other's swing landed on it, 11 ms apart)
            if (pack.comboLandAt && pack.comboBy != attacker->GetGUID() && pack.comboLandAt + MOB_BEAT > now)
                lands.push_back(pack.comboLandAt);
            // the beat: not landing within MOB_BEAT of another
            int64 push = 0;
            for (int pass = 0; pass < 3; ++pass)
            {
                bool moved = false;
                for (uint64 l : lands)
                {
                    int64 const d = int64(land) + push - int64(l);
                    if (std::llabs(d) < int64(MOB_BEAT))
                    {
                        push += int64(MOB_BEAT) - d;
                        moved = true;
                    }
                }
                if (!moved)
                    break;
            }
            if (push > 0)
            {
                g.delay = uint32(std::min<int64>(push, MOB_GATE_MAX));
                ++pack.stats.gated;
                return g;
            }
            // shaken: it hesitates
            if (now < pack.shakenUntil && Roll(0.5f))
            {
                g.delay = urand(300, 700);
                return g;
            }
            // you use Tumble a lot and it's ready now: it waits you out (a little), then strikes when it's down
            if (!spell && !prof.mindless && pack.tumbles >= 2.f && !victim->HasSpellCooldown(SPELL_TUMBLE) && Roll(prof.cunning))
            {
                if (!me.holdSince)
                    me.holdSince = now;
                if (now - me.holdSince < MOB_HOLD_MAX)
                {
                    g.delay = urand(500, 900);
                    ++pack.stats.holds;
                    return g;
                }
            }
            me.holdSince = 0;
            pack.stats.maxWinding = std::max(pack.stats.maxWinding, winding + 1);
            if (spell)
                return g;
            // habits: you guard a lot - a Heavy Blow (it drains a guard most); your dodge just went - a Heavy Blow while
            // it's down; you're casting - a blow that cuts it short
            if (!prof.mindless && now < pack.punishUntil && Roll(prof.cunning))
            {
                g.kind = SWING_HEAVY;
                ++pack.stats.punishes;
            }
            else if (!prof.mindless && pack.guard > 0.5f && Roll(prof.cunning * 0.6f))
            {
                g.kind = SWING_HEAVY;
                ++pack.stats.guardBreaks;
            }
            if (!prof.mindless && prof.cunning >= 0.5f && victim->IsNonMeleeSpellCast(false, false, true))
                g.interrupts = true;
            return g;
        }

        // an attack began: an opener (a Flurry, a Heavy Blow, a spell that roots, knocks back or stops) - another of the
        // pack follows it, from behind if it can (a combo: the leader's call; pack hunters flank of themselves)
        void MobStarted(Creature* attacker, Unit* victim, uint8 kind, uint64 endsAt, bool control)
        {
            if (!s_mob || !attacker || !victim || !(kind == SWING_FLURRY || kind == SWING_HEAVY || control))
                return;
            std::vector<Creature*> const members = PackOf(victim);
            if (members.size() < 2)
                return;
            uint64 const now = Now();
            Creature* follower = nullptr;
            uint8 followKind = SWING_LIGHT;
            uint64 landAt = 0;
            {
                std::lock_guard<std::mutex> guard(s_lock);
                auto const pit = s_packs.find(victim->GetGUID());
                if (pit == s_packs.end() || (pit->second.comboLandAt && pit->second.comboLandAt > now))
                    return;
                MobPack& pack = pit->second;
                MobProfile const prof = Profile(attacker);
                if (prof.mindless)
                    return;
                Creature const* leader = nullptr;
                for (Creature* m : members)
                    if (m->GetGUID() == pack.leader)
                        leader = m;
                float const lead = leader ? Profile(leader).cunning : 0.f;
                bool const called = lead >= 0.5f || (prof.packHunter && prof.cunning >= 0.35f);
                if (!called || !Roll(std::max(lead, prof.cunning)))
                    return;
                // the follower: one in melee, not the opener, the furthest round to its back
                float best = -1.f;
                uint64 const openerLast = endsAt + (kind == SWING_FLURRY ? FLURRY_GAP * (FLURRY_HITS - 1) : 0);
                for (Creature* m : members)
                {
                    auto const mit = s_mobMembers.find(m->GetGUID());
                    auto const act = s_active.find(m->GetGUID());
                    auto const rit = s_rhythm.find(m->GetGUID());
                    if (m == attacker || Profile(m).mindless || Profile(m).role == MobRole::Ranged || mit == s_mobMembers.end() ||
                        !mit->second.calledAt || !m->IsWithinMeleeRange(victim, 2.f) || m->HasUnitState(UNIT_STATE_CASTING) ||
                        (act != s_active.end() && !act->second.resolved && act->second.endsAt > now) ||
                        (rit != s_rhythm.end() && rit->second.restUntil + SwingWindUp(m, SWING_LIGHT) > openerLast + MOB_COMBO_GAP))
                        continue;
                    float const round = std::fabs(Position::NormalizeOrientation(victim->GetRelativeAngle(m) + float(M_PI)) - float(M_PI));
                    if (round > best)
                    {
                        best = round;
                        follower = m;
                    }
                }
                if (!follower)
                    return;
                followKind = best > 1.6f ? SWING_HEAVY : SWING_LIGHT;    // from behind: a heavy one (no guard covers your back)
                uint64 const openerEnd = endsAt + (kind == SWING_FLURRY ? FLURRY_GAP * (FLURRY_HITS - 1) : 0);
                landAt = openerEnd + MOB_COMBO_GAP;
                // a beat from the others' swings already winding up at it
                std::vector<uint64> others;
                for (auto const& [caster, t] : s_active)
                {
                    if (caster == attacker->GetGUID() || caster == follower->GetGUID() || t.target != victim->GetGUID() || t.resolved)
                        continue;
                    others.push_back(t.endsAt);
                    if (t.swing && t.kind == SWING_FLURRY)
                        others.push_back(t.endsAt + FLURRY_GAP * (FLURRY_HITS - 1));
                }
                for (int pass = 0; pass < 3; ++pass)
                {
                    bool moved = false;
                    for (uint64 l : others)
                        if (std::llabs(int64(landAt) - int64(l)) < int64(MOB_BEAT))
                        {
                            landAt = l + MOB_BEAT;
                            moved = true;
                        }
                    if (!moved)
                        break;
                }
                pack.comboBy = follower->GetGUID();
                pack.comboLandAt = landAt;
                pack.comboKind = followKind;
                ++pack.stats.comboCalls;
                if (best > 1.6f)
                    ++pack.stats.comboFromBehind;
            }
            // its swing called for its moment (its swing timer up then: its AI swings as soon as it can)
            uint32 const windUp = SwingWindUp(follower, followKind);
            int64 const startIn = int64(landAt) - int64(windUp) - int64(now) - 60;
            ObjectGuid const fg = follower->GetGUID();
            ObjectGuid const vg = victim->GetGUID();
            follower->m_Events.AddEventAtOffset([follower, fg, vg]() {
                bool const able = follower->IsAlive() && follower->IsInCombat() && !follower->HasUnitState(UNIT_STATE_CASTING) &&
                    follower->GetVictim() && follower->GetVictim()->GetGUID() == vg;
                {
                    std::lock_guard<std::mutex> guard(s_lock);
                    auto const pit = s_packs.find(vg);
                    if (pit == s_packs.end() || pit->second.comboBy != fg)
                        return;
                    if (!able)
                    {
                        pit->second.comboBy.Clear();
                        pit->second.comboLandAt = 0;
                        ++pit->second.stats.comboLost;
                        return;
                    }
                }
                follower->setAttackTimer(BASE_ATTACK, 0);
            }, Milliseconds(std::max<int64>(startIn, 1)));
        }

        // a creature in a fight, every MOB_THINK: its pack's turns, its place round the target, its nerve
        void MobThink(Creature* creature)
        {
            Unit* victim = creature->GetVictim();
            if (!victim || !victim->IsInWorld())
                return;
            uint64 const now = Now();
            std::vector<Creature*> const members = PackOf(victim);
            bool const npcFight = !PlayerSide(victim);
            if (npcFight || std::find(members.begin(), members.end(), creature) == members.end())
            {
                // out of its pack (its target far, or someone else's now): what its pack told it no longer holds - it
                // fights as it would without one (one left waiting stood idle in combat, attacking no one)
                bool released = false;
                {
                    std::lock_guard<std::mutex> guard(s_lock);
                    auto const it = s_mobMembers.find(creature->GetGUID());
                    if (it != s_mobMembers.end() && (it->second.told >= 0 || it->second.calledAt))
                    {
                        it->second = MobMember();
                        released = true;
                    }
                }
                MovementGeneratorType const motion = creature->GetMotionMaster()->GetCurrentMovementGeneratorType();
                if (released && (motion == IDLE_MOTION_TYPE || motion == POINT_MOTION_TYPE || (npcFight && motion == CHASE_MOTION_TYPE)) &&
                    !creature->HasUnitState(UNIT_STATE_ROOT))
                    creature->GetMotionMaster()->MoveChase(victim);   // (a plain chase: not a hover a few yards out)
                return;
            }
            // what it decides, done after the lock (it touches the world)
            struct Act
            {
                bool chase = false, standoff = false, face = false, hover = false, angled = false;
                std::optional<ChaseRange> range;
                float angle = 0.f, spotX = 0.f, spotY = 0.f;
                Creature* leaderAura = nullptr;
                bool flee = false, desperate = false, kick = false, winded = false;
            } act;
            float const hp = creature->GetHealthPct();
            {
                std::lock_guard<std::mutex> guard(s_lock);
                MobMember& me = s_mobMembers[creature->GetGUID()];
                if (now < me.nextThink)
                    return;
                me.nextThink = now + MOB_THINK;
                if (me.victim != victim->GetGUID())
                {
                    me = MobMember();
                    me.victim = victim->GetGUID();
                    me.waitingSince = now;
                    me.nextThink = now + MOB_THINK;
                }
                me.thoughtAt = now;
                MobPack& pack = s_packs[victim->GetGUID()];
                pack.seen = now;
                if (pack.facings.empty() || now - pack.facings.back().first >= 100)
                    pack.facings.emplace_back(now, victim->GetOrientation());
                while (pack.facings.size() > 2 && now - pack.facings.front().first > 3000)
                    pack.facings.pop_front();
                MobProfile const prof = Profile(creature);
                // the pack's own upkeep (once a while, by whoever thinks then): its leader, its turns, the wall, the habits
                if (now >= pack.rotateAt)
                {
                    pack.rotateAt = now + 300;
                    Creature* best = nullptr;
                    pack.cunning = 0.f;
                    for (Creature* m : members)
                    {
                        MobProfile const& p = Profile(m);
                        pack.cunning = std::max(pack.cunning, p.cunning);
                        if (p.mindless)
                            continue;
                        auto const rank = [](Creature const* c) { return c->GetCreatureTemplate()->rank; };
                        if (!best || rank(m) > rank(best) || (rank(m) == rank(best) && (m->GetLevel() > best->GetLevel() ||
                            (m->GetLevel() == best->GetLevel() && m->GetMaxHealth() > best->GetMaxHealth()))))
                            best = m;
                    }
                    pack.leader = best && members.size() >= 2 ? best->GetGUID() : ObjectGuid::Empty;
                    if (best && members.size() >= 2 && Profile(best).cunning >= 0.4f)
                        act.leaderAura = best;
                    // turns: the melee ones that aren't mindless - three in at a time, each for its turn
                    std::vector<std::pair<Creature*, MobMember*>> melee;
                    for (Creature* m : members)
                    {
                        MobProfile const& p = Profile(m);
                        MobMember& mm = s_mobMembers[m->GetGUID()];
                        if (mm.victim != victim->GetGUID())
                        {
                            mm = MobMember();
                            mm.victim = victim->GetGUID();
                            mm.waitingSince = now;
                        }
                        if (!MeleeMember(m, p, mm))
                            continue;
                        // every one takes its turn - the mindless and the plain too (they pressed in all at once); what
                        // cunning brings is the rest (flanking, herding, cutting off, bashing)
                        melee.emplace_back(m, &mm);
                    }
                    uint32 in = 0, leaving = 0;
                    bool waiting = false;
                    for (auto& [m, mm] : melee)
                    {
                        if (mm->calledAt)
                            ++in;
                        else
                        {
                            waiting = true;
                            // just stepped out and still in reach: its place stays taken till it's out (the next one
                            // walking in as it walked out made four, five in melee)
                            if (mm->leftAt && now - mm->leftAt < MOB_LEAVING && m->IsWithinMeleeRange(victim))
                                ++leaving;
                        }
                    }
                    pack.othersWait = waiting;
                    // a turn over ends - one at a time, and between its swings (one ended mid-swing stood in melee till
                    // the swing was done: its walk out can't start during a wind-up)
                    if (waiting && now - pack.turnAt >= MOB_TURN_GAP)
                        for (auto& [m, mm] : melee)
                        {
                            auto const act = s_active.find(m->GetGUID());
                            bool const swinging = m->HasUnitState(UNIT_STATE_CASTING) ||
                                (act != s_active.end() && !act->second.resolved);
                            if (TurnDue(*mm, now) && m->GetGUID() != pack.comboBy && !swinging)
                            {
                                mm->calledAt = 0;   // its turn over: it steps back
                                mm->leftAt = now;
                                mm->waitingSince = now;
                                --in;
                                ++leaving;
                                ++pack.stats.turns;
                                pack.turnAt = now;
                                break;              // one turn change at a time
                            }
                        }
                    uint32 const engagedMax = Tanks(victim) ? MOB_ENGAGED : 2;
                    while (in + leaving < engagedMax)
                    {
                        MobMember* next = nullptr;
                        for (auto& [m, mm] : melee)
                            if (!mm->calledAt && (!next || mm->waitingSince < next->waitingSince))
                                next = mm;
                        if (!next)
                            break;
                        next->calledAt = now;
                        next->turnHits = 0;
                        ++in;
                    }
                    pack.stats.maxEngaged = std::max(pack.stats.maxEngaged, in);
                    if (now >= pack.wallAt)
                    {
                        pack.wallAt = now + 1500;
                        pack.wall = pack.cunning >= 0.7f && WallNear(victim, pack.wallAngle);
                        pack.stats.wall = pack.wall;
                        pack.stats.wallAngle = pack.wallAngle;
                    }
                    if (pack.habitAt)
                        pack.tumbles *= std::exp(-float(now - pack.habitAt) / 15000.f);
                    pack.habitAt = now;
                }
                // its place round the target - in melee for its turn, else circling a few yards out
                if (MeleeMember(creature, prof, me))
                {
                    bool const engaged = me.calledAt != 0;
                    // where the others are placed: the engaged ones by role (bruisers in front, skirmishers round the back,
                    // a shield between you and the casters), the waiting ones spread round
                    std::vector<Creature*> eng, wait, casters;
                    for (Creature* m : members)
                    {
                        MobProfile const& p = Profile(m);
                        MobMember const& mm = s_mobMembers[m->GetGUID()];
                        if (!MeleeMember(m, p, mm))
                        {
                            casters.push_back(m);
                            continue;
                        }
                        (mm.calledAt ? eng : wait).push_back(m);
                    }
                    float rel = 0.f;
                    // your facing as this one sees it: a moment late (not the instant you turn)
                    float const facing = SeenFacing(pack, now, MobReaction(creature->GetGUID()), victim->GetOrientation());
                    if (engaged)
                    {
                        std::stable_sort(eng.begin(), eng.end(), [](Creature const* a, Creature const* b) {
                            return int(Profile(a).role == MobRole::Skirmisher) < int(Profile(b).role == MobRole::Skirmisher);
                        });
                        size_t const k = size_t(std::find(eng.begin(), eng.end(), creature) - eng.begin());
                        size_t const n = std::max<size_t>(eng.size(), 1);
                        static float const around[3][3] = { { 0.f, 0.f, 0.f }, { 0.f, float(M_PI), 0.f }, { 0.f, 2.2f, -2.2f } };
                        rel = around[std::min<size_t>(n, 3) - 1][std::min<size_t>(k, 2)];
                        bool flank = false;
                        // you guard a lot: they come at your sides (a guard covers your front)
                        if (pack.guard > 0.5f && prof.cunning >= 0.5f)
                        {
                            rel += rel >= 0.f ? 1.4f : -1.4f;
                            flank = true;
                        }
                        // a shield: between you and the casters
                        if (prof.role == MobRole::Shield && !casters.empty())
                        {
                            float cx = 0.f, cy = 0.f;
                            for (Creature* c : casters)
                            {
                                cx += c->GetPositionX();
                                cy += c->GetPositionY();
                            }
                            cx /= float(casters.size());
                            cy /= float(casters.size());
                            rel = victim->GetAngle(cx, cy) - facing;
                        }
                        // herding: they come from the side away from the wall, so your way out is toward it
                        if (pack.wall && eng.size() >= 2 && prof.cunning >= 0.7f)
                        {
                            static float const spread[3] = { 0.f, 0.8f, -0.8f };
                            rel = pack.wallAngle + float(M_PI) + spread[std::min<size_t>(k, 2)] - facing;
                            ++pack.stats.herds;
                        }
                        // cutting off your escape: a skirmisher goes for the way you're running (your back turned: you
                        // run from them), and right after your Tumble
                        float runAngle = 0.f, runSpeed = 0.f;
                        if (prof.role == MobRole::Skirmisher && prof.cunning >= 0.5f &&
                            (now < pack.punishUntil || (Heading(victim, runAngle, runSpeed) && runSpeed > 3.f &&
                             AngleGap(runAngle, victim->GetAngle(creature)) > 1.6f)))
                        {
                            rel = (runSpeed > 0.f ? runAngle : facing) - facing;
                            ++pack.stats.intercepts;
                        }
                        if (std::fabs(Position::NormalizeOrientation(rel + float(M_PI)) - float(M_PI)) > 1.6f || flank)
                            ++pack.stats.flanks;
                    }
                    else
                    {
                        size_t const k = size_t(std::find(wait.begin(), wait.end(), creature) - wait.begin());
                        rel = float(M_PI) * (2.f * float(k) + 1.f) / float(std::max<size_t>(wait.size(), 1));
                    }
                    rel = Position::NormalizeOrientation(rel);
                    int8 const mode = engaged ? 1 : 0;
                    uint32 const commit = MobCommit(creature->GetGUID());
                    if (engaged)
                    {
                        // its place: the world's way round you it wants, from your facing as it saw it - it goes round
                        // there (a chase at that angle to you), and once there it stays where it is as you turn (a plain
                        // chase); it thinks its place over only now and then
                        float const want = Position::NormalizeOrientation(facing + rel);
                        bool const placed = AngleGap(want, victim->GetAngle(creature)) <= 0.5f;
                        if (mode != me.told || !Chasing(creature) || (!me.angled && !placed && now - me.toldAt >= commit))
                        {
                            me.told = mode;
                            me.toldAngle = want;
                            me.toldAt = now;
                            me.angled = !placed;
                            act.chase = true;
                            act.angled = !placed;
                            act.angle = Position::NormalizeOrientation(want - victim->GetOrientation());
                        }
                        else if (me.angled && (placed || now - me.toldAt > 4000))
                        {
                            me.angled = false;      // there (or long enough on the way): no more following your facing
                            act.chase = true;
                            act.angled = false;
                        }
                    }
                    else
                    {
                        // waiting: it follows you and stays near, just out of reach on its own side of you, clear of
                        // the others, facing you - a chase that only ever closes in and stops short of reach. Never a
                        // step back: one just off its turn, or one you walk up to, stays where it is
                        float bearing = victim->GetAngle(creature);
                        for (Creature* o : members)
                        {
                            if (o == creature)
                                continue;
                            float const gap = Position::NormalizeOrientation(bearing - victim->GetAngle(o) + float(M_PI)) - float(M_PI);
                            if (std::fabs(gap) < 0.5f)
                                bearing += (gap >= 0.f ? 1.f : -1.f) * (0.5f - std::fabs(gap));
                        }
                        // crowded: the others make room - it moves round (a chase at an angle to you, till it's there);
                        // else it keeps its way round you as you turn (an angle to your facing swung it round with every turn)
                        bool const crowded = AngleGap(bearing, victim->GetAngle(creature)) > 0.3f;
                        float const hoverAngle = Position::NormalizeOrientation(bearing - victim->GetOrientation());
                        if (creature->HasUnitState(UNIT_STATE_CASTING))
                        {
                            if (mode != me.told)
                            {
                                me.told = mode;     // waiting from now (no attack) - its following starts once its swing ends
                                me.toldAngle = rel;
                                me.toldAt = 0;
                            }
                        }
                        else if (mode != me.told || !Chasing(creature) || (crowded && !me.angled && now - me.toldAt > commit))
                        {
                            me.told = mode;
                            me.toldAngle = bearing;
                            me.toldAt = now;
                            me.angled = crowded;
                            act.hover = true;
                            act.angled = crowded;
                            act.angle = hoverAngle;
                        }
                        else if (me.angled && (!crowded || now - me.toldAt > 4000))
                        {
                            me.angled = false;
                            act.hover = true;
                            act.angled = false;
                        }
                    }
                }
                // its nerve: badly hurt, it runs for help (once); hurt and nowhere to run, or past running: desperate
                if (!prof.mindless && hp <= 20.f && prof.fleesHurt && !me.fled && Roll(0.5f + prof.cunning * 0.4f))
                {
                    me.fled = true;
                    act.flee = true;
                    ++pack.stats.fled;
                }
                else if (!prof.mindless && hp <= 30.f && (me.fled || prof.elite || !prof.fleesHurt))
                    act.desperate = true;
                // enemies tire (sprint and Vigor): a long chase after you, out of reach - it gets winded, an opening.
                // Not the mindless (undead, elementals, machines never tire)
                if (NikoCraftVigor::CreaturesTire() && !prof.mindless)
                {
                    if (!creature->IsWithinMeleeRange(victim) && victim->isMoving() && Chasing(creature) &&
                        !creature->HasAura(NikoCraftVigor::SPELL_WINDED))
                    {
                        me.chaseMs += MOB_THINK;
                        if (me.chaseMs >= NikoCraftVigor::TireMs())
                        {
                            me.chaseMs = 0;
                            act.winded = true;
                            ++pack.stats.winded;
                        }
                    }
                    else if (creature->IsWithinMeleeRange(victim))
                        me.chaseMs = 0;
                }
                // you're casting: a humanoid with a shield bash cuts it short
                if (!prof.mindless && prof.cunning >= 0.5f && me.calledAt && now - me.lastKick > MOB_KICK_EVERY &&
                    MoveOf(creature) == SPELL_SHIELD_BASH && creature->IsWithinMeleeRange(victim) &&
                    victim->IsNonMeleeSpellCast(false, false, true) && Roll(prof.cunning))
                {
                    me.lastKick = now;
                    act.kick = true;
                    ++pack.stats.kicks;
                }
            }
            if (act.leaderAura)
                TimedAura(act.leaderAura, SPELL_PACK_LEADER, 2000);
            MotionMaster* mm = creature->GetMotionMaster();
            MovementGeneratorType const motion = mm->GetCurrentMovementGeneratorType();
            bool const free = motion == CHASE_MOTION_TYPE || motion == POINT_MOTION_TYPE || motion == IDLE_MOTION_TYPE;
            // (an angle to your facing only on its way round to its place: the chase follows your facing every update)
            if (free && act.chase)
            {
                if (act.angled)
                    mm->MoveChase(victim, act.range, ChaseAngle(act.angle, float(M_PI) / 6.f));
                else
                    mm->MoveChase(victim, act.range);
            }
            if (free && act.hover)
            {
                ChaseRange const hover(MOB_HOVER_MIN, MOB_HOVER_TOL, MOB_HOVER_TOL, MOB_HOVER_MAX);
                if (act.angled)
                    mm->MoveChase(victim, hover, ChaseAngle(act.angle, float(M_PI) / 4.f));
                else
                    mm->MoveChase(victim, hover);
            }
            if (free && act.standoff)
            {
                float sz = creature->GetMap()->GetHeight(creature->GetPhaseMask(), act.spotX, act.spotY, victim->GetPositionZ() + 3.f);
                if (sz <= INVALID_HEIGHT)
                    sz = victim->GetPositionZ();
                mm->MovePoint(MOB_STANDOFF_POINT, act.spotX, act.spotY, sz);
            }
            if (act.face && !creature->isMoving())
                creature->SetFacingToObject(victim);
            if (act.flee)
                creature->DoFleeToGetAssistance();
            if (act.desperate)
                TimedAura(creature, SPELL_DESPERATE, 2000);
            if (act.winded)
            {
                TimedAura(creature, NikoCraftVigor::SPELL_WINDED, MOB_WINDED_MS);
                if (Aura* aura = creature->GetAura(NikoCraftVigor::SPELL_WINDED))
                    if (AuraEffect* eff = aura->GetEffect(EFFECT_0))
                        eff->ChangeAmount(-MOB_WINDED_SLOW);
                creature->TextEmote("%s is out of breath!", nullptr);
            }
            if (act.kick && !creature->HasUnitState(UNIT_STATE_CASTING))
                CastMove(creature, victim, SPELL_SHIELD_BASH);
        }

        // a creature of a pack fell: its leader - the pack loses its nerve; two fallen fast - the same
        void MobOnDeath(Creature* dead)
        {
            if (!s_mob || !dead)
                return;
            uint64 const now = Now();
            ObjectGuid victimGuid;
            bool shaken = false;
            {
                std::lock_guard<std::mutex> guard(s_lock);
                auto const mit = s_mobMembers.find(dead->GetGUID());
                if (mit == s_mobMembers.end())
                    return;
                victimGuid = mit->second.victim;
                s_mobMembers.erase(mit);
                auto const pit = s_packs.find(victimGuid);
                if (pit == s_packs.end())
                    return;
                MobPack& pack = pit->second;
                if (pack.comboBy == dead->GetGUID())
                {
                    pack.comboBy.Clear();
                    pack.comboLandAt = 0;
                }
                pack.deaths.push_back(now);
                pack.deaths.erase(std::remove_if(pack.deaths.begin(), pack.deaths.end(), [now](uint64 t) { return now - t > 8000; }),
                    pack.deaths.end());
                bool const leaderFell = pack.leader == dead->GetGUID();
                if ((leaderFell || pack.deaths.size() >= 2) && now >= pack.shakenAgain && pack.cunning >= 0.25f)
                {
                    pack.shakenUntil = now + MOB_SHAKEN_MS;
                    pack.shakenAgain = now + MOB_SHAKEN_MS * 2;
                    pack.leader.Clear();
                    ++pack.stats.shaken;
                    shaken = true;
                }
            }
            if (!shaken)
                return;
            Unit* victim = ObjectAccessor::GetUnit(*dead, victimGuid);
            if (!victim)
                return;
            bool told = false;
            for (Creature* m : PackOf(victim))
            {
                if (m == dead)
                    continue;
                bool mindless;
                {
                    std::lock_guard<std::mutex> guard(s_lock);
                    mindless = Profile(m).mindless;
                }
                if (mindless)
                    continue;
                TimedAura(m, SPELL_SHAKEN, MOB_SHAKEN_MS);
                if (!told)
                {
                    m->TextEmote("%s falters as its pack loses its nerve!", nullptr);
                    told = true;
                }
                // badly hurt and not an elite: it runs
                if (m->GetHealthPct() <= 35.f && m->GetCreatureTemplate()->rank == CREATURE_ELITE_NORMAL && !m->HasUnitState(UNIT_STATE_FLEEING))
                    m->DoFleeToGetAssistance();
            }
        }

        // a swing landed (or was guarded) on `victim`: the beat measured, its turn counted, your habit read
        void MobLanded(Unit const* caster, Unit const* victim, bool guarded)
        {
            if (!s_mob || !caster || !victim)
                return;
            uint64 const now = Now();
            std::lock_guard<std::mutex> guard(s_lock);
            auto const pit = s_packs.find(victim->GetGUID());
            if (pit == s_packs.end())
                return;
            MobPack& pack = pit->second;
            if (pack.lastLand && pack.lastLander != caster->GetGUID())
                pack.stats.minBeat = std::min<uint32>(pack.stats.minBeat, uint32(now - pack.lastLand));
            pack.lastLand = now;
            pack.lastLander = caster->GetGUID();
            ++pack.stats.landed;
            pack.guard = pack.guard * 0.8f + (guarded ? 0.2f : 0.f);
            auto const mit = s_mobMembers.find(caster->GetGUID());
            if (mit != s_mobMembers.end())
                ++mit->second.turnHits;
        }

        // `unit` tumbled: the pack sees its dodge is down - it presses while that lasts
        void MobOnTumble(Unit const* unit)
        {
            if (!s_mob || !unit)
                return;
            std::lock_guard<std::mutex> guard(s_lock);
            auto const pit = s_packs.find(unit->GetGUID());
            if (pit == s_packs.end() || Now() > pit->second.seen + 5000)
                return;
            pit->second.tumbles += 1.f;
            if (pit->second.cunning >= 0.5f)
                pit->second.punishUntil = Now() + MOB_PUNISH_MS;
        }

        // a follow-up it was told to make is coming: its move by creature type waits (it would take the swing's place)
        bool MobWaiting(Creature const* c)
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_mobMembers.find(c->GetGUID());
            return it != s_mobMembers.end() && it->second.told == 0 && !it->second.calledAt && Managed(it->second, Now());
        }

        bool MobComboPending(Creature const* c)
        {
            Unit const* victim = c->GetVictim();
            if (!victim)
                return false;
            std::lock_guard<std::mutex> guard(s_lock);
            auto const pit = s_packs.find(victim->GetGUID());
            return pit != s_packs.end() && pit->second.comboBy == c->GetGUID() && pit->second.comboLandAt + 900 > Now();
        }

        // the creatures long out of a fight forgotten
        void MobTidy()
        {
            uint64 const now = Now();
            std::lock_guard<std::mutex> guard(s_lock);
            if (s_packs.size() > 512)
                for (auto it = s_packs.begin(); it != s_packs.end();)
                    it = now > it->second.seen + 60000 ? s_packs.erase(it) : std::next(it);
            if (s_mobMembers.size() > 4096)
                for (auto it = s_mobMembers.begin(); it != s_mobMembers.end();)
                    it = now > it->second.nextThink + 60000 ? s_mobMembers.erase(it) : std::next(it);
            if (s_mobProfiles.size() > 4096)
                s_mobProfiles.clear();
        }
    }

    // a creature in a fight: its moves' timing kept; a move used here when it isn't swinging (a creature that doesn't melee)
    // - a swinging one uses its move in place of its next swing (InterceptMelee)
    void OnCreatureUpdate(Creature* creature, uint32 /*diff*/)
    {
        // mob mentality: its pack's turns, its place round its target, its nerve
        if (s_enabled && s_mob && creature && creature->IsAlive() && creature->IsInCombat() && Telegraphs(creature) && !BossLike(creature))
        {
            MobThink(creature);
            static std::atomic<uint64> tidyAt{ 0 };
            uint64 const now = Now();
            if (now > tidyAt.load())
            {
                tidyAt = now + 30000;
                MobTidy();
            }
        }
        if (!s_enabled || !s_moves || !s_spells || !creature || !creature->IsAlive() || !creature->IsInCombat() || !Telegraphs(creature) ||
            !MoveOf(creature))
            return;
        uint64 const now = Now();
        {
            std::lock_guard<std::mutex> guard(s_lock);
            Rhythm& r = s_rhythm[creature->GetGUID()];
            if (!r.moveSeen || now - r.moveSeen > MOVE_NEW_FIGHT)
                r.nextMove = now + urand(MOVE_FIRST_MIN, MOVE_FIRST_MAX);      // a new fight: its first a little into it
            r.moveSeen = now;
        }
        if (creature->HasUnitState(UNIT_STATE_CASTING | UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED | UNIT_STATE_FLEEING) ||
            creature->IsNonMeleeSpellCast(false) || CastWaiting(creature) || MobComboPending(creature) || MobWaiting(creature))
            return;
        TryMove(creature, creature->GetVictim());
    }

    void MoveLanded(Unit* caster, uint32 spellId, Position const* dest)
    {
        if (!caster || !caster->IsAlive() || caster->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED))
            return;
        if (spellId == SPELL_STEP_BACK)
        {
            // away from whoever crowds it, as far as the ground allows
            Unit* from = caster->GetVictim();
            float const angle = from ? from->GetAngle(caster) : caster->GetOrientation() + float(M_PI);
            Position to;
            if (HopSpot(caster, angle, to))
                JumpSoon(caster, to, 18.f, 6.f);
            return;
        }
        if (Leaps(spellId) && dest && caster->GetExactDist2d(dest) > 1.f)
            JumpSoon(caster, *dest, 24.f, 7.f);
    }

    bool IsSwing(uint32 spellId)
    {
        return spellId == SPELL_SWING || spellId == SPELL_HEAVY_BLOW || spellId == SPELL_CRUSHING_BLOW || spellId == SPELL_FLURRY;
    }

    namespace
    {
        void TellOverlap(Unit const* caster, std::string const& what)     // s_lock held
        {
            std::string const line = Acore::StringFormat("{} ({}): {}", caster->GetName(), caster->GetEntry(), what);
            if (s_overlapTold.size() < OVERLAP_TOLD)
                s_overlapTold.push_back(line);
            LOG_INFO("server", "NikoCraft attacks at once: {}", line);
        }

        std::string SpellName(SpellInfo const* info)
        {
            return info ? Acore::StringFormat("{} ({})", info->SpellName[0] ? info->SpellName[0] : "?", info->Id) : "?";
        }

        // a creature's harmful spell went off (its cast done): too soon after a swing, or beside a swing's wind-up?
        void WatchSpell(Spell const* spell)
        {
            Unit const* caster = spell->GetCaster();
            SpellInfo const* info = spell->GetSpellInfo();
            if (IsSwing(info->Id) || info->IsPositive() || !Telegraphs(caster) || t_resolving || spell->IsTriggered() ||
                info->HasAttribute(SPELL_ATTR0_ON_NEXT_SWING) || info->HasAttribute(SPELL_ATTR0_ON_NEXT_SWING_NO_DAMAGE))
                return;                                 // (an attack riding the swing - Maul, Cleave - is the swing; a proc -
                                                        // Frost Armor's Chilled, Dazed from behind - no attack)
            Unit const* target = spell->m_targets.GetUnitTarget();
            if (!(target && target != caster) && !spell->m_targets.HasDst() && !spell->m_targets.HasSrc())
                return;                                 // on itself only
            Spell const* generic = caster->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            bool const besideSwing = generic && generic != spell && IsSwing(generic->GetSpellInfo()->Id) &&
                generic->getState() == SPELL_STATE_PREPARING;
            uint64 const now = Now();
            std::lock_guard<std::mutex> guard(s_lock);
            if (!s_record)
                return;
            ++s_attacksSeen;
            AttackWatch& w = s_attackWatch[caster->GetGUID()];
            std::string const what = Acore::StringFormat("its spell {}{}", SpellName(info), spell->IsTriggered() ? " (triggered)" : "");
            if (besideSwing)
            {
                ++s_overlaps;
                ++s_results[caster->GetGUID()].overlaps;
                uint64 swingFrom = 0;
                auto const act = s_active.find(caster->GetGUID());
                if (act != s_active.end() && act->second.swing)
                    swingFrom = act->second.endsAt - act->second.windUp;
                TellOverlap(caster, what + Acore::StringFormat(" went off while it wound up a swing (wound up {} ms ago; the spell's state {}, "
                    "cast time {}, delay {}, telegraphed {}; jumping {})", swingFrom ? int64(now) - int64(swingFrom) : -1, uint32(spell->getState()),
                    spell->GetCastTime(), spell->GetDelayMoment(), act != s_active.end() && act->second.spell == spell,
                    caster->HasUnitState(UNIT_STATE_JUMPING)));
            }
            else if (w.swingAt && now - w.swingAt + OVERLAP_SLACK < s_rest)
            {
                ++s_overlaps;
                ++s_results[caster->GetGUID()].overlaps;
                TellOverlap(caster, Acore::StringFormat("{} went off {} ms after a swing landed", what, now - w.swingAt));
            }
            w.spellAt = now;
            w.spellId = info->Id;
        }
    }

    void ClientTold(Player* player, ObjectGuid object, char what)
    {
        if (!player || !object.IsGameObject() || !IsGroundEntry(object.GetEntry()))
            return;
        std::lock_guard<std::mutex> guard(s_lock);
        // every player: a shape it was told is gone - told again in a moment; one it's shown (again) - not
        std::vector<GoneShape>& gone = s_recentlyGone[player->GetGUID()];
        if (what == 'D' || what == 'O')
        {
            if (gone.size() < 64)
                gone.push_back({ object, Now(), false });
        }
        else if (what == 'C')
            gone.erase(std::remove_if(gone.begin(), gone.end(), [object](GoneShape const& g) { return g.shape == object; }), gone.end());
        std::unordered_set<ObjectGuid>& has = s_clientShapes[player->GetGUID()];
        if (what == 'C')
            has.insert(object);
        else if (what == 'D' || what == 'O')
            has.erase(object);
    }

    bool Telegraphs(Unit const* unit)
    {
        Creature const* creature = unit ? unit->ToCreature() : nullptr;
        if (!creature || !s_enabled || !creature->IsInWorld())
            return false;
        // players are exempt, and so are the bots and everything a player or a bot owns or charms
        if (creature->IsNPCBotOrPet() || creature->IsTrigger() || creature->GetCharmerOrOwnerPlayerOrPlayerItself())
            return false;
        if (Unit const* owner = creature->GetCharmerOrOwner())
            if (owner->IsNPCBotOrPet())
                return false;
        return true;
    }

    bool InterceptMelee(Unit* attacker, Unit* victim, WeaponAttackType attType)
    {
        t_heldUnit = nullptr;
        if (t_resolving || !s_enabled || !s_autoAttacks || !victim || (attType != BASE_ATTACK && attType != OFF_ATTACK) ||
            !Telegraphs(attacker))
            return false;
        if (attacker->HasUnitState(UNIT_STATE_CASTING))
            return true;                                // winding up already (or casting): this swing waits
        // its last attack not over yet - a leap of its own in the air (Romp), a charge, a spell of its still on its way:
        // no wind-up yet (the overlap soak: the next swing wound up mid-leap and landed right after it)
        if (attacker->HasUnitState(UNIT_STATE_JUMPING | UNIT_STATE_CHARGING))
            return true;
        if (Spell const* going = attacker->GetCurrentSpell(CURRENT_GENERIC_SPELL))
            if (going->getState() == SPELL_STATE_DELAYED && !IsSwing(going->GetSpellInfo()->Id))
                return true;
        if (CastWaiting(attacker))
            return true;                                // a spell of its put off till now: it goes first, then this swing
        if (!sSpellMgr->GetSpellInfo(SPELL_SWING))
            return false;
        // now and then its move by creature type in place of this swing (moves by creature type)
        if (Creature* creature = attacker->ToCreature())
            if (!MobComboPending(creature) && !MobWaiting(creature) && TryMove(creature, victim, true))
                return true;
        // its rest after its last attack, kept to the ms (the swing timer alone ran out up to a world tick early: 989 ms
        // between a landing and the next wind-up was measured) - the few ms left, then it swings
        uint64 restLeft = 0;
        {
            uint64 const now = Now();
            std::lock_guard<std::mutex> guard(s_lock);
            auto const rit = s_rhythm.find(attacker->GetGUID());
            if (rit != s_rhythm.end() && rit->second.restUntil > now)
                restLeft = rit->second.restUntil - now;
        }
        if (restLeft)
        {
            Rest(attacker, uint32(restLeft));
            t_heldUnit = attacker;                  // its AI's reset of the swing timer keeps this wait
            t_heldTick = Now();
            return true;
        }
        // its pack's turn (mob mentality): held back for another's, the follow-up it was told to make, a blow that cuts your
        // cast short, a Heavy Blow for your habits
        MobGate mob;
        if (Creature* cr = attacker->ToCreature())
        {
            mob = GateAttack(cr, victim, SwingWindUp(attacker, SWING_LIGHT), false);
            if (mob.delay)
            {
                Rest(attacker, mob.delay);
                t_heldUnit = attacker;              // its AI's reset of the swing timer keeps this wait
                t_heldTick = Now();
                return true;
            }
            if (mob.kind != 0xFF)
                ForceSwing(attacker->GetGUID(), mob.kind);
        }
        // its kind (heavy and light attacks, tank busters, combos)
        uint8 kind = s_variety ? PickKind(attacker) : uint8(SWING_LIGHT);
        if (!sSpellMgr->GetSpellInfo(SpellOfKind(kind)))
            kind = SWING_LIGHT;
        Telegraph t;
        t.spellId = SpellOfKind(kind);
        t.kind = kind;
        t.swing = true;
        t.attType = attType;
        t.target = victim->GetGUID();
        t.mapId = attacker->GetMapId();
        t.instanceId = attacker->GetInstanceId();
        t.shape = Shape::Cone;
        t.x = attacker->GetPositionX();
        t.y = attacker->GetPositionY();
        t.z = attacker->GetPositionZ();
        t.radius = (attacker->GetMeleeRange(victim) + SWING_LEEWAY) * (kind == SWING_HEAVY ? HEAVY_REACH : 1.f);
        t.arc = SWING_ARC;
        t.orientation = attacker->GetAngle(victim);
        t.interrupts = mob.interrupts;
        t.windUp = std::clamp<uint32>(attacker->GetAttackTime(attType) * s_swingPace / 100 * s_meleePct / 100, MIN_MELEE_WINDUP,
            MAX_MELEE_WINDUP);
        if (kind == SWING_HEAVY)
            t.windUp += HEAVY_EXTRA;
        else if (kind == SWING_CRUSHING)
            t.windUp = std::max(CRUSHING_WINDUP, t.windUp + HEAVY_EXTRA);
        t.endsAt = Now() + t.windUp;
        Telegraph earlier;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_active.find(attacker->GetGUID());
            if (it != s_active.end())
                earlier = it->second;
            s_active[attacker->GetGUID()] = t;
            if (s_record)
            {
                NikoCraftTelegraph::Results& r = s_results[attacker->GetGUID()];
                ++r.swingsStarted;
                if (kind == SWING_HEAVY)
                    ++r.heavyBlows;
                else if (kind == SWING_CRUSHING)
                    ++r.crushingBlows;
                else if (kind == SWING_FLURRY)
                    ++r.flurries;
            }
        }
        HideGround(attacker, earlier, false);
        attacker->SetFacingTo(t.orientation);          // it turns to its target as it winds up - then holds
        // (its auras not asked: a creature that swings with a "stunned" flag on - a ghoul's pose - winds up all the same; the
        // overlap soak: its swings came with no warning)
        SpellCastResult const result = attacker->CastSpell(attacker, t.spellId, TriggerCastFlags(TRIGGERED_IGNORE_GCD |
            TRIGGERED_IGNORE_SPELL_AND_CATEGORY_CD | TRIGGERED_IGNORE_POWER_AND_REAGENT_COST | TRIGGERED_IGNORE_CASTER_MOUNTED_OR_ON_VEHICLE |
            TRIGGERED_IGNORE_SET_FACING | TRIGGERED_IGNORE_CASTER_AURAS));
        if (result != SPELL_CAST_OK)
        {
            t_windUpFailed = int32(result);
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_active.find(attacker->GetGUID());
            if (it != s_active.end() && it->second.swing && !it->second.spell)
                s_active.erase(it);
            return false;                               // it couldn't wind up: the swing goes as it would
        }
        {
            std::lock_guard<std::mutex> guard(s_lock);
            AddBeat(attacker->GetGUID(), 'W', t.windUp, std::string(1, "lhcf"[std::min<uint8>(kind, 3)]));
        }
        // its cone on the ground (once the wind-up took: one that never started shows nothing)
        ShowGround(attacker, t);
        bool stale = false;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_active.find(attacker->GetGUID());
            if (it != s_active.end() && it->second.swing && !it->second.resolved)
            {
                it->second.ground = t.ground;
                it->second.groundLength = t.groundLength;
                it->second.groundWait = t.groundWait;
            }
            else
                stale = true;
        }
        if (stale)
        {
            HideGround(attacker, t, false);             // over already
            return true;
        }
        WarnBots(attacker, t);                          // a bot it swings at steps out (if it notices in time)
        if (Creature* cr = attacker->ToCreature())
            MobStarted(cr, victim, kind, t.endsAt, false);     // an opener: another of its pack may follow it
        // a Crushing Blow is called out to everyone near (the game's warning across the middle of the screen)
        if (kind == SWING_CRUSHING)
            attacker->TextEmote("%s readies a Crushing Blow - dodge it!", victim, true);
        // a feint: now and then a Heavy Blow is cut short past its middle - it rests, and swings again after (an uneven
        // rhythm - you read the enemy, not a metronome)
        if (kind == SWING_HEAVY && s_variety && urand(0, 99) < FEINT_CHANCE)
        {
            uint64 const endsAt = t.endsAt;
            attacker->m_Events.AddEventAtOffset([attacker, endsAt]() {
                bool still = false;
                {
                    std::lock_guard<std::mutex> guard(s_lock);
                    auto const it = s_active.find(attacker->GetGUID());
                    still = it != s_active.end() && it->second.swing && !it->second.resolved && it->second.endsAt == endsAt;
                    if (still && s_record)
                        ++s_results[attacker->GetGUID()].feints;
                }
                if (!still)
                    return;
                attacker->InterruptSpell(CURRENT_GENERIC_SPELL, false, true);   // its shape goes (OnFinish)
                Rest(attacker, s_rest);
            }, Milliseconds(t.windUp * 55 / 100));
        }
        return true;
    }

    // one strike of a swing: in its cone (in sight, not tumbling) it lands - a guard up blocks or parries it (not a
    // Crushing Blow: no guard stops one); outside it, a dodge. Tumbling through it (inside, but rolling) or a perfect
    // guard puts the creature off balance the feedback on a player (others nearby see it too - the sounds are the
    // player's): a dodge, a tumble through, a guard, a perfect one
    void Feedback(Unit* victim, uint32 kit)
    {
        if (!victim || !victim->IsPlayer() || !victim->IsInWorld())
            return;
        victim->SendPlaySpellVisual(kit);
        // ... and its word on the screen: d dodged, t tumbled through (a white flash), b guarded, p a perfect guard
        char const code = kit == KIT_FEEDBACK_PERFECT ? 'p' : kit == KIT_FEEDBACK_TUMBLE ? 't' : kit == KIT_FEEDBACK_BLOCK ? 'b' : 'd';
        SendIncoming(victim->ToPlayer(), std::string("F\t") + code);
    }

    uint32 GuardProcEx(Unit const* victim, NikoCraftTanking::Guard kind)
    {
        if (NikoCraftTanking::BlocksAndParries(victim))
            return PROC_EX_PARRY | PROC_EX_BLOCK | PROC_EX_FULL_BLOCK;     // Blade Wall: a block and a parry at once
        return kind == NikoCraftTanking::Guard::Parry ? uint32(PROC_EX_PARRY) : uint32(PROC_EX_BLOCK | PROC_EX_FULL_BLOCK);
    }

    void Strike(Unit* caster, Telegraph const& t, Unit* victim)
    {
        uint32 const pct = SWING_PCT[std::min<uint8>(t.kind, 3)];
        bool const inside = Inside(t, victim) && caster->IsWithinLOSInMap(victim);
        bool const evading = Evading(victim);
        bool const hit = inside && !evading;
        NikoCraftTanking::Guard kind = NikoCraftTanking::Guard::None;
        bool perfect = false;
        bool guardedHit = false;
        uint32 const would = hit ? std::max<uint32>(1, SwingEstimate(caster, victim, t.attType) * pct / 100) : 0;
        if (hit && t.kind != SWING_CRUSHING && NikoCraftTanking::TryGuard(victim, caster, would, false, kind, perfect))
        {
            guardedHit = true;
            // a Blade Wall warrior's guard blocks and parries at once: both kinds of effects, shown as a block
            bool const both = NikoCraftTanking::BlocksAndParries(victim);
            bool const parry = kind == NikoCraftTanking::Guard::Parry && !both;
            uint32 const offhand = t.attType == OFF_ATTACK ? uint32(HITINFO_OFFHAND) : 0;
            caster->SendAttackStateUpdate((parry ? uint32(HITINFO_NORMALSWING) : uint32(HITINFO_BLOCK)) | offhand, victim, 1,
                SPELL_SCHOOL_MASK_NORMAL, 0, 0, 0, parry ? VICTIMSTATE_PARRY : VICTIMSTATE_BLOCKS, parry ? 0 : would);
            Unit::ProcDamageAndSpell(caster, victim, PROC_FLAG_DONE_MELEE_AUTO_ATTACK, PROC_FLAG_TAKEN_MELEE_AUTO_ATTACK,
                GuardProcEx(victim, kind), 0, t.attType);
            NikoCraftTanking::AfterGuard(victim, caster, would, perfect);
            if (perfect)
                OffBalanceSoon(caster);
            Feedback(victim, perfect ? KIT_FEEDBACK_PERFECT : KIT_FEEDBACK_BLOCK);
        }
        else if (hit)
        {
            t_resolving = true;
            t_damagePct = pct;
            caster->AttackerStateUpdate(victim, t.attType, false, true);
            t_damagePct = 100;
            t_resolving = false;
            // its impact on whoever it landed on: sparks (anyone); a heavy blow's, a Crushing Blow's burst and shake (a
            // player: the shake is its camera's)
            if (t.kind == SWING_HEAVY || t.kind == SWING_CRUSHING)
            {
                Feedback(victim, t.kind == SWING_HEAVY ? KIT_IMPACT_HEAVY : KIT_IMPACT_CRUSHING);
                if (Player* player = victim->ToPlayer())
                    SendIncoming(player, std::string("H\t") + KindCode(t));     // the screen's edges flash red
            }
            else if (victim->IsInWorld())
                victim->SendPlaySpellVisual(KIT_IMPACT_LIGHT);
        }
        else
        {
            // out of the cone: a dodge - as the game shows one, and the target's "after a dodge" effects go off
            caster->SendAttackStateUpdate(t.attType == OFF_ATTACK ? uint32(HITINFO_OFFHAND) : uint32(HITINFO_NORMALSWING), victim, 1,
                SPELL_SCHOOL_MASK_NORMAL, 0, 0, 0, VICTIMSTATE_DODGE, 0);
            Unit::ProcDamageAndSpell(caster, victim, PROC_FLAG_DONE_MELEE_AUTO_ATTACK, PROC_FLAG_TAKEN_MELEE_AUTO_ATTACK, PROC_EX_DODGE, 0,
                t.attType);
            if (inside && evading)
            {
                OffBalanceSoon(caster);                 // tumbled through it: a perfect dodge
                NikoCraftCombos::OnPerfectDefense(victim);  // ... Vigor back, a sword's riposte ready
            }
            Feedback(victim, inside && evading ? KIT_FEEDBACK_TUMBLE : KIT_FEEDBACK_DODGE);
        }
        // mob mentality: a blow at you casting cuts the cast short; the beat measured, the turn counted, your habit read
        if (t.interrupts && hit && !guardedHit && victim->IsNonMeleeSpellCast(false, false, true))
            victim->InterruptNonMeleeSpells(false);
        MobLanded(caster, victim, guardedHit);
        std::lock_guard<std::mutex> guard(s_lock);
        Tally(caster->GetGUID(), true, hit, false, victim->IsNPCBot());
        AddBeat(caster->GetGUID(), 'L', 0, hit ? "swing" : "swing dodged");
        if (s_record && t.kind == SWING_FLURRY)
            ++s_results[caster->GetGUID()].flurryHits;
    }

    void ResolveSwing(Unit* caster)
    {
        if (!caster)
            return;
        Telegraph t;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_active.find(caster->GetGUID());
            if (it == s_active.end() || !it->second.swing)
                return;
            it->second.resolved = true;
            t = it->second;
            if (s_record)
                ++s_results[caster->GetGUID()].swingsResolved;
        }
        // the swing pace (1.5 times slower): the next swing comes the paced swing time after this one began (its
        // wind-up is part of it); damage that much more (SwingDamage), so the damage over time is as it was. Never
        // sooner than the rest (no attack the moment the last one lands) - a little more or less each time, now and
        // then a pause (an uneven rhythm); after a heavy blow or a Crushing Blow it is Exposed that long first
        uint32 const paced = caster->GetAttackTime(t.attType) * std::max<uint32>(s_swingPace, 100) / 100;
        uint32 next = std::max<uint32>(paced > t.windUp ? paced - t.windUp : 0, s_rest);
        bool const big = t.kind == SWING_HEAVY || t.kind == SWING_CRUSHING;
        if (s_variety)
        {
            next = next * urand(85, 120) / 100;
            if (urand(0, 99) < PAUSE_CHANCE)
                next += urand(500, 1500);
            if (big)
                next = std::max(next, EXPOSED_MS + s_rest);
            next = std::max<uint32>(next, s_rest);
        }
        Rest(caster, next);
        if (s_record)
        {
            std::lock_guard<std::mutex> guard(s_lock);
            s_results[caster->GetGUID()].nextSwingMs = caster->getAttackTimer(t.attType);
        }
        // the opening: off guard after a big attack, landed or not (openings - your moment to hit back)
        if (big && s_variety)
        {
            caster->m_Events.AddEventAtOffset([caster]() {
                TimedAura(caster, SPELL_EXPOSED, EXPOSED_MS);
                if (s_record)
                {
                    std::lock_guard<std::mutex> guard(s_lock);
                    ++s_results[caster->GetGUID()].exposed;
                }
            }, 1ms);
        }
        Unit* victim = ObjectAccessor::GetUnit(*caster, t.target);
        if (!victim || !victim->IsAlive() || !victim->IsInWorld() || victim->GetMap() != caster->GetMap())
            return;
        Strike(caster, t, victim);
        // a Flurry: its other strikes after it, each judged as it comes
        // - none once it has gone on to a spell (the overlap soak: a strike landed as its next cast ran); the rest counts
        // from its last strike
        if (t.kind == SWING_FLURRY)
            for (uint32 k = 1; k < FLURRY_HITS; ++k)
                caster->m_Events.AddEventAtOffset([caster, t, k]() {
                    if (!caster->IsAlive())
                        return;
                    Spell const* generic = caster->GetCurrentSpell(CURRENT_GENERIC_SPELL);
                    if ((generic && !IsSwing(generic->GetSpellInfo()->Id)) || caster->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
                        return;
                    Unit* target = ObjectAccessor::GetUnit(*caster, t.target);
                    if (target && target->IsAlive() && target->IsInWorld() && target->GetMap() == caster->GetMap())
                        Strike(caster, t, target);
                    if (k + 1 == FLURRY_HITS)
                        Rest(caster, s_rest);
                }, Milliseconds(k * FLURRY_GAP));
    }

    void AimLate(Unit* caster, Spell const* spell, ObjectGuid at);


    void OnPrepare(Spell* spell, int32& castTime, bool& lockFacing)
    {
        Unit* caster = spell ? spell->GetCaster() : nullptr;
        if (spell)
        {
            t_preparing = spell->GetSpellInfo()->Id;
            t_preparingAt = Now();
            if (s_record && caster && caster->IsCreature() && !IsSwing(spell->GetSpellInfo()->Id))
            {
                std::lock_guard<std::mutex> guard(s_lock);
                AddBeat(caster->GetGUID(), 'P', uint32(std::max(castTime, 0)), Acore::StringFormat("{} {} slot {}{}", spell->GetSpellInfo()->Id,
                    spell->GetSpellInfo()->SpellName[0] ? spell->GetSpellInfo()->SpellName[0] : "?", uint32(spell->GetCurrentContainer()),
                    spell->IsTriggered() ? " triggered" : ""));
            }
        }
        if (!s_enabled || !caster || !Telegraphs(caster))
            return;
        SpellInfo const* info = spell->GetSpellInfo();
        ObjectGuid const guid = caster->GetGUID();
        if (IsSwing(info->Id))
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_active.find(guid);
            if (it != s_active.end() && it->second.swing)
            {
                it->second.spell = spell;
                castTime = int32(it->second.windUp);
                lockFacing = true;
            }
            return;
        }
        // (a boss's warning cast - SHAPE_OF - is a harmless self-cast: its blow is what counts)
        bool const warning = std::any_of(std::begin(SHAPE_OF), std::end(SHAPE_OF), [info](ShapeOf const& s) { return s.cast == info->Id; });
        if (!s_spells || spell->IsTriggered() || info->IsPassive() || info->IsAutoRepeatRangedSpell() ||
            spell->IsNextMeleeSwingSpell() || (info->IsPositive() && !warning) ||
            std::find(std::begin(MUST_LAND), std::end(MUST_LAND), info->Id) != std::end(MUST_LAND))
            return;
        // a channel (no guaranteed damage): over an area (Blizzard, Rain of Fire, Volley) - the area winds up first, as
        // any area spell's, then it channels (not a boss's yet: their channels' timing is the boss passes'); at a player
        // (Mind Flay, Drain Life) - a beam: each tick lands where the player stood a moment before
        SpellInfo const* channelArea = nullptr;
        if (info->IsChanneled())
        {
            if (!s_channels)
                return;
            channelArea = AreaSpellOf(info);
            if (!channelArea)
            {
                StartBeam(caster, spell);
                return;
            }
            Creature const* creature = caster->ToCreature();
            if (creature && (creature->IsDungeonBoss() || creature->isWorldBoss()))
                return;
        }

        // a spell that only summons (an infernal, a volcano, a fire on the ground) puts it wherever its target is when it
        // lands - a circle where the target stood would lie; what it summons winds up its own attacks (the raid pass)
        if (!warning && std::all_of(std::begin(info->Effects), std::end(info->Effects), [](SpellEffectInfo const& eff) {
                return !eff.IsEffect() || eff.Effect == SPELL_EFFECT_SUMMON || eff.Effect == SPELL_EFFECT_SUMMON_OBJECT_WILD ||
                    eff.Effect == SPELL_EFFECT_TRANS_DOOR || (eff.Effect >= SPELL_EFFECT_SUMMON_OBJECT_SLOT1 && eff.Effect <= SPELL_EFFECT_SUMMON_OBJECT_SLOT4);
            }))
            return;

        // its shape, from what the spell's effects aim at - a boss's warning cast: from the blow it warns of; a channel over
        // an area: from the spell that holds the area (its own, or what each tick casts)
        SpellInfo const* shapeInfo = channelArea ? channelArea : info;
        bool bossTiming = false;
        for (ShapeOf const& s : SHAPE_OF)
            if (s.cast == info->Id)
                if (SpellInfo const* blow = sSpellMgr->GetSpellInfo(s.blow))
                {
                    shapeInfo = blow;
                    bossTiming = true;
                }
        bool cone = false, around = false, atDest = false;
        float radius = 0.f;
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            SpellEffectInfo const& eff = shapeInfo->Effects[i];
            if (!eff.IsEffect())
                continue;
            bool const destAtCaster = eff.TargetA.GetObjectType() == TARGET_OBJECT_TYPE_DEST &&
                eff.TargetA.GetReferenceType() == TARGET_REFERENCE_TYPE_CASTER;
            // a channel's area on the ground (Blizzard's): where it is put, as wide as it is
            if (channelArea && eff.Effect == SPELL_EFFECT_PERSISTENT_AREA_AURA)
            {
                (destAtCaster ? around : atDest) = true;
                radius = std::max(radius, eff.CalcRadius(caster));
            }
            for (SpellImplicitTargetInfo const* target : { &eff.TargetA, &eff.TargetB })
            {
                if (target->GetSelectionCategory() == TARGET_SELECT_CATEGORY_CONE)
                {
                    cone = true;
                    radius = std::max(radius, eff.CalcRadius(caster));
                }
                else if (target->GetSelectionCategory() == TARGET_SELECT_CATEGORY_AREA)
                {
                    SpellTargetReferenceTypes const ref = target->GetReferenceType();
                    if (ref == TARGET_REFERENCE_TYPE_SRC || ref == TARGET_REFERENCE_TYPE_CASTER || (ref == TARGET_REFERENCE_TYPE_DEST && destAtCaster))
                        around = true;
                    else
                        atDest = true;
                    radius = std::max(radius, eff.CalcRadius(caster));
                }
            }
        }

        Unit* target = spell->m_targets.GetUnitTarget();
        Telegraph t;
        t.spell = spell;
        t.spellId = info->Id;
        // what it does, for its shape's colour and pattern: a knockback (arrows), a root (a web), an interrupt, a stun,
        // a silence, a fear (yellow)
        {
            bool knockback = false, root = false, control = false;
            for (SpellEffectInfo const& eff : info->Effects)
            {
                if (eff.Effect == SPELL_EFFECT_KNOCK_BACK || eff.Effect == SPELL_EFFECT_KNOCK_BACK_DEST || eff.Effect == SPELL_EFFECT_PULL_TOWARDS ||
                    eff.Effect == SPELL_EFFECT_PULL_TOWARDS_DEST)
                    knockback = true;
                else if (eff.Effect == SPELL_EFFECT_INTERRUPT_CAST)
                    control = true;
                else if (eff.Effect == SPELL_EFFECT_APPLY_AURA || eff.Effect == SPELL_EFFECT_APPLY_AREA_AURA_ENEMY)
                {
                    if (eff.ApplyAuraName == SPELL_AURA_MOD_ROOT)
                        root = true;
                    else if (eff.ApplyAuraName == SPELL_AURA_MOD_STUN || eff.ApplyAuraName == SPELL_AURA_MOD_SILENCE ||
                        eff.ApplyAuraName == SPELL_AURA_MOD_PACIFY_SILENCE || eff.ApplyAuraName == SPELL_AURA_MOD_FEAR ||
                        eff.ApplyAuraName == SPELL_AURA_MOD_CONFUSE)
                        control = true;
                }
            }
            t.variant = uint8(knockback ? GO_GROUND_KNOCKBACK : root ? GO_GROUND_ROOT : control ? GO_GROUND_CONTROL : 0);
        }
        t.mapId = caster->GetMapId();
        t.instanceId = caster->GetInstanceId();
        if (target)
            t.target = target->GetGUID();
        t.z = caster->GetPositionZ();
        if (cone)
        {
            t.shape = Shape::Cone;
            t.x = caster->GetPositionX();
            t.y = caster->GetPositionY();
            // (a few cones reach "everywhere" - Mimiron's Hand Pulse: 50000 yards - their shape as far as anyone sees)
            t.radius = radius > 0.f ? std::min(radius, CONE_LENGTH_MAX) : DEFAULT_CONE_LENGTH;
            t.arc = CONE_ARC;
            float const facing = target && target != caster ? caster->GetAngle(target) : caster->GetOrientation();
            t.orientation = facing;
            // a tail sweep's cone is behind the caster (the game's back cones - Sapphiron, Sartharion, Halion, Onyxia's
            // kin): drawn in front of it, everyone behind it - its real targets - "dodged" it (the raid pass)
            if (shapeInfo->HasAttribute(SPELL_ATTR0_CU_CONE_BACK))
                t.orientation = Position::NormalizeOrientation(facing + float(M_PI));
            caster->SetFacingTo(facing);
            lockFacing = true;
        }
        else if (around && !atDest)
        {
            t.shape = Shape::Circle;
            t.x = caster->GetPositionX();
            t.y = caster->GetPositionY();
            t.radius = std::max(radius, MIN_AREA_RADIUS);
            lockFacing = true;
        }
        else if (atDest || (target && target != caster))
        {
            t.shape = Shape::Circle;
            if (spell->m_targets.HasDst())
            {
                t.x = spell->m_targets.GetDstPos()->GetPositionX();
                t.y = spell->m_targets.GetDstPos()->GetPositionY();
                t.z = spell->m_targets.GetDstPos()->GetPositionZ();
            }
            else if (target)
            {
                t.x = target->GetPositionX();
                t.y = target->GetPositionY();
                t.z = target->GetPositionZ();
            }
            else
                return;
            t.radius = atDest ? std::max(radius, MIN_AREA_RADIUS) : SPOT_RADIUS;
        }
        else
            return;                                     // nothing to aim at (a summon, a self debuff...)

        // the longest a circle may wait to be walked out of: 4 sec - or the spell's own cast time, when that's longer
        // (Arcanist Doan's Detonation: 5 sec to run out of the room - its point; the caster pace doesn't take it away)
        uint32 const walkCap = std::max<uint32>(WALK_MAX, castTime > 0 ? uint32(castTime) : 0);
        if (castTime <= 0)
            castTime = int32(s_spellWindUp.load());
        else if (!bossTiming)
            castTime = CastTimeFor(caster, castTime);   // the caster pace: quicker, never under the wind-up
        // a telegraph's timing is the same in every difficulty (no setting makes one harder or easier)
        uint32 const react = WALK_REACT;
        // a volley (its missiles at every enemy around - Shadow Bolt Volley) or an area too big to walk out of in time
        // (Landslide's stun, Toxic Volley): a 2-yard circle where each target stands now - it lands there, as a spell at
        // you does: a step and it misses (the boss pass)
        if (s_walkOut && !bossTiming && t.shape == Shape::Circle && t.radius > SPOT_RADIUS &&
            ((around && !atDest && info->Speed > 0.f) || WALK_REACT + (t.radius + WALK_BODY) / WALK_SPEED * 1000.f > float(walkCap)))
        {
            std::list<Unit*> found;
            float const reach = caster->GetExactDist2d(t.x, t.y) + t.radius;
            Acore::AnyUnitInObjectRangeCheck check(caster, reach);
            Acore::UnitListSearcher<Acore::AnyUnitInObjectRangeCheck> searcher(caster, found, check);
            Cell::VisitAllObjects(caster, searcher, reach);
            for (Unit* u : found)
            {
                if (t.spots.size() >= VOLLEY_SPOTS_MAX)
                    break;
                if (u == caster || !u->IsAlive() || !caster->IsValidAttackTarget(u) || u->GetExactDist2d(t.x, t.y) > t.radius)
                    continue;
                Telegraph::Spot spot;
                spot.unit = u->GetGUID();
                Whereabouts(u, spot.x, spot.y);
                t.spots.push_back(spot);
            }
        }
        // a circle: time to walk out of it from the middle (Lord Pythas's Thunderclap, Mutanus's Thundercrack - a second
        // was too short for anything but Tumble or the guard); a cone: time to walk out of it sideways from its far end
        // (a 30-yard Forked Lightning)
        if (s_walkOut && !bossTiming && t.shape == Shape::Circle && t.spots.empty())
            castTime = std::max(castTime, int32(std::min<uint32>(walkCap, react + uint32((t.radius + WALK_BODY) / WALK_SPEED * 1000.f))));
        if (s_walkOut && !bossTiming && t.shape == Shape::Cone)
            castTime = std::max(castTime, int32(std::min<uint32>(WALK_MAX, react +
                uint32((t.radius * std::sin(t.arc / 2.f) + WALK_BODY) / WALK_SPEED * 1000.f))));
        // (the rest after its last attack: the cast waited it out before it began - DeferCast - its own length stands)
        t.windUp = uint32(castTime);
        t.endsAt = Now() + t.windUp;
        // a spell at you: its circle follows you and is put down SPELL_AIM_LEAD before it lands (AimLate)
        bool const lateAim = t.shape == Shape::Circle && !atDest && target && target != caster && t.spots.empty() && !bossTiming &&
            t.windUp > SPELL_AIM_LEAD + 100;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            AddBeat(guid, 'C', t.windUp, info->SpellName[0] ? info->SpellName[0] : "?");
        }
        if (!lateAim)
            ShowGround(caster, t);
        Telegraph earlier;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_active.find(guid);
            if (it != s_active.end())
                earlier = it->second;
            s_active[guid] = t;
        }
        HideGround(caster, earlier, false);             // one it had up (a swing cut short by this cast)
        if (Creature* cr = caster->ToCreature())        // mob mentality: a spell that roots, knocks back or stops - an opener
            if (Unit* at = target && target != caster ? target : cr->GetVictim())
                MobStarted(cr, at, 0xFE, t.endsAt, t.variant != 0);
        if (!lateAim)
        {
            WarnBots(caster, t);                        // the bots inside step out
            return;
        }
        Spell const* const self = spell;
        ObjectGuid const at = target->GetGUID();
        caster->m_Events.AddEventAtOffset([caster, self, at]() { AimLate(caster, self, at); }, Milliseconds(t.windUp - SPELL_AIM_LEAD));
    }

    void AimLate(Unit* caster, Spell const* spell, ObjectGuid at)
    {
        if (!caster || !caster->IsInWorld())
            return;
        Unit* target = ObjectAccessor::GetUnit(*caster, at);
        Telegraph t;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_active.find(caster->GetGUID());
            if (it == s_active.end() || it->second.spell != spell || it->second.swing)
                return;                                 // over, or cut short
            if (target && target->IsInWorld() && target->GetMap() == caster->GetMap())
            {
                Whereabouts(target, it->second.x, it->second.y);
                it->second.z = target->GetPositionZ();
                // mob mentality: a cunning one puts it where you're going (keep running straight and you run into it)
                Creature const* cr = caster->ToCreature();
                float runAngle = 0.f, runSpeed = 0.f;
                if (s_mob && cr && !BossLike(cr) && Profile(cr).cunning >= 0.6f && Heading(target, runAngle, runSpeed) && runSpeed > 2.f)
                {
                    float const lead = std::min(runSpeed * 0.5f, 4.f);
                    it->second.x += lead * std::cos(runAngle);
                    it->second.y += lead * std::sin(runAngle);
                    auto const pit = s_packs.find(target->GetGUID());
                    if (pit != s_packs.end())
                        ++pit->second.stats.leads;
                }
            }
            t = it->second;
        }
        uint64 const now = Now();
        t.windUp = t.endsAt > now ? uint32(t.endsAt - now) : 1;
        ShowGround(caster, t);
        bool stale = false;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_active.find(caster->GetGUID());
            if (it != s_active.end() && it->second.spell == spell)
            {
                it->second.ground = t.ground;
                it->second.grounds = t.grounds;
                it->second.groundLength = t.groundLength;
                it->second.groundWait = t.groundWait;
            }
            else
                stale = true;
        }
        if (stale)
        {
            HideGround(caster, t, false);
            return;
        }
        WarnBots(caster, t);
    }

    bool DeferCast(Spell* spell)
    {
        Unit* caster = spell ? spell->GetCaster() : nullptr;
        Creature* creature = caster ? caster->ToCreature() : nullptr;
        if (!s_enabled || t_deferredCast || !creature || !creature->IsInCombat() || !Telegraphs(creature) || BossLike(creature))
            return false;
        SpellInfo const* info = spell->GetSpellInfo();
        if (spell->IsTriggered() || info->IsPassive() || IsSwing(info->Id) || info->IsAutoRepeatRangedSpell() ||
            spell->IsNextMeleeSwingSpell() || std::find(std::begin(MUST_LAND), std::end(MUST_LAND), info->Id) != std::end(MUST_LAND))
            return false;
        bool const harmful = !info->IsPositive();
        // a buff with no cast bar goes beside a swing (no attack, nothing to see begin)
        if (!harmful && info->CalcCastTime(creature) <= 0)
            return false;
        uint64 const now = Now();
        uint64 until = 0;
        // its pack's turn (mob mentality): a harmful spell at someone its pack fights waits its turn too
        uint32 mobDelay = 0;
        if (harmful)
            if (Unit* at = spell->m_targets.GetUnitTarget() ? spell->m_targets.GetUnitTarget() : creature->GetVictim())
                if (at != creature)
                    mobDelay = GateAttack(creature, at, uint32(std::max<int32>(info->CalcCastTime(creature), int32(s_spellWindUp.load()))), true).delay;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            // a swing winding up: nothing with a cast bar begins till it has landed - an attack a rest after it,
            // anything else a moment after
            auto const act = s_active.find(creature->GetGUID());
            if (act != s_active.end() && act->second.swing && !act->second.resolved && act->second.endsAt > now)
                until = act->second.endsAt + (harmful ? s_rest.load() : 300) +
                    (act->second.kind == SWING_FLURRY ? FLURRY_GAP * (FLURRY_HITS - 1) : 0);
            auto& r = s_rhythm[creature->GetGUID()];
            if (!until && harmful && r.restUntil > now + 50)
                until = r.restUntil;                    // the rest after its last attack
            if (!until && mobDelay)
                until = now + mobDelay;                 // its pack's turn
            if (!until)
                return false;
            until = std::min<uint64>(until, now + 5000);
            if (r.deferredUntil > now)
                return true;                            // one put off already: this one goes (its AI casts again later)
            r.deferredUntil = until;
            AddBeat(creature->GetGUID(), 'D', uint32(until - now), info->SpellName[0] ? info->SpellName[0] : "?");
        }
        // cast again when the rest ends - at its target as it is then (a spot it was aimed at: there)
        ObjectGuid const target = spell->m_targets.GetUnitTargetGUID();
        bool const hasDest = !target && spell->m_targets.HasDst();
        Position const dest = hasDest ? Position(*spell->m_targets.GetDstPos()) : Position();
        uint32 const id = info->Id;
        creature->m_Events.AddEventAtOffset([creature, id, target, hasDest, dest]() {
            {
                std::lock_guard<std::mutex> guard(s_lock);
                auto const it = s_rhythm.find(creature->GetGUID());
                if (it != s_rhythm.end())
                    it->second.deferredUntil = 0;
            }
            if (!creature->IsAlive() || !creature->IsInCombat() || creature->HasUnitState(UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED | UNIT_STATE_FLEEING))
            {
                std::lock_guard<std::mutex> guard(s_lock);
                AddBeat(creature->GetGUID(), 'E', 9999, "its put-off cast: it can't now");
                return;
            }
            t_deferredCast = true;
            SpellCastResult result = SPELL_FAILED_DONT_REPORT;
            if (hasDest)
                result = creature->CastSpell(dest.GetPositionX(), dest.GetPositionY(), dest.GetPositionZ(), id, false);
            else if (Unit* unit = target.IsEmpty() ? creature : ObjectAccessor::GetUnit(*creature, target))
            {
                if (unit->IsAlive() && unit->IsInWorld() && unit->GetMap() == creature->GetMap())
                    result = creature->CastSpell(unit, id, false);
            }
            t_deferredCast = false;
            std::lock_guard<std::mutex> guard(s_lock);
            AddBeat(creature->GetGUID(), 'E', uint32(result), "its put-off cast, now");
        }, Milliseconds(until - now));
        return true;
    }

    bool Dodged(Spell const* spell, Unit const* target)
    {
        Unit const* caster = spell ? spell->GetCaster() : nullptr;
        if (!caster || !target || target == caster)
            return false;
        std::lock_guard<std::mutex> guard(s_lock);
        // its own side - the creatures it reaches by entry (a dummy on its adds, a buff on its allies) - never dodges:
        // stepping out is for its foes (the raid pass: the circles under each target left them out)
        if (!caster->IsValidAttackTarget(target))
            return false;
        auto const it = s_active.find(caster->GetGUID());
        if (it == s_active.end())
            return false;
        // a cleave (an attack riding the next swing) as its swing lands: another than the swing's target is hit only
        // inside the swing's cone (the boss pass)
        if (it->second.swing && it->second.spell != spell && spell->IsNextMeleeSwingSpell() && target->GetGUID() != it->second.target)
        {
            bool const outside = Evading(target) || !Inside(it->second, target);
            Tally(caster->GetGUID(), false, !outside, target->IsPlayer(), target->IsNPCBot());
            return outside;
        }
        if (it->second.spell != spell || it->second.swing)
            return false;
        // a chain spell's arcs follow its main target (the boss pass): it was hit - they land on whoever stands near it
        // (the chain's own reach); it dodged - they fizzle. (Judged by its small circle, the arcs all but always missed:
        // chains hit one target.) The main target's turn comes first (its own target list)
        Telegraph& tel = it->second;
        if (!tel.target.IsEmpty() && target->GetGUID() != tel.target && IsChain(spell->GetSpellInfo()))
        {
            bool const arcOut = Evading(target) || !tel.primaryHit;
            Tally(caster->GetGUID(), false, !arcOut, target->IsPlayer(), target->IsNPCBot());
            return arcOut;
        }
        bool const evading = Evading(target);
        bool const out = evading || !Inside(tel, target);
        if (target->GetGUID() == tel.target)
            tel.primaryHit = !out;
        if (evading && Inside(tel, target))
        {
            OffBalanceSoon(caster);                     // tumbled through it: a perfect dodge
            NikoCraftCombos::OnPerfectDefense(const_cast<Unit*>(target));  // ... Vigor back, a sword's riposte ready
        }
        Tally(caster->GetGUID(), false, !out, target->IsPlayer(), target->IsNPCBot());
        return out;
    }

    uint8 Guarded(Spell const* spell, Unit* target)
    {
        Unit* caster = spell ? spell->GetCaster() : nullptr;
        if (!caster || !target || target == caster)
            return 0;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_active.find(caster->GetGUID());
            if (it == s_active.end() || it->second.spell != spell || it->second.swing)
                return 0;
        }
        uint32 const would = SpellEstimate(spell, caster, target);
        NikoCraftTanking::Guard kind = NikoCraftTanking::Guard::None;
        bool perfect = false;
        if (!NikoCraftTanking::TryGuard(target, caster, would, true, kind, perfect))
            return 0;
        NikoCraftTanking::AfterGuard(target, caster, would, perfect);
        if (perfect)
            OffBalanceSoon(caster);
        Feedback(target, perfect ? KIT_FEEDBACK_PERFECT : KIT_FEEDBACK_BLOCK);
        // (a Blade Wall warrior's guard blocks: a spell can be only one)
        return kind == NikoCraftTanking::Guard::Parry && !NikoCraftTanking::BlocksAndParries(target) ? 2 : 1;
    }

    bool DropsExtraAttack(Unit const* attacker)
    {
        return s_enabled && s_autoAttacks && !t_resolving && attacker && Telegraphs(attacker);
    }

    void AfterBesideCast(Unit* caster, SpellInfo const* info)
    {
        if (!caster || !info || info->IsPositive() || !caster->IsAlive())
            return;
        Spell const* generic = caster->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (generic && IsSwing(generic->GetSpellInfo()->Id))
            caster->InterruptSpell(CURRENT_GENERIC_SPELL, false);
        Rest(caster, s_rest);
    }

    void OnLaunch(Spell const* spell)
    {
        Unit* caster = spell ? spell->GetCaster() : nullptr;
        if (!s_enabled || !caster || !caster->IsCreature() || IsSwing(spell->GetSpellInfo()->Id))
            return;
        bool telegraphed = false;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_active.find(caster->GetGUID());
            telegraphed = it != s_active.end() && it->second.spell == spell;
        }
        // one not telegraphed (a leap that lands later - Romping Rhino's Romp) counts if it's an attack on its way: no
        // wind-up while it flies (the overlap soak)
        if (!telegraphed && (spell->IsTriggered() || spell->GetSpellInfo()->IsPositive() || !spell->GetDelayMoment() || !Telegraphs(caster)))
            return;
        // a missile: on its way this long (its first target's), then the rest
        Rest(caster, s_rest + uint32(std::min<uint64>(spell->GetDelayMoment(), 5000)));
    }

    void OnFinish(Spell const* spell, bool ok)
    {
        Unit const* caster = spell ? spell->GetCaster() : nullptr;
        if (!caster || !caster->IsCreature())
            return;
        if (s_record && !IsSwing(spell->GetSpellInfo()->Id))
        {
            std::lock_guard<std::mutex> guard(s_lock);
            AddBeat(caster->GetGUID(), 'F', ok ? 1 : 0, Acore::StringFormat("{} {}{}", spell->GetSpellInfo()->Id, ok ? "done" : "CUT",
                t_preparing && Now() - t_preparingAt <= 2 ? Acore::StringFormat(" for {}", t_preparing) : ""));
        }
        if (ok && s_record)
            WatchSpell(spell);
        if (s_beaming.load() && spell->GetSpellInfo()->IsChanneled())
            EndBeam(caster, spell->GetSpellInfo()->Id);
        Telegraph ended;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_active.find(caster->GetGUID());
            if (it == s_active.end() || it->second.spell != spell)
                return;
            if (s_record && it->second.swing && !it->second.resolved)
            {
                ++s_results[caster->GetGUID()].swingsEndedUnresolved;
                AddBeat(caster->GetGUID(), 'X', 0, Acore::StringFormat("cut{}{}; moving {}; state {:#x}", ok ? " (ended ok)" : "",
                    t_preparing && Now() - t_preparingAt <= 2 ? Acore::StringFormat(" for {}", t_preparing) : "", caster->isMoving(),
                    caster->GetUnitState()));
            }
            ended = it->second;
            s_active.erase(it);
        }
        if (ok && !ended.swing)
        {
            {
                std::lock_guard<std::mutex> guard(s_lock);
                AddBeat(caster->GetGUID(), 'L', 0, spell->GetSpellInfo()->SpellName[0] ? spell->GetSpellInfo()->SpellName[0] : "?");
            }
            Rest(const_cast<Unit*>(caster), s_rest);    // a spell that went off: a rest before its next attack
        }
        HideGround(caster, ended, ok);                  // the attack landed: after its flash; cut short: at once
    }

    void OnDeath(Unit* unit)
    {
        if (!unit || !unit->IsInWorld() || unit->IsPlayer())
            return;
        if (Creature* c = unit->ToCreature())
            if (!unit->IsAlive())
                MobOnDeath(c);                          // mob mentality: its leader fell - the pack's nerve
        std::vector<std::pair<ObjectGuid, bool>> shapes;    // (a shape, its attack landed - its fade under way)
        {
            std::lock_guard<std::mutex> guard(s_lock);
            for (auto const& [g, life] : s_shapes)
                if (life.owner == unit->GetGUID() && !life.removedAt && life.leader.IsEmpty())
                    shapes.emplace_back(g, life.goneAt != 0);
        }
        for (auto const& [g, landed] : shapes)
            if (GameObject* shape = ObjectAccessor::GetGameObject(*unit, g))
                if (shape->IsInWorld())
                {
                    // dead, a shape up whose attack never ended (its wind-up's interrupt at the death should have taken
                    // it): a case the usual way missed - said in the log
                    if (!landed && !unit->IsAlive())
                        NetCaught(nullptr, shape, "its creature died, and its attack's end never came");
                    RemoveGround(shape);
                }
    }

    bool IsGroundEntry(uint32 entry)
    {
        return (entry >= GO_GROUND_FIRST && entry < GO_GROUND_FIRST + 100) || (entry >= GO_TILE_FIRST && entry < GO_TILE_END);
    }

    bool HeldSwing(Unit const* unit)
    {
        return unit && unit == t_heldUnit && t_heldTick == Now();
    }

    bool IsBossLike(Unit const* unit)
    {
        return BossLike(unit);
    }

    void PutOffBalance(Unit* unit)
    {
        OffBalance(unit);
    }

    void ExposeFor(Unit* unit, uint32 ms)
    {
        TimedAura(unit, SPELL_EXPOSED, ms);
    }

    bool MobHoldsPlace(Creature const* creature, Unit const* who)
    {
        if (!s_mob || !creature || !who)
            return false;
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_mobMembers.find(creature->GetGUID());
        return it != s_mobMembers.end() && it->second.victim == who->GetGUID() && it->second.told >= 0 && Managed(it->second, Now());
    }

    bool MobIsWaiting(Creature const* creature)
    {
        return s_mob && creature && MobWaiting(creature);
    }

    void OnPlayerUpdate(Player* player, uint32 diff)
    {
        if (!player || !player->GetSession() || !player->IsInWorld())
            return;
        // shapes it was told are gone: told again (a destroy for something it no longer has is nothing to the client)
        std::vector<ObjectGuid> resend;
        {
            uint64 const now = Now();
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_recentlyGone.find(player->GetGUID());
            if (it != s_recentlyGone.end())
            {
                for (GoneShape& g : it->second)
                    if (!g.resent && now >= g.at + GONE_RESEND)
                    {
                        g.resent = true;
                        // (one shown again since - back in range - is shown rightly: not if it's still on the map)
                        resend.push_back(g.shape);
                    }
                it->second.erase(std::remove_if(it->second.begin(), it->second.end(), [now](GoneShape const& g) { return now >= g.at + GONE_FORGET; }),
                    it->second.end());
                if (it->second.empty())
                    s_recentlyGone.erase(it);
            }
        }
        for (ObjectGuid const& shape : resend)
        {
            if (player->HaveAtClient(shape) || ObjectAccessor::GetGameObject(*player, shape))
                continue;
            WorldPacket data(SMSG_DESTROY_OBJECT, 8 + 1);
            data << shape;
            data << uint8(0);
            player->SendDirectMessage(&data);
            NikoCraftTelegraph::ClientTold(player, shape, 'R');
        }
        // ten times a second, every shape on its screen: one gone from the world that its client was never told is gone -
        // destroyed on the client now; one still in the world that no attack means any more (StaleShape) - removed now.
        // Both said in the log (which case slipped through)
        bool sweepNow = false;
        std::vector<ObjectGuid> held;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            uint32& sweep = s_sweepTimer[player->GetGUID()];
            if (sweep > diff)
                sweep -= diff;
            else
            {
                sweep = SHAPE_CHECK;
                sweepNow = true;
                auto const it = s_clientShapes.find(player->GetGUID());
                if (it != s_clientShapes.end())
                    held.assign(it->second.begin(), it->second.end());
            }
        }
        if (sweepNow)
        {
            for (ObjectGuid const& shape : held)
            {
                if (GameObject* still = ObjectAccessor::GetGameObject(*player, shape))
                {
                    std::string const why = still->IsInWorld() ? StaleShape(still) : std::string();
                    if (!why.empty())
                    {
                        NetCaught(player, still, why);
                        RemoveGround(still);
                    }
                    continue;
                }
                WorldPacket data(SMSG_DESTROY_OBJECT, 8 + 1);
                data << shape;
                data << uint8(0);
                player->SendDirectMessage(&data);
                player->m_clientGUIDs.erase(shape);
                NikoCraftTelegraph::ClientTold(player, shape, 'D');
                LOG_INFO("server", "NikoCraft telegraphs: a shape ({}) was left on {}'s screen, never told gone - destroyed on it now", shape.GetEntry(),
                    player->GetName());
            }
        }
        ObjectGuid const guid = player->GetGUID();
        uint64 rekeyAt = 0;
        {
            std::lock_guard<std::mutex> guard(s_tumbleLock);
            auto const it = s_rekey.find(guid);
            if (it != s_rekey.end() && it->second <= Now())
            {
                rekeyAt = it->second;
                s_rekey.erase(it);
            }
        }
        if (s_beaming.load())
            AimBeams(player);
        if (rekeyAt && player->IsAlive() && !player->HasUnitState(UNIT_STATE_ROOT | UNIT_STATE_STUNNED))
        {
            // a root and its release: freed, the client reads the keys held again, as when a root or a stun runs out
            player->SetControlled(true, UNIT_STATE_ROOT);
            player->SetControlled(false, UNIT_STATE_ROOT);
        }
        if (s_watching.load())
        {
            bool overdue = false;
            {
                std::lock_guard<std::mutex> guard(s_tumbleLock);
                auto const it = s_watch.find(guid);
                overdue = it != s_watch.end() && it->second.at + TUMBLE_WATCH_MS < Now();
            }
            if (overdue)
                ReportTumble(player, player->GetPositionX(), player->GetPositionY(), "no landing reported");
        }
        std::vector<Telegraph> nearby;
        bool shown = false;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            uint32& timer = s_hudTimer[guid];
            if (timer > diff)
            {
                timer -= diff;
                return;
            }
            timer = HUD_INTERVAL;
            shown = s_hudShown[guid];
            uint64 const now = Now();
            // a telegraph whose cast never reached its end the usual way (Spell::finish) goes once it is long over
            for (auto it = s_active.begin(); it != s_active.end();)
            {
                if (it->second.endsAt + STALE_AFTER < now)
                    it = s_active.erase(it);
                else
                    ++it;
            }
            for (auto const& [caster, t] : s_active)
            {
                if (t.mapId != player->GetMapId() || t.instanceId != player->GetInstanceId() || !t.spell || t.endsAt < now)
                    continue;
                if (player->GetExactDist2d(t.x, t.y) > HUD_RANGE + t.radius)
                    continue;
                if (t.spots.empty())
                    nearby.push_back(t);
                else
                    for (Telegraph::Spot const& spot : t.spots)         // a volley: each target's spot, its circle
                    {
                        Telegraph one = t;
                        one.spots.clear();
                        one.grounds.clear();
                        one.x = spot.x;
                        one.y = spot.y;
                        one.radius = SPOT_RADIUS;
                        nearby.push_back(one);
                    }
            }
            s_hudShown[guid] = !nearby.empty();
        }
        if (nearby.empty())
        {
            if (shown)
                SendHud(player, "T");                   // the last one is over: the HUD clears
            return;
        }
        // each: shape, its place ahead / to the left of you, its size, its width and heading (degrees, to the left of
        // where you face), the ms left, whether you stand in it
        float const o = player->GetOrientation(), c = std::cos(o), s = std::sin(o);
        uint64 const now = Now();
        std::string body = "T";
        for (Telegraph const& t : nearby)
        {
            float const dx = t.x - player->GetPositionX(), dy = t.y - player->GetPositionY();
            float const ahead = dx * c + dy * s, left = -dx * s + dy * c;
            char entry[96];
            snprintf(entry, sizeof(entry), "|%c,%d,%d,%d,%d,%d,%u,%d", t.shape == Shape::Cone ? 'k' : 'c', int32(std::lround(ahead * 10.f)),
                int32(std::lround(left * 10.f)), int32(std::lround(t.radius * 10.f)), int32(std::lround(t.arc * 180.f / PI)),
                int32(std::lround(Normalize180(t.orientation - o) * 180.f / PI)), uint32(t.endsAt > now ? t.endsAt - now : 0),
                Inside(t, player) ? 1 : 0);
            if (body.size() + strlen(entry) > HUD_MESSAGE_MAX)
            {
                SendHud(player, body);
                body = "T+";                            // more of the same list
            }
            body += entry;
        }
        SendHud(player, body);
    }

    void OnLogout(Player* player)
    {
        {
            std::lock_guard<std::mutex> guard(s_lock);
            s_hudTimer.erase(player->GetGUID());
            s_hudShown.erase(player->GetGUID());
            s_clientShapes.erase(player->GetGUID());
            s_recentlyGone.erase(player->GetGUID());
            s_sweepTimer.erase(player->GetGUID());
        }
        std::lock_guard<std::mutex> guard(s_tumbleLock);
        if (s_watch.erase(player->GetGUID()))
            --s_watching;
        s_rekey.erase(player->GetGUID());
    }

    void ReportTumble(Player* player, float x, float y, char const* how, float z, uint32 landFlags, bool landed)
    {
        TumbleWatch w;
        {
            std::lock_guard<std::mutex> guard(s_tumbleLock);
            auto const it = s_watch.find(player->GetGUID());
            if (it == s_watch.end())
                return;
            w = it->second;
            s_watch.erase(it);
            --s_watching;
        }
        float const dx = x - w.x, dy = y - w.y;
        float const along = dx * std::cos(w.heading) + dy * std::sin(w.heading);
        std::string const line = Acore::StringFormat("Tumble: {:.1f} yards ({:.1f} the way you dodged) - {}", std::sqrt(dx * dx + dy * dy),
            along, how);
        // the keys: begun with forward or back held and come down with neither - the client drops them in the knockback
        // (after a diagonal lunge you kept walking sideways, forward gone; and tumbling straight ahead, forward still
        // held, you stopped when you landed). Read again: a key still held moves you on, one let go stays let go
        uint32 const aheadKeys = MOVEMENTFLAG_FORWARD | MOVEMENTFLAG_BACKWARD;
        bool const rekey = landed && (w.castFlags & aheadKeys) && !(landFlags & aheadKeys);
        {
            std::lock_guard<std::mutex> guard(s_tumbleLock);
            s_lastReport = line;
            if (rekey)
                s_rekey[player->GetGUID()] = Now() + 50;
        }
        LOG_INFO("server", "NikoCraft: {} - {} | push {:.1f} across {:.1f} up {:.2f} s, ground there {:+.1f} yd; from z {:.1f}{}; "
            "movement flags: lunged 0x{:X}, took the push 0x{:X}, came down 0x{:X}{}", player->GetName(), line, w.across, w.up, w.seconds,
            w.landing, w.z, landed ? Acore::StringFormat(", came down at z {:.1f}", z) : std::string(), w.castFlags, w.ackFlags, landFlags,
            rekey ? " - keys read again" : "");
        if (s_tumbleReport && player->GetSession())
            ChatHandler(player->GetSession()).SendSysMessage(line);
    }

    void OnLanded(Player* player, MovementInfo const& landing)
    {
        if (player && s_watching.load())
            ReportTumble(player, landing.pos.GetPositionX(), landing.pos.GetPositionY(), "where your client came down",
                landing.pos.GetPositionZ(), landing.GetMovementFlags(), true);
    }

    void OnKnockbackAck(Player* player, uint32 flags)
    {
        if (!player || !s_watching.load())
            return;
        std::lock_guard<std::mutex> guard(s_tumbleLock);
        auto const it = s_watch.find(player->GetGUID());
        if (it != s_watch.end())
            it->second.ackFlags = flags;
    }

    void TumbleArc(Unit const* unit, float heading, bool airborne, float& across, float& up, float& seconds, float& landing,
        float distance)
    {
        // the ground 8 yards on, to you (a slope up or down; mid-jump, below you), and a push that comes down there: it
        // flies `seconds`, its arc above the straight line from you to that spot all the way - a ramp doesn't cut it short
        // from where the unit really is: a running player's last report is up to half a second behind (Whereabouts) -
        // the lunge measured from there came out yards long
        float x0 = 0.f, y0 = 0.f;
        Whereabouts(unit, x0, y0);
        float const z0 = unit->GetPositionZ() + RisenSinceReport(unit);
        float const tx = x0 + distance * std::cos(heading), ty = y0 + distance * std::sin(heading);
        // the ground there, looked for from high enough to see a ramp up (8 yards at 45 degrees is 8 up; from 2.5 yards up
        // a 4-yard rise went unseen and the arc ran into the slope); found higher than a walkable slope can climb (a low
        // ceiling or a roof): looked for again from just over you
        Map const* map = unit->GetMap();
        float tz = map->GetHeight(unit->GetPhaseMask(), tx, ty, z0 + distance + 1.f, true, 50.f);
        if (tz > z0 + distance)
            tz = map->GetHeight(unit->GetPhaseMask(), tx, ty, z0 + 2.f, true, 50.f);
        landing = tz > INVALID_HEIGHT ? std::clamp(tz - z0, -30.f, 6.f) : (airborne ? -2.f : 0.f);
        float const t0 = airborne ? TUMBLE_AIR_TIME : TUMBLE_GROUND_TIME;
        up = std::max(airborne ? TUMBLE_AIR_LIFT : TUMBLE_GROUND_LIFT, (landing + GRAVITY * t0 * t0 / 2.f) / t0);
        seconds = (up + std::sqrt(std::max(0.f, up * up - 2.f * GRAVITY * landing))) / GRAVITY;
        // up a steep ramp that arc tops out high and comes down late (a slow leap): an arc that tops out just over the
        // spot - it comes down there sooner - when it does
        if (landing > 0.f)
        {
            float const apexUp = std::sqrt(2.f * GRAVITY * (landing + 0.3f));
            float const apexSeconds = (apexUp + std::sqrt(2.f * GRAVITY * 0.3f)) / GRAVITY;
            if (apexSeconds < seconds)
            {
                up = apexUp;
                seconds = apexSeconds;
            }
        }
        across = distance / std::max(seconds, 0.1f);
    }

    uint32 SwingDamage(Unit const* /*attacker*/, uint32 damage)
    {
        return t_resolving ? damage * s_swingPace / 100 * t_damagePct / 100 : damage;
    }

    bool WindingUp(Unit const* unit)
    {
        Spell const* cur = unit ? unit->GetCurrentSpell(CURRENT_GENERIC_SPELL) : nullptr;
        if (!cur)
            return false;
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_active.find(unit->GetGUID());
        return it != s_active.end() && it->second.spell == cur;
    }

    bool OnlySwinging(Unit const* unit)
    {
        if (!unit || unit->GetCurrentSpell(CURRENT_CHANNELED_SPELL))
            return false;
        Spell const* cur = unit->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        return cur && IsSwing(cur->GetSpellInfo()->Id);
    }

    uint32 CasterTimer(Unit const* unit, uint32 timer)
    {
        return Telegraphs(unit) ? timer * 100 / s_casterPace : timer;
    }

    int32 CastTimeFor(Unit const* unit, int32 castTime)
    {
        if (castTime <= 0 || !Telegraphs(unit))
            return castTime;
        int32 const windUp = int32(s_spellWindUp.load());
        return std::max(std::min(castTime, windUp), castTime * 100 / int32(s_casterPace.load()));
    }

    // ---- channels: a beam at a player ----

    bool BeamTick(AuraType type)
    {
        switch (type)
        {
            case SPELL_AURA_PERIODIC_DAMAGE:
            case SPELL_AURA_PERIODIC_DAMAGE_PERCENT:
            case SPELL_AURA_PERIODIC_LEECH:
            case SPELL_AURA_PERIODIC_MANA_LEECH:
            case SPELL_AURA_POWER_BURN:
            case SPELL_AURA_PERIODIC_TRIGGER_SPELL:
            case SPELL_AURA_PERIODIC_TRIGGER_SPELL_WITH_VALUE:
                return true;
            default:
                return false;
        }
    }

    // a spell that reaches an area: a cone, units around a spot, an area on the ground
    bool HasArea(SpellInfo const* info)
    {
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            SpellEffectInfo const& eff = info->Effects[i];
            if (!eff.IsEffect())
                continue;
            if (eff.Effect == SPELL_EFFECT_PERSISTENT_AREA_AURA)
                return true;
            for (SpellImplicitTargetInfo const* target : { &eff.TargetA, &eff.TargetB })
                if (target->GetSelectionCategory() == TARGET_SELECT_CATEGORY_CONE || target->GetSelectionCategory() == TARGET_SELECT_CATEGORY_AREA)
                    return true;
        }
        return false;
    }

    SpellInfo const* AreaSpellOf(SpellInfo const* info)
    {
        if (HasArea(info))
            return info;
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            SpellEffectInfo const& eff = info->Effects[i];
            if (eff.Effect == SPELL_EFFECT_APPLY_AURA && (eff.ApplyAuraName == SPELL_AURA_PERIODIC_TRIGGER_SPELL ||
                    eff.ApplyAuraName == SPELL_AURA_PERIODIC_TRIGGER_SPELL_WITH_VALUE) && eff.TriggerSpell)
                if (SpellInfo const* each = sSpellMgr->GetSpellInfo(eff.TriggerSpell))
                    if (HasArea(each))
                        return each;
        }
        return nullptr;
    }

    void StartBeam(Unit* caster, Spell const* spell)
    {
        Unit* target = spell->m_targets.GetUnitTarget();
        if (!target || target == caster || !target->IsPlayer() || !caster->IsValidAttackTarget(target))
            return;
        SpellInfo const* info = spell->GetSpellInfo();
        uint32 period = 0;
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            SpellEffectInfo const& eff = info->Effects[i];
            if (eff.Effect == SPELL_EFFECT_APPLY_AURA && BeamTick(AuraType(eff.ApplyAuraName)) && eff.Amplitude > 0)
                period = period ? std::min<uint32>(period, uint32(eff.Amplitude)) : uint32(eff.Amplitude);
        }
        if (!period)
            return;                                     // nothing that ticks (a stun, a dummy): as it was
        Beam b;
        b.target = target->GetGUID();
        b.spellId = info->Id;
        b.aimAhead = period > BEAM_AIM_MIN + BEAM_AIM_SLACK ? std::min(BEAM_AIM_MAX, period - BEAM_AIM_SLACK) : period * 2 / 3;
        int32 const duration = info->GetMaxDuration();
        b.until = Now() + uint64(duration > 0 ? duration : 30000) + 2000;
        Telegraph old;
        {
            std::lock_guard<std::mutex> guard(s_beamLock);
            auto const it = s_beams.find(caster->GetGUID());
            if (it != s_beams.end())
                old.ground = it->second.ground;
            s_beams[caster->GetGUID()] = b;
            s_beaming = uint32(s_beams.size());
        }
        HideGround(caster, old, false);
    }

    void EndBeam(Unit const* caster, uint32 spellId)
    {
        Telegraph old;
        {
            std::lock_guard<std::mutex> guard(s_beamLock);
            auto const it = s_beams.find(caster->GetGUID());
            if (it == s_beams.end() || it->second.spellId != spellId)
                return;
            old.ground = it->second.ground;
            s_beams.erase(it);
            s_beaming = uint32(s_beams.size());
        }
        HideGround(caster, old, false);
        Rest(const_cast<Unit*>(caster), s_rest);        // its channel over: a rest before its next attack
    }

    // a player's update: a beam's next tick close - its spot taken where the player is now, its circle filling till then
    void AimBeams(Player* player)
    {
        std::vector<std::pair<ObjectGuid, Beam>> mine;
        uint64 const now = Now();
        {
            std::lock_guard<std::mutex> guard(s_beamLock);
            for (auto it = s_beams.begin(); it != s_beams.end();)
            {
                if (it->second.until < now)
                {
                    it = s_beams.erase(it);         // its channel's end went unseen
                    continue;
                }
                if (it->second.target == player->GetGUID() && !it->second.aimed)
                    mine.emplace_back(it->first, it->second);
                ++it;
            }
            s_beaming = uint32(s_beams.size());
        }
        for (auto const& [casterGuid, b] : mine)
        {
            Unit* caster = ObjectAccessor::GetUnit(*player, casterGuid);
            if (!caster || !caster->IsInWorld())
                continue;
            // the next tick: the channel's aura with a periodic effect, on the player or on the caster (what each tick casts)
            int32 next = -1;
            for (Unit* holder : { static_cast<Unit*>(player), caster })
                if (Aura const* aura = holder->GetAura(b.spellId, casterGuid))
                    for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
                        if (AuraEffect const* eff = aura->GetEffect(i))
                            if (eff->IsPeriodic() && BeamTick(eff->GetAuraType()))
                                next = next < 0 ? eff->GetPeriodicTimer() : std::min(next, eff->GetPeriodicTimer());
            if (next < 0 || uint32(next) > b.aimAhead)
                continue;
            Telegraph t;
            t.spellId = b.spellId;
            t.shape = Shape::Circle;
            Whereabouts(player, t.x, t.y);
            t.z = player->GetPositionZ();
            t.radius = BEAM_RADIUS;
            t.windUp = uint32(std::max(next, 100));
            t.mapId = player->GetMapId();
            t.instanceId = player->GetInstanceId();
            ShowGround(caster, t);
            bool kept = false;
            {
                std::lock_guard<std::mutex> guard(s_beamLock);
                auto const it = s_beams.find(casterGuid);
                if (it != s_beams.end() && it->second.spellId == b.spellId && !it->second.aimed)
                {
                    it->second.aimed = true;
                    it->second.x = t.x;
                    it->second.y = t.y;
                    it->second.ground = t.ground;
                    kept = true;
                }
            }
            if (!kept)
                HideGround(caster, t, false);
        }
    }

    bool ChannelTickMisses(AuraEffect const* eff, Unit* caster)
    {
        if (!s_beaming.load() || !eff || !caster || !BeamTick(eff->GetAuraType()))
            return false;
        uint64 const now = Now();
        Beam b;
        {
            std::lock_guard<std::mutex> guard(s_beamLock);
            auto const it = s_beams.find(caster->GetGUID());
            if (it == s_beams.end() || it->second.spellId != eff->GetId())
                return false;
            if (it->second.judgedAt && now - it->second.judgedAt < BEAM_SAME_TICK)
                return it->second.missed;               // the same tick, another of the spell's effects
            b = it->second;
        }
        Unit* victim = ObjectAccessor::GetUnit(*caster, b.target);
        if (!victim || !victim->IsAlive())
            return false;
        // not aimed (a tick at once, as it begins: no moment to find you), out of its spot, tumbling - a miss; on its spot:
        // the guard may take it
        bool missed = !b.aimed || Evading(victim);
        char why = !b.aimed ? 'U' : missed ? 'E' : 'H';
        bool guarded = false;
        if (!missed)
        {
            float ux = 0.f, uy = 0.f;
            Whereabouts(victim, ux, uy);
            float const reach = BEAM_RADIUS + BodyOf(victim);
            missed = (ux - b.x) * (ux - b.x) + (uy - b.y) * (uy - b.y) > reach * reach;
            if (missed)
                why = 'O';
        }
        if (!missed)
        {
            uint32 const would = std::max<uint32>(uint32(std::max(0, eff->GetAmount())), victim->GetMaxHealth() / 50);
            NikoCraftTanking::Guard kind = NikoCraftTanking::Guard::None;
            bool perfect = false;
            if (NikoCraftTanking::TryGuard(victim, caster, would, true, kind, perfect))
            {
                NikoCraftTanking::AfterGuard(victim, caster, would, perfect);
                guarded = missed = true;
                why = 'G';
            }
        }
        Telegraph spot;
        {
            std::lock_guard<std::mutex> guard(s_beamLock);
            auto const it = s_beams.find(caster->GetGUID());
            if (it != s_beams.end() && it->second.spellId == eff->GetId())
            {
                spot.ground = it->second.ground;
                it->second.ground = ObjectGuid::Empty;
                it->second.aimed = false;
                it->second.judgedAt = now;
                it->second.missed = missed;
                ++(missed ? it->second.misses : it->second.hits);
                if (it->second.why.size() < 32)
                    it->second.why += why;
            }
        }
        HideGround(caster, spot, true);                 // its flash: the tick came
        if (missed)
            caster->SendSpellMiss(victim, eff->GetId(), guarded ? SPELL_MISS_BLOCK : SPELL_MISS_DODGE);
        {
            std::lock_guard<std::mutex> guard(s_lock);
            Tally(caster->GetGUID(), false, !missed, victim->IsPlayer(), victim->IsNPCBot());
        }
        return missed;
    }

    bool Tumbling(Unit const* unit)
    {
        return unit && unit->HasAura(SPELL_TUMBLE);
    }

    void Feinted(Unit* unit)
    {
        if (!unit)
            return;
        std::lock_guard<std::mutex> guard(s_tumbleLock);
        uint64 const now = Now();
        if (s_feint.size() > 256)
            for (auto it = s_feint.begin(); it != s_feint.end();)
                it = it->second < now ? s_feint.erase(it) : std::next(it);
        s_feint[unit->GetGUID()] = now + FEINT_WINDOW;
    }

    bool Evading(Unit const* unit)
    {
        if (!unit)
            return false;
        if (Tumbling(unit))
            return true;
        std::lock_guard<std::mutex> guard(s_tumbleLock);
        auto const it = s_feint.find(unit->GetGUID());
        return it != s_feint.end() && it->second >= Now();
    }

    float TumbleDirection(Unit const* unit)
    {
        // a bot tumbling out of a telegraph: the way out
        if (!unit->IsPlayer() && s_botDodging.load())
        {
            std::lock_guard<std::mutex> guard(s_dodgeLock);
            auto const it = s_botDodges.find(unit->GetGUID());
            if (it != s_botDodges.end() && it->second.step == 1)
                return it->second.heading;
        }
        // ahead / to the left of where it faces, from the keys held; nothing held: straight back
        float ahead = (unit->HasUnitMovementFlag(MOVEMENTFLAG_FORWARD) ? 1.f : 0.f) - (unit->HasUnitMovementFlag(MOVEMENTFLAG_BACKWARD) ? 1.f : 0.f);
        float const left = (unit->HasUnitMovementFlag(MOVEMENTFLAG_STRAFE_LEFT) ? 1.f : 0.f) -
            (unit->HasUnitMovementFlag(MOVEMENTFLAG_STRAFE_RIGHT) ? 1.f : 0.f);
        if (ahead == 0.f && left == 0.f)
            ahead = -1.f;
        return Position::NormalizeOrientation(unit->GetOrientation() + std::atan2(left, ahead));
    }

    void Tumble(Unit* unit)
    {
        if (!unit || !unit->IsInWorld())
            return;
        MobOnTumble(unit);                              // mob mentality: its dodge is down - the pack presses
        // swimming: a player's own flag (the game's - wading in a stream isn't swimming, though the map calls it in water)
        bool const swimming = unit->HasUnitMovementFlag(MOVEMENTFLAG_SWIMMING) || (!unit->IsPlayer() && unit->IsInWater());
        bool const free = swimming || unit->IsFlying();
        // (HasUnitMovementFlag wants every flag it is given: one at a time)
        bool const airborne = !free && (unit->HasUnitMovementFlag(MOVEMENTFLAG_FALLING) || unit->HasUnitMovementFlag(MOVEMENTFLAG_FALLING_FAR));
        // a player - on the ground, mid-jump or swimming: a lunge the way you dodge (the keys held; standing still,
        // straight back) - a knockback your client flies, all of it whatever your keys do, never turning you or your
        // camera, its arc worked out to come down 8 yards on at the ground's height there (TumbleArc), so a ramp doesn't
        // cut it short. It is the one move a real client was seen to make: the server's own moves of a player (a
        // hop, a slide) did nothing in the game or turned the camera, and the client's run sped up stopped with the key.
        // Where the client really came down is watched and told (ReportTumble). Mounted flying: the server's straight
        // move below
        if (Player* player = unit->ToPlayer())
            if (!unit->IsFlying())
            {
                float const heading = TumbleDirection(unit);
                float across = 0.f, up = 0.f, seconds = 0.f, landing = 0.f;
                // sprinting: a dive - further (and its Vigor spent: nikocraft_vigor.cpp)
                float const distance = NikoCraftVigor::DiveDistance(unit, TUMBLE_DISTANCE);
                TumbleArc(unit, heading, airborne, across, up, seconds, landing, distance);
                float x0 = 0.f, y0 = 0.f;
                Whereabouts(unit, x0, y0);
                player->KnockbackFrom(player->GetPositionX() - std::cos(heading), player->GetPositionY() - std::sin(heading), across, up);
                {
                    std::lock_guard<std::mutex> guard(s_tumbleLock);
                    if (s_watch.emplace(player->GetGUID(), TumbleWatch()).second)
                        ++s_watching;
                    TumbleWatch& w = s_watch[player->GetGUID()];
                    w = TumbleWatch();
                    w.x = x0;
                    w.y = y0;
                    w.heading = heading;
                    w.at = Now();
                    w.z = player->GetPositionZ();
                    w.across = across;
                    w.up = up;
                    w.seconds = seconds;
                    w.landing = landing;
                    w.castFlags = player->GetUnitMovementFlags();
                }
                NoteTumble(unit, Acore::StringFormat("knockback heading {:.2f}: {:.1f} yd/s across, {:.1f} up, {:.2f} s, coming down {:+.1f} yd",
                    heading, across, up, seconds, landing));
                return;
            }
        // a creature (no client) or mounted flying: a hop the server moves - the way you face kept the whole time. The spot 8
        // yards along the heading at the ground's own height, and the pathfinder's way there - up and down slopes and
        // steps, around a crate - cut to the roll's length; no way (a wall, a cliff): as far as Blink would get you,
        // straight. Swimming or flying: straight on at your height, short of what is in the way
        float const heading = TumbleDirection(unit);
        float const x0 = unit->GetPositionX(), y0 = unit->GetPositionY(), z0 = unit->GetPositionZ();
        float const tx = x0 + TUMBLE_DISTANCE * std::cos(heading), ty = y0 + TUMBLE_DISTANCE * std::sin(heading);
        Movement::PointsArray points;
        Position end;
        if (free)
        {
            float x = tx, y = ty, z = z0;
            unit->GetMap()->GetObjectHitPos(unit->GetPhaseMask(), x0, y0, z0 + 0.5f, tx, ty, z0 + 0.5f, x, y, z, -0.5f);
            end.Relocate(x, y, z - 0.5f);
        }
        else
        {
            float const tz = unit->GetMap()->GetHeight(unit->GetPhaseMask(), tx, ty, z0 + TUMBLE_DISTANCE, true, TUMBLE_DISTANCE * 2.f);
            if (tz > INVALID_HEIGHT && std::fabs(tz - z0) <= TUMBLE_DISTANCE)     // no steeper than 45 degrees, up or down
            {
                PathGenerator path(unit);
                path.SetPathLengthLimit(TUMBLE_DISTANCE * 2.f);
                if (path.CalculatePath(tx, ty, tz, false) && !(path.GetPathType() & PATHFIND_NOPATH) && path.GetPath().size() >= 2)
                {
                    // the way, cut where the roll's length runs out (a detour around something counts against it)
                    float left = TUMBLE_DISTANCE * TUMBLE_DETOUR;
                    Movement::PointsArray const& way = path.GetPath();
                    points.push_back(way.front());
                    for (size_t i = 1; i < way.size() && left > 0.f; ++i)
                    {
                        G3D::Vector3 const from = points.back(), to = way[i];
                        float const step = (to - from).length();
                        if (step <= left)
                        {
                            points.push_back(to);
                            left -= step;
                        }
                        else
                        {
                            points.push_back(from + (to - from) * (left / step));
                            left = 0.f;
                        }
                    }
                }
            }
            if (points.size() >= 2)
                end.Relocate(points.back().x, points.back().y, points.back().z);
            else
            {
                points.clear();
                end = unit->GetFirstCollisionPosition(TUMBLE_DISTANCE, Position::NormalizeOrientation(heading - unit->GetOrientation()));
            }
        }
        std::string const way = Acore::StringFormat("{} from ({:.1f}, {:.1f}, {:.1f}) heading {:.2f} to ({:.1f}, {:.1f}, {:.1f}), {} points{}",
            free ? "straight (swimming / flying)" : airborne ? "a hop in the air" : "a hop", x0, y0, z0, heading, end.GetPositionX(),
            end.GetPositionY(), end.GetPositionZ(), points.size(), points.size() >= 2 ? "" : " (Blink's collision point)");
        if (unit->GetExactDist2d(end) < TUMBLE_MIN)
        {
            NoteTumble(unit, "no room: " + way);
            return;                                     // a wall right there: no room to roll (the moment of safety stays)
        }

        // held (stunned, a charge or a knockback already moving you, feared...): no hop
        MotionMaster* motion = unit->GetMotionMaster();
        MovementGeneratorType const controlled = motion->GetMotionSlotType(MOTION_SLOT_CONTROLLED);
        if (unit->HasUnitFlag(UNIT_FLAG_DISABLE_MOVE) || unit->HasUnitState(UNIT_STATE_NOT_MOVE) ||
            (controlled != NULL_MOTION_TYPE && controlled != DISTRACT_MOTION_TYPE))
        {
            NoteTumble(unit, Acore::StringFormat("held (controlled slot {}): ", uint32(controlled)) + way);
            return;
        }
        // the hop alone, as the game's jump launches one (MotionMaster::MoveJump): this spline, then the controlled
        // slot waits for it - no second spline (a charge starts its own toward the spot, and that turned you)
        Movement::MoveSplineInit init(unit);
        if (points.size() >= 2)
            init.MovebyPath(points);
        else
            init.MoveTo(end.GetPositionX(), end.GetPositionY(), end.GetPositionZ(), false);
        init.SetVelocity(free ? TUMBLE_SPEED : TUMBLE_HOP_SPEED);
        init.SetOrientationFixed(true);                 // never turned: your facing and camera are yours
        if (!free)
            init.SetParabolic(TUMBLE_HOP, 0.f);         // a hop over the way (its height is added to it: a ramp can't cut it short)
        int32 const ms = init.Launch();
        if (ms > 0)
            motion->Add(new EffectMovementGenerator(0), MOTION_SLOT_CONTROLLED);
        NoteTumble(unit, Acore::StringFormat("{} ms: ", ms) + way);
    }

    void BotUpdate(Creature* bot)
    {
        if (!bot || !s_botDodging.load())
            return;
        ObjectGuid const guid = bot->GetGUID();
        BotDodge d;
        {
            std::lock_guard<std::mutex> guard(s_dodgeLock);
            auto const it = s_botDodges.find(guid);
            if (it == s_botDodges.end())
                return;
            d = it->second;
        }
        uint64 const now = Now();
        if (now >= d.until || !bot->IsAlive() || !bot->IsInWorld() || bot->GetMapId() != d.t.mapId || bot->GetInstanceId() != d.t.instanceId)
        {
            std::lock_guard<std::mutex> guard(s_dodgeLock);
            s_botDodges.erase(guid);
            s_botDodging = uint32(s_botDodges.size());
            return;
        }
        if (now < d.reactAt || bot_ai::CCed(bot, true) || bot->HasUnitState(UNIT_STATE_NOT_MOVE))
            return;                                     // not yet noticed - or it can't move
        auto const store = [&guid, &d](uint8 step) {
            std::lock_guard<std::mutex> guard(s_dodgeLock);
            auto const it = s_botDodges.find(guid);
            if (it != s_botDodges.end())
            {
                it->second.step = step;
                it->second.tries = d.tries;
                it->second.heading = d.heading;
                it->second.tumbleAt = d.tumbleAt;
            }
        };
        auto const run = [bot, &d]() {
            bot->GetMotionMaster()->Add(new PointMovementGenerator<Creature>(1, d.x, d.y, d.z, 0.f, 0.f, nullptr, true));
            ++d.tries;
        };
        switch (d.step)
        {
            case 0:     // it noticed: a cast in the way is dropped, and out it goes at a run
                if (bot->IsNonMeleeSpellCast(false))
                    bot->InterruptNonMeleeSpells(false);
                run();
                store(2);
                return;
            case 1:     // tumbling: the hop over, the rest of the way at a run - if it's still inside
                if (!bot->movespline->Finalized())
                    return;
                if (InsideAt(d.t, bot->GetPositionX(), bot->GetPositionY(), BodyOf(bot)))
                {
                    run();
                    store(2);
                }
                else
                    store(3);
                return;
            case 2:     // running: its Tumble's moment come and still inside - the hop on the way out, and the hit
                        // falls in its moment of safety
                if (d.tumbleAt && now >= d.tumbleAt && InsideAt(d.t, bot->GetPositionX(), bot->GetPositionY(), BodyOf(bot)))
                {
                    // the way out from here (TumbleDirection reads it while it tumbles); the run let go, or it would
                    // take it back once the hop is over
                    d.heading = std::atan2(d.y - bot->GetPositionY(), d.x - bot->GetPositionX());
                    d.tumbleAt = 0;
                    store(1);
                    bot->GetMotionMaster()->MovementExpiredOnSlot(MOTION_SLOT_ACTIVE, false);
                    bot->StopMoving();
                    bot->CastSpell(bot, SPELL_TUMBLE, true);
                    std::lock_guard<std::mutex> guard(s_dodgeLock);
                    s_botTumbleReady[guid] = now + TUMBLE_COOLDOWN;
                    return;
                }
                // there - or stopped on the way by something, then again (three runs at most)
                if (bot->GetExactDist2d(d.x, d.y) < 1.f)
                    store(3);
                else if (bot->movespline->Finalized() && d.tries < 3)
                {
                    run();
                    store(2);
                }
                return;
            default:    // out: it waits there for the attack to land
                return;
        }
    }

    bool BotHolds(Unit const* bot)
    {
        if (!bot || !s_botDodging.load())
            return false;
        uint64 const now = Now();
        std::lock_guard<std::mutex> guard(s_dodgeLock);
        auto const it = s_botDodges.find(bot->GetGUID());
        return it != s_botDodges.end() && now >= it->second.reactAt && now < it->second.until;
    }

    bool BotHoldsCast(Unit const* bot)
    {
        if (!bot || !s_botDodging.load())
            return false;
        uint64 const now = Now();
        std::lock_guard<std::mutex> guard(s_dodgeLock);
        auto const it = s_botDodges.find(bot->GetGUID());
        return it != s_botDodges.end() && now >= it->second.reactAt && now < it->second.until && it->second.step < 3;
    }

    bool Ground(ObjectGuid caster, ObjectGuid* shape, uint32* length, uint32* wait)
    {
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_active.find(caster);
        if (it == s_active.end())
            return false;
        if (shape)
            *shape = it->second.ground;
        if (length)
            *length = it->second.groundLength;
        if (wait)
            *wait = it->second.groundWait;
        return !it->second.ground.IsEmpty();
    }

    void SetGround(bool on)
    {
        s_ground = on;
    }

}
