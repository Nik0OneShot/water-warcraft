/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * NpcBotScript: script hooks for NPCBots events (hired, wandering, BG and dungeon bots).
 * Lets C++ modules and the Lua engine (Eluna) react to what bots do.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef SCRIPT_OBJECT_NPCBOT_SCRIPT_H_
#define SCRIPT_OBJECT_NPCBOT_SCRIPT_H_

#include "ScriptObject.h"
#include <vector>

class Creature;
class Player;
class Unit;

enum NpcBotHook
{
    NPCBOTHOOK_ON_SPAWN,
    NPCBOTHOOK_ON_DESPAWN,
    NPCBOTHOOK_ON_DEATH,
    NPCBOTHOOK_ON_KILL,
    NPCBOTHOOK_ON_ENTER_COMBAT,
    NPCBOTHOOK_ON_HIRE,
    NPCBOTHOOK_ON_DISMISS,
    NPCBOTHOOK_ON_RECEIVE_EMOTE,
    NPCBOTHOOK_ON_LEVEL_CHANGE,
    NPCBOTHOOK_ON_MILESTONE,
    NPCBOTHOOK_ON_RIVALRY,
    NPCBOTHOOK_END
};

class NpcBotScript : public ScriptObject
{
protected:
    NpcBotScript(char const* name, std::vector<uint16> enabledHooks = std::vector<uint16>());

public:
    [[nodiscard]] bool IsDatabaseBound() const override { return false; }

    // Bot entered the world (spawned, teleported in, generated for a BG/dungeon/wandering)
    virtual void OnNpcBotSpawn(Creature* /*bot*/) { }
    // Bot is about to leave the world (despawn, teleport out, unload)
    virtual void OnNpcBotDespawn(Creature* /*bot*/) { }
    // Bot died; killer may be null
    virtual void OnNpcBotDeath(Creature* /*bot*/, Unit* /*killer*/) { }
    // Bot killed a unit
    virtual void OnNpcBotKill(Creature* /*bot*/, Unit* /*victim*/) { }
    // Bot entered combat with a target
    virtual void OnNpcBotEnterCombat(Creature* /*bot*/, Unit* /*target*/) { }
    // Player successfully hired the bot
    virtual void OnNpcBotHire(Player* /*owner*/, Creature* /*bot*/) { }
    // Bot is being removed from its owner; removeType is BotRemoveType (0 logout, 1 dismiss, 2 unsummon, 3 unbind, 4 can't afford)
    virtual void OnNpcBotDismiss(Player* /*owner*/, Creature* /*bot*/, uint8 /*removeType*/) { }
    // A player used a text emote (/wave, /dance, ...) on the bot; textEmote is a TextEmotes id
    virtual void OnNpcBotReceiveEmote(Creature* /*bot*/, Player* /*player*/, uint32 /*textEmote*/) { }
    // Bot's level changed while in the world (e.g. a wandering bot leveled up)
    virtual void OnNpcBotLevelChange(Creature* /*bot*/, uint8 /*oldLevel*/, uint8 /*newLevel*/) { }

    // NikoCraft bond: a hired bot reached a milestone with its owner (NikoCraftBond::MilestoneKind)
    virtual void OnNpcBotMilestone(Creature* /*bot*/, Player* /*owner*/, uint8 /*kind*/, uint32 /*value*/) { }

    // NikoCraft rivals: a regular roaming bot killed a player (botWon) or was killed by them; totals after the kill
    virtual void OnNpcBotRivalry(Creature* /*bot*/, Player* /*player*/, bool /*botWon*/, uint32 /*botKills*/, uint32 /*playerKills*/) { }
};

#endif
