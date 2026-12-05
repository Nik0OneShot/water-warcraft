/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Treasure - minichests, Glimmershards, the treasure shop, the Bottomless Bag: the hooks; the rules are in
 * game/AI/NpcBots/nikocraft_treasure.cpp.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "GameObjectScript.h"
#include "MiscScript.h"
#include "Player.h"
#include "PlayerScript.h"
#include "ScriptMgr.h"
#include "WorldScript.h"
#include "nikocraft_treasure.h"

class NikoCraft_TreasureWorld : public WorldScript
{
public:
    NikoCraft_TreasureWorld() : WorldScript("NikoCraft_TreasureWorld", { WORLDHOOK_ON_AFTER_CONFIG_LOAD, WORLDHOOK_ON_BEFORE_WORLD_INITIALIZED,
        WORLDHOOK_ON_STARTUP }) { }

    void OnAfterConfigLoad(bool /*reload*/) override { NikoCraftTreasure::LoadConfig(); }

    // the world loaded, the server not open yet: where minichests and chests can go, if asked (one thread, minutes)
    void OnBeforeWorldInitialized() override { NikoCraftTreasure::PickSpotsIfAsked(); }

    void OnStartup() override { NikoCraftTreasure::OnStartup(); }
};

class NikoCraft_TreasurePlayer : public PlayerScript
{
public:
    NikoCraft_TreasurePlayer() : PlayerScript("NikoCraft_TreasurePlayer", { PLAYERHOOK_ON_LOGIN, PLAYERHOOK_ON_LOGOUT, PLAYERHOOK_ON_UPDATE }) { }

    void OnPlayerLogin(Player* player) override { NikoCraftTreasure::OnLogin(player); }

    void OnPlayerLogout(Player* player) override { NikoCraftTreasure::OnLogout(player); }

    // the glitter near a minichest
    void OnPlayerUpdate(Player* player, uint32 diff) override { NikoCraftTreasure::OnPlayerUpdate(player, diff); }
};

// a treasure chest's loot made for the character's level
class NikoCraft_TreasureLoot : public MiscScript
{
public:
    NikoCraft_TreasureLoot() : MiscScript("NikoCraft_TreasureLoot", { MISCHOOK_ON_AFTER_LOOT_TEMPLATE_PROCESS }) { }

    void OnAfterLootTemplateProcess(Loot* loot, LootTemplate const* /*tab*/, LootStore const& /*store*/, Player* lootOwner, bool /*personal*/,
        bool /*noEmptyError*/, uint16 /*lootMode*/) override
    {
        NikoCraftTreasure::OnLootFilled(loot, lootOwner);
    }
};

// the minichest (930300): seen by those who haven't opened it this week, opened with a click
class go_nikocraft_minichest : public GameObjectScript
{
public:
    go_nikocraft_minichest() : GameObjectScript("go_nikocraft_minichest") { }

    GameObjectAI* GetAI(GameObject* go) const override { return NikoCraftTreasure::MinichestAI(go); }
};

void AddSC_nikocraft_treasure()
{
    new NikoCraft_TreasureWorld();
    new NikoCraft_TreasurePlayer();
    new NikoCraft_TreasureLoot();
    new go_nikocraft_minichest();
}
