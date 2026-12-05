/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Daily routines of the roaming regulars: GM command. The logic lives in
 * src/server/game/AI/NpcBots/nikocraft_routines.cpp.
 *
 *   .botroutine                          what the selected roaming bot is up to
 *   .botroutine town|inn|camp|fly|gather|stop   make it do that now
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Chat.h"
#include "CommandScript.h"
#include "Creature.h"
#include "ScriptMgr.h"
#include "bot_ai.h"
#include "nikocraft_routines.h"

using namespace Acore::ChatCommands;

class NikoCraft_RoutinesCommands : public CommandScript
{
public:
    NikoCraft_RoutinesCommands() : CommandScript("NikoCraft_RoutinesCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "botroutine", HandleBotRoutineCommand, SEC_GAMEMASTER, Console::No },
        };
        return commandTable;
    }

    static bool HandleBotRoutineCommand(ChatHandler* handler, Optional<std::string> arg)
    {
        Creature* bot = handler->getSelectedCreature();
        if (!bot || !bot->IsNPCBot() || !bot->GetBotAI() || !bot->IsWandererBot() || !bot->IsFreeBot())
        {
            handler->SendSysMessage("Select a roaming bot first.");
            return true;
        }
        if (!NikoCraftRoutines::Enabled())
            handler->SendSysMessage("(Routines are turned off: NpcBot.NikoCraft.Routines.Enable)");

        if (arg)
        {
            if (bot->GetBotAI()->NikoRoutineForce(*arg))
                handler->PSendSysMessage("{} goes: {}.", bot->GetName(), *arg);
            else
                handler->PSendSysMessage("{} can't do '{}' here (town/inn/camp/fly/gather/stop - fly needs a flight master nearby, camp the wild).",
                    bot->GetName(), *arg);
        }
        handler->SendSysMessage(bot->GetBotAI()->NikoRoutineDescribe());
        return true;
    }
};

void AddSC_nikocraft_routines()
{
    new NikoCraft_RoutinesCommands();
}
