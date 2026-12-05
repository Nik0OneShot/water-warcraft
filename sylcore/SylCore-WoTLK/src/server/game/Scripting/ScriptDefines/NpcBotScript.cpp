/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "NpcBotScript.h"
#include "ScriptMgr.h"
#include "ScriptMgrMacros.h"

void ScriptMgr::OnNpcBotSpawn(Creature* bot)
{
    CALL_ENABLED_HOOKS(NpcBotScript, NPCBOTHOOK_ON_SPAWN, script->OnNpcBotSpawn(bot));
}

void ScriptMgr::OnNpcBotDespawn(Creature* bot)
{
    CALL_ENABLED_HOOKS(NpcBotScript, NPCBOTHOOK_ON_DESPAWN, script->OnNpcBotDespawn(bot));
}

void ScriptMgr::OnNpcBotDeath(Creature* bot, Unit* killer)
{
    CALL_ENABLED_HOOKS(NpcBotScript, NPCBOTHOOK_ON_DEATH, script->OnNpcBotDeath(bot, killer));
}

void ScriptMgr::OnNpcBotKill(Creature* bot, Unit* victim)
{
    CALL_ENABLED_HOOKS(NpcBotScript, NPCBOTHOOK_ON_KILL, script->OnNpcBotKill(bot, victim));
}

void ScriptMgr::OnNpcBotEnterCombat(Creature* bot, Unit* target)
{
    CALL_ENABLED_HOOKS(NpcBotScript, NPCBOTHOOK_ON_ENTER_COMBAT, script->OnNpcBotEnterCombat(bot, target));
}

void ScriptMgr::OnNpcBotHire(Player* owner, Creature* bot)
{
    CALL_ENABLED_HOOKS(NpcBotScript, NPCBOTHOOK_ON_HIRE, script->OnNpcBotHire(owner, bot));
}

void ScriptMgr::OnNpcBotDismiss(Player* owner, Creature* bot, uint8 removeType)
{
    CALL_ENABLED_HOOKS(NpcBotScript, NPCBOTHOOK_ON_DISMISS, script->OnNpcBotDismiss(owner, bot, removeType));
}

void ScriptMgr::OnNpcBotReceiveEmote(Creature* bot, Player* player, uint32 textEmote)
{
    CALL_ENABLED_HOOKS(NpcBotScript, NPCBOTHOOK_ON_RECEIVE_EMOTE, script->OnNpcBotReceiveEmote(bot, player, textEmote));
}

void ScriptMgr::OnNpcBotLevelChange(Creature* bot, uint8 oldLevel, uint8 newLevel)
{
    CALL_ENABLED_HOOKS(NpcBotScript, NPCBOTHOOK_ON_LEVEL_CHANGE, script->OnNpcBotLevelChange(bot, oldLevel, newLevel));
}

void ScriptMgr::OnNpcBotMilestone(Creature* bot, Player* owner, uint8 kind, uint32 value)
{
    CALL_ENABLED_HOOKS(NpcBotScript, NPCBOTHOOK_ON_MILESTONE, script->OnNpcBotMilestone(bot, owner, kind, value));
}

void ScriptMgr::OnNpcBotRivalry(Creature* bot, Player* player, bool botWon, uint32 botKills, uint32 playerKills)
{
    CALL_ENABLED_HOOKS(NpcBotScript, NPCBOTHOOK_ON_RIVALRY, script->OnNpcBotRivalry(bot, player, botWon, botKills, playerKills));
}

NpcBotScript::NpcBotScript(char const* name, std::vector<uint16> enabledHooks)
    : ScriptObject(name, NPCBOTHOOK_END)
{
    // If empty - enable all available hooks.
    if (enabledHooks.empty())
        for (uint16 i = 0; i < NPCBOTHOOK_END; ++i)
            enabledHooks.emplace_back(i);

    ScriptRegistry<NpcBotScript>::AddScript(this, std::move(enabledHooks));
}

template class AC_GAME_API ScriptRegistry<NpcBotScript>;
