/*
 * NikoCraft: Eluna dispatch for NPCBots events (RegisterBotEvent).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Hooks.h"
#include "HookHelpers.h"
#include "LuaEngine.h"
#include "BindingMap.h"
#include "ElunaIncludes.h"
#include "ElunaTemplate.h"

using namespace Hooks;

#define START_HOOK(EVENT) \
    if (!IsEnabled())\
        return;\
    auto key = EventKey<BotEvents>(EVENT);\
    if (!BotEventBindings->HasBindingsFor(key))\
        return;\
    LOCK_ELUNA

void Eluna::OnBotSpawn(Creature* bot)
{
    START_HOOK(BOT_EVENT_ON_SPAWN);
    Push(bot);
    CallAllFunctions(BotEventBindings, key);
}

void Eluna::OnBotDespawn(Creature* bot)
{
    START_HOOK(BOT_EVENT_ON_DESPAWN);
    Push(bot);
    CallAllFunctions(BotEventBindings, key);
}

void Eluna::OnBotDeath(Creature* bot, Unit* killer)
{
    START_HOOK(BOT_EVENT_ON_DEATH);
    Push(bot);
    Push(killer);
    CallAllFunctions(BotEventBindings, key);
}

void Eluna::OnBotKill(Creature* bot, Unit* victim)
{
    START_HOOK(BOT_EVENT_ON_KILL);
    Push(bot);
    Push(victim);
    CallAllFunctions(BotEventBindings, key);
}

void Eluna::OnBotEnterCombat(Creature* bot, Unit* target)
{
    START_HOOK(BOT_EVENT_ON_ENTER_COMBAT);
    Push(bot);
    Push(target);
    CallAllFunctions(BotEventBindings, key);
}

void Eluna::OnBotHire(Player* owner, Creature* bot)
{
    START_HOOK(BOT_EVENT_ON_HIRE);
    Push(owner);
    Push(bot);
    CallAllFunctions(BotEventBindings, key);
}

void Eluna::OnBotDismiss(Player* owner, Creature* bot, uint8 removeType)
{
    START_HOOK(BOT_EVENT_ON_DISMISS);
    Push(owner);
    Push(bot);
    Push(uint32(removeType));
    CallAllFunctions(BotEventBindings, key);
}

void Eluna::OnBotReceiveEmote(Creature* bot, Player* player, uint32 textEmote)
{
    START_HOOK(BOT_EVENT_ON_RECEIVE_EMOTE);
    Push(bot);
    Push(player);
    Push(textEmote);
    CallAllFunctions(BotEventBindings, key);
}

void Eluna::OnBotLevelChange(Creature* bot, uint8 oldLevel, uint8 newLevel)
{
    START_HOOK(BOT_EVENT_ON_LEVEL_CHANGE);
    Push(bot);
    Push(uint32(oldLevel));
    Push(uint32(newLevel));
    CallAllFunctions(BotEventBindings, key);
}

void Eluna::OnBotRivalKill(Creature* bot, Player* player, bool botWon, uint32 botKills, uint32 playerKills)
{
    START_HOOK(BOT_EVENT_ON_RIVAL_KILL);
    Push(bot);
    Push(player);
    Push(botWon);
    Push(botKills);
    Push(playerKills);
    CallAllFunctions(BotEventBindings, key);
}

void Eluna::OnBotMilestone(Creature* bot, Player* owner, uint8 kind, uint32 value)
{
    START_HOOK(BOT_EVENT_ON_MILESTONE);
    Push(bot);
    Push(owner);
    Push(uint32(kind));
    Push(value);
    CallAllFunctions(BotEventBindings, key);
}
