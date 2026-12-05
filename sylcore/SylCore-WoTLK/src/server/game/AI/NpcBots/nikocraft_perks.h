/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Perk points - classless, phase 2 (docs/CLASSLESS.md in the repack).
 *
 * A classless character (nikocraft_classless.h) earns perk points as it levels: NikoCraft.Perks.PointsPerLevel
 * (100) per level above 1, and one for every NikoCraft.Perks.AchievementPointsPerPoint (10) achievement points -
 * their own pool, apart from talent points. They buy ranks of perks: attributes,
 * Willpower (crowd control on you lasts shorter), weapon families (weapon skill - how often you hit and crit with
 * them), dual wielding, defense, armor, shields, resistances, health, threat, mana, converters (spell power from
 * attack power, attack power from intellect), professions, and life on the road
 * (running speed, falls, flight costs, durability). A rank costs more the
 * higher it is (25, 50, 100, 200, 400) and the higher ranks need a level (1, 10, 20, 40, 60). A perk goes on past
 * its ranks (all your points into Stamina): every rank after the fifth costs 400 and needs level 60 - the
 * percentages that would break the game stop short (Willpower at 75 %, Discretion at 90 %, the road at 100 %).
 * Taking ranks back is free, one at a time or all at once. Players only: bots never have perks.
 *
 * The effects are the server's own stat and skill modifiers (applied at login and when a rank changes, never
 * saved in the character's stats), so the character sheet shows them. Ranks are saved in
 * character_nikocraft_perks.
 *
 * The talent window's Perks tab (addon/NikoCraftTalents) talks to this with addon messages, prefix "NCPerks"
 * (ChatHandler.cpp hands them here):
 *   client -> server                   server -> client
 *   C            the perk list          K<tab>costs<tab>levels                 (per rank; past them, the last)
 *                                       P<tab>part<tab>last 0|1<tab>id|category|name|ranks|step|text;...
 *                                       (ranks: the perk's own; ranks past them can be bought too)
 *   Q            the state              S<tab>total<tab>free<tab>id:rank,id:rank...
 *   L<tab>id     one more rank          R<tab>1|0<tab>message, then the state
 *   U<tab>id     one rank back (free)   R<tab>1|0<tab>message, then the state
 *   X            all back (free)        R<tab>1|0<tab>message, then the state
 * In a perk's text, {v} is its effect at the rank shown (step x rank).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_PERKS_H
#define NIKOCRAFT_PERKS_H

#include "Define.h"
#include <string>

class Player;
class WorldSession;

namespace NikoCraftPerks
{
    // the mechanics Willpower shortens: charm, disorient, fear, root, silence, sleep, snare, stun, freeze,
    // knockout, polymorph, banish, horror, daze, sap
    constexpr uint32 CROWD_CONTROL_MECHANICS = (1 << 1) | (1 << 2) | (1 << 5) | (1 << 7) | (1 << 9) | (1 << 10) |
        (1 << 11) | (1 << 12) | (1 << 13) | (1 << 14) | (1 << 17) | (1 << 18) | (1 << 24) | (1 << 27) | (1 << 30);

    void LoadConfig();

    // a classless player's perks: loaded and applied at login, dropped at logout, deleted with the character
    void OnLogin(Player* player);
    void OnLogout(Player* player);
    void OnDelete(uint32 guidLow);
    // a skill was learned (a profession, a weapon): its perk bonus goes on
    void OnSkillsChanged(Player* player);

    uint32 TotalPoints(Player const* player);
    uint32 FreePoints(Player const* player);
    uint8 Rank(Player const* player, uint32 perkId);
    bool Learn(Player* player, uint32 perkId, std::string& message);
    bool Unlearn(Player* player, uint32 perkId, std::string& message);
    void ResetAll(Player* player);

    // percent crowd control on this player is shortened by (Unit::ModSpellDuration; any thread)
    int32 WillpowerPct(Player const* player);
    // life on the road (any thread): percent faster running, swimming and flying (Unit::UpdateSpeed), less fall
    // damage (Player::HandleFall), cheaper flights (Player::ActivateTaxiPathTo), slower durability loss
    // (Player::DurabilityLoss / DurabilityPointsLoss)
    int32 SpeedPct(Player const* player);
    // Vigor (nikocraft_vigor.cpp, any thread): percent faster back (Second Wind), percent cheaper (Light Strikes), Vigor
    // back for each melee ability landed and a tenth of the regen a point right after spending (Battle Rhythm)
    int32 VigorRegenPct(Player const* player);
    int32 VigorCostPct(Player const* player);
    int32 VigorRhythm(Player const* player);
    int32 FallDamagePct(Player const* player);
    int32 FlightCostPct(Player const* player);
    int32 DurabilityPct(Player const* player);
    // perk points from achievements (part of TotalPoints)
    uint32 AchievementPoints(Player const* player);
    // threat this player causes, percent more (Menace) or less (Discretion) - Unit::ApplyTotalThreatModifier
    int32 ThreatPct(Player const* player);
    // converters: percent of the attack power added to spell power and healing (Battlemage - Unit::SpellBaseDamage /
    // HealingBonusDone), percent of the intellect added to attack power (Spellblade - Player::UpdateAttackPowerAndDamage)
    int32 SpellPowerFromAttackPowerPct(Player const* player);
    int32 AttackPowerFromIntellectPct(Player const* player);

    // ChatHandler.cpp: true if msg was one of the Perks tab's addon messages (handled)
    bool HandleAddonMessage(WorldSession* session, std::string const& msg);
}

#endif
