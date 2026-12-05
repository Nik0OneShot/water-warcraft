/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Duels with and between bots: hooks and the .duel command. The logic lives in
 * src/server/game/AI/NpcBots/nikocraft_duels.cpp.
 *
 *   .duel           challenge the bot you target (a roaming bot of your faction, or one of your own bots)
 *   .duel accept    accept a bot's challenge (or /bow at it)
 *   .duel decline   refuse it
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Chat.h"
#include "CommandScript.h"
#include "Creature.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "WorldSession.h"
#include "nikocraft_duels.h"

using namespace Acore::ChatCommands;

class NikoCraft_DuelsWorld : public WorldScript
{
public:
    NikoCraft_DuelsWorld() : WorldScript("NikoCraft_DuelsWorld", { WORLDHOOK_ON_UPDATE }) { }

    void OnUpdate(uint32 diff) override { NikoCraftDuels::Update(diff); }
};

class NikoCraft_DuelsUnit : public UnitScript
{
public:
    NikoCraft_DuelsUnit() : UnitScript("NikoCraft_DuelsUnit", true, { UNITHOOK_ON_DAMAGE }) { }

    void OnDamage(Unit* attacker, Unit* victim, uint32& damage) override
    {
        NikoCraftDuels::OnDamage(attacker, victim, damage);
    }
};

class NikoCraft_DuelsBot : public NpcBotScript
{
public:
    NikoCraft_DuelsBot() : NpcBotScript("NikoCraft_DuelsBot", { NPCBOTHOOK_ON_RECEIVE_EMOTE }) { }

    // /bow at a bot that challenged you accepts
    void OnNpcBotReceiveEmote(Creature* bot, Player* player, uint32 textEmote) override
    {
        if (textEmote == TEXT_EMOTE_BOW && bot && player)
            NikoCraftDuels::PlayerAccept(player, bot);
    }
};

class NikoCraft_DuelsCommands : public CommandScript
{
public:
    NikoCraft_DuelsCommands() : CommandScript("NikoCraft_DuelsCommands") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable commandTable =
        {
            { "duel", HandleDuelCommand, SEC_PLAYER, Console::No },
        };
        return commandTable;
    }

    static bool HandleDuelCommand(ChatHandler* handler, Optional<std::string> arg)
    {
        Player* player = handler->GetSession() ? handler->GetSession()->GetPlayer() : nullptr;
        if (!player)
            return false;

        if (arg && *arg == "accept")
        {
            if (!NikoCraftDuels::PlayerAccept(player))
                handler->SendSysMessage("|cffff8000[Duel]|r Nobody has challenged you.");
            return true;
        }
        if (arg && *arg == "decline")
        {
            if (!NikoCraftDuels::PlayerDecline(player))
                handler->SendSysMessage("|cffff8000[Duel]|r Nobody has challenged you.");
            return true;
        }

        Unit* target = player->GetSelectedUnit();
        NikoCraftDuels::PlayerChallenge(handler, player, target ? target->ToCreature() : nullptr);
        return true;
    }
};

void AddSC_nikocraft_duels()
{
    new NikoCraft_DuelsWorld();
    new NikoCraft_DuelsUnit();
    new NikoCraft_DuelsBot();
    new NikoCraft_DuelsCommands();
}
