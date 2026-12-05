/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The Death Knight conversion's scripts (the story: game/AI/NpcBots/nikocraft_deathknight.h):
 *   npc_nikocraft_dreadlord_watcher  at Grand Crusader Dathrohan's spot in Stratholme: a player on "The Dreadlord's
 *                                    Mask" with the 20 kills (or on "Kneel Before the King") comes close - the
 *                                    Grand Crusader drops the mask (he is hidden; a friendly Balnazzar stands in
 *                                    his place for five minutes, then the Grand Crusader is back)
 *   npc_nikocraft_balnazzar          ends the second quest, gives the third, sends you to the Lich King
 *   npc_nikocraft_mordelyn           at Stratholme's gates: sends you again if you refused him
 *   npc_nikocraft_throne_lich_king   waits in Acherus, in a phase of your own: submit or refuse
 *   npc_nikocraft_loyal_innkeeper    the Lich King's knight's hearth in Acherus
 *   npc_nikocraft_loyal_gryphon      the Master's wings: Wingmaster Kral in Acherus and the Bonewing Keepers at the
 *                                    Scourge's posts in Northrend fly a knight between them
 *   nikocraft_deathknight_player     the Acherus phase, the logout, the first login as a Death Knight; the starter chain's
 *                                    and the knight's questline's credits (Wintergarde's dead rise), the knight's mount
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_deathknight.h"
#include "nikocraft_classless.h"
#include "Chat.h"
#include "DatabaseEnv.h"
#include "GameTime.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "ScriptMgr.h"
#include "ScriptedCreature.h"
#include "ScriptedGossip.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "TemporarySummon.h"

using namespace NikoCraftDeathKnight;

namespace
{
    enum : uint32
    {
        NPC_DATHROHAN            = 10812,
        SPELL_TEACH_DEATH_GATE   = 58351,    // the Lich King's touch: stun and a black screen (10 s), teaches Death Gate
        SPELL_DEATH_GATE         = 50977,
        SPELL_RUNEFORGING        = 53428,
        MAP_ACHERUS              = 609,

        TEXT_BALNAZZAR           = 930003,
        TEXT_LICH_KING           = 930004,
        TEXT_LICH_KING_NOT_YOU   = 930005,
        TEXT_MORDELYN            = 930002,
        TEXT_MORDELYN_KNIGHT     = 930011,   // to a Death Knight (the starter chain)

        SPELL_SUMMON_DEATHCHARGER = 52382,   // the stock reward: the Acherus Deathcharger, Journeyman Riding (riding up to 150)
        SPELL_DEATHCHARGER       = 48778,
        ZONE_EASTERN_PLAGUELANDS = 139,
        ZONE_WESTERN_PLAGUELANDS = 28,
        MAP_STRATHOLME           = 329,

        ACTION_TO_THE_KING       = GOSSIP_ACTION_INFO_DEF + 1,
        ACTION_SUBMIT            = GOSSIP_ACTION_INFO_DEF + 2,
        ACTION_REFUSE            = GOSSIP_ACTION_INFO_DEF + 3,
        ACTION_PLEDGE            = GOSSIP_ACTION_INFO_DEF + 4,  // the Lich King's knight: The Voice Remains
        ACTION_HOME              = GOSSIP_ACTION_INFO_DEF + 5,
        ACTION_FLY               = GOSSIP_ACTION_INFO_DEF + 100,  // + the flight's index (KnightFlights)

        TEXT_WINGS               = 930701,   // the Master's wings, to a knight
        TEXT_WINGS_NOT_YOU       = 930702,   // ... to anyone else
        SPELL_JOURNEYMAN_RIDING  = 33391,    // riding 150: the knight's last mount needs it
    };

    // where you stand before the Lich King (a Death Knight's first spot in Acherus), where he stands (the stock
    // Lich King's spot - hidden from the scene's phase), and where a refusal sends you (Stratholme's gates)
    Position const THRONE_PLAYER = { 2355.84f, -5664.77f, 426.028f, 3.66f };
    Position const THRONE_KING = { 2345.3f, -5671.68f, 426.114f, 0.58f };
    WorldLocation const GATES(0, 3235.46f, -4050.6f, 108.45f, 1.935f);

    char const* const CONVERTED = "Your character has been converted to a Death Knight. Log back in to endure the new you!";

    bool OnKneel(Player const* player)
    {
        return player->GetQuestStatus(QUEST_KNEEL) == QUEST_STATUS_INCOMPLETE;
    }

    // a character the Lich King takes: a classless Adventurer on the last quest
    bool Eligible(Player const* player)
    {
        return OnKneel(player) && player->getClass() != CLASS_DEATH_KNIGHT && NikoCraftClassless::Is(player) && !Pending(player);
    }

    // Grand Crusader Dathrohan shows his true face to a player on the second quest with the kills, with it done and not
    // handed in yet (a player who left before handing it to Balnazzar comes back to him), or on the third
    bool WantsBalnazzar(Player* player)
    {
        QuestStatus const mask = player->GetQuestStatus(QUEST_MASK);
        if (mask == QUEST_STATUS_INCOMPLETE)
            return player->GetReqKillOrCastCurrentCount(QUEST_MASK, CREDIT_SCARLET) >= SCARLET_NEEDED;
        return mask == QUEST_STATUS_COMPLETE || OnKneel(player);
    }

    // the scene in Acherus: a phase of its own (the stock Lich King and the Death Knights' starting quests stay out
    // of it) with the Lich King waiting - always a new one: the one you refused may still stand there (nothing in
    // Acherus is updated while you are away, so his despawn waits for your return)
    void PrepareThrone(Player* player)
    {
        if (!OnKneel(player) && !OnLoyalQuest(player))     // the conversion's kneel, or the knight keeping his voice
            return;
        player->SetPhaseMask(PHASE_THRONE, true);
        std::list<Creature*> old;
        player->GetCreatureListWithEntryInGrid(old, NPC_LICH_KING, 100.f);
        for (Creature* king : old)
            king->DespawnOrUnsummon();
        player->SummonCreature(NPC_LICH_KING, THRONE_KING, TEMPSUMMON_TIMED_DESPAWN, 10 * MINUTE * IN_MILLISECONDS);
    }

    void SendToThrone(Player* player)
    {
        if (player->GetMapId() == MAP_ACHERUS)
        {
            player->NearTeleportTo(THRONE_PLAYER.GetPositionX(), THRONE_PLAYER.GetPositionY(), THRONE_PLAYER.GetPositionZ(), THRONE_PLAYER.GetOrientation());
            PrepareThrone(player);
            return;
        }
        player->TeleportTo(MAP_ACHERUS, THRONE_PLAYER.GetPositionX(), THRONE_PLAYER.GetPositionY(), THRONE_PLAYER.GetPositionZ(), THRONE_PLAYER.GetOrientation());
    }

    // the starter chain: a rune engraved - a Runeforging spell that enchants your weapon
    bool IsRune(SpellInfo const* spell)
    {
        if (!spell || !spell->HasEffect(SPELL_EFFECT_ENCHANT_ITEM))
            return false;
        auto const bounds = sSpellMgr->GetSkillLineAbilityMapBounds(spell->Id);
        for (auto it = bounds.first; it != bounds.second; ++it)
            if (it->second->SkillLine == SKILL_RUNEFORGING)
                return true;
        return false;
    }

    // ... the Scourge of Knight of the Ebon Blade: an undead enemy in the Plaguelands or in Stratholme
    bool IsPlaguelandsScourge(Player* player, Creature* killed)
    {
        if (killed->IsNPCBotOrPet() || killed->GetCreatureType() != CREATURE_TYPE_UNDEAD || !killed->IsHostileTo(player))
            return false;
        uint32 const zone = killed->GetZoneId();
        return zone == ZONE_EASTERN_PLAGUELANDS || zone == ZONE_WESTERN_PLAGUELANDS || killed->GetMapId() == MAP_STRATHOLME;
    }

    // logged out at the next session update (WorldSession::Update - the safe place for it)
    void LogOutSoon(Player* player, uint32 seconds)
    {
        player->GetSession()->SetLogoutStartTime(time_t(GameTime::GetGameTime().count()) - 20 + time_t(seconds));
    }

    // the knight's questline, The Harvest of Wintergarde: a slain defender rises where he fell as a Risen Wintergarde
    // Defender and follows the knight for a minute. It keeps its own faction, the Scourge's: Wintergarde's foe (it goes for
    // the 7th Legion on its own), a friend of the Scourge's siege lines around it, and of the knight and its bots (they see
    // the Scourge through the knight's forced reactions - a bot's reactions are its owner's)
    void RaiseDefender(Player* knight, Creature* fallen)
    {
        TempSummon* risen = knight->SummonCreature(NPC_RISEN_DEFENDER, fallen->GetPositionX(), fallen->GetPositionY(), fallen->GetPositionZ(),
            fallen->GetOrientation(), TEMPSUMMON_TIMED_OR_DEAD_DESPAWN, MINUTE * IN_MILLISECONDS);
        if (!risen)
            return;
        risen->SetReactState(REACT_AGGRESSIVE);
        risen->GetMotionMaster()->MoveFollow(knight, 3.f, frand(0.f, 2.f * float(M_PI)));
    }
}

class npc_nikocraft_dreadlord_watcher : public CreatureScript
{
public:
    npc_nikocraft_dreadlord_watcher() : CreatureScript("npc_nikocraft_dreadlord_watcher") { }

    struct npc_nikocraft_dreadlord_watcherAI : public ScriptedAI
    {
        explicit npc_nikocraft_dreadlord_watcherAI(Creature* creature) : ScriptedAI(creature) { }

        enum { EVENT_REVEAL = 1 };

        void Reset() override { }
        void AttackStart(Unit* /*who*/) override { }
        void MoveInLineOfSight(Unit* /*who*/) override { }

        void UpdateAI(uint32 diff) override
        {
            _events.Update(diff);
            if (_events.ExecuteEvent() == EVENT_REVEAL)
                Reveal();

            if (_scan > diff)
            {
                _scan -= diff;
                return;
            }
            _scan = 1000;
            Scan();
        }

    private:
        // a player near who came for Balnazzar (the conversion's second quest with its kills, or its third)
        Player* Wanting(float range) const
        {
            for (auto const& ref : me->GetMap()->GetPlayers())
                if (Player* p = ref.GetSource())
                    if (p->IsAlive() && p->IsInWorld() && me->IsWithinDist(p, range) && WantsBalnazzar(p))
                        return p;
            return nullptr;
        }

        void Scan()
        {
            if (_revealing)
                return;
            Creature* balnazzar = ObjectAccessor::GetCreature(*me, _balnazzar);
            if (balnazzar && balnazzar->IsAlive())
            {
                // nobody near who came for him (the one he sent to the Lich King is long gone): back behind the mask - his
                // five minutes only pass while someone is near, so a Death Knight back for his horn would find him
                // still standing there and the Grand Crusader hidden (found by the self test, 2026-11-27)
                if (!Wanting(40.f))
                {
                    balnazzar->DespawnOrUnsummon();
                    _balnazzar.Clear();
                    Restore();
                }
                return;
            }
            if (!_balnazzar.IsEmpty())
            {
                // he went back behind the mask
                _balnazzar.Clear();
                Restore();
            }
            Player* who = Wanting(30.f);
            if (!who)
                return;
            Creature* dathrohan = me->FindNearestCreature(NPC_DATHROHAN, 60.f, true);
            if (dathrohan && dathrohan->IsInCombat())
                return;
            _revealing = true;
            _dathrohan = dathrohan ? dathrohan->GetGUID() : ObjectGuid::Empty;
            if (dathrohan)
            {
                dathrohan->SetFacingToObject(who);
                dathrohan->Say("You are no crusader. I can smell the grave on your soul...", LANG_UNIVERSAL);
                dathrohan->HandleEmoteCommand(EMOTE_ONESHOT_LAUGH);
            }
            _events.ScheduleEvent(EVENT_REVEAL, dathrohan ? 3s : 1s);
        }

        void Reveal()
        {
            _revealing = false;
            Position at = me->GetPosition();
            if (Creature* dathrohan = ObjectAccessor::GetCreature(*me, _dathrohan))
                if (dathrohan->IsAlive() && !dathrohan->IsInCombat())
                {
                    at = dathrohan->GetPosition();
                    Hide(dathrohan);
                }
            TempSummon* balnazzar = me->SummonCreature(NPC_BALNAZZAR, at, TEMPSUMMON_TIMED_DESPAWN, 5 * MINUTE * IN_MILLISECONDS);
            if (!balnazzar)
            {
                Restore();
                return;
            }
            _balnazzar = balnazzar->GetGUID();
            balnazzar->Say("Enough of this mask. So... the Cult sends me a gift for the Lich King. How very thoughtful.", LANG_UNIVERSAL);
            for (auto const& ref : me->GetMap()->GetPlayers())
                if (Player* p = ref.GetSource())
                    if (me->IsWithinDist(p, 40.f) && p->GetQuestStatus(QUEST_MASK) == QUEST_STATUS_INCOMPLETE &&
                        p->GetReqKillOrCastCurrentCount(QUEST_MASK, CREDIT_SCARLET) >= SCARLET_NEEDED)
                        p->KilledMonsterCredit(CREDIT_CONFRONT);
        }

        // the Grand Crusader steps out of the world while Balnazzar talks (nobody sees, hits or angers him)
        void Hide(Creature* dathrohan)
        {
            dathrohan->SetVisible(false);
            dathrohan->SetReactState(REACT_PASSIVE);
            dathrohan->SetUnitFlag(UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_NON_ATTACKABLE);
            _hidden = true;
        }

        void Restore()
        {
            if (!_hidden)
                return;
            _hidden = false;
            if (Creature* dathrohan = ObjectAccessor::GetCreature(*me, _dathrohan))
            {
                dathrohan->RemoveUnitFlag(UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_NON_ATTACKABLE);
                dathrohan->SetReactState(REACT_AGGRESSIVE);
                dathrohan->SetVisible(true);
            }
        }

        EventMap _events;
        uint32 _scan = 1000;
        bool _revealing = false;
        bool _hidden = false;
        ObjectGuid _dathrohan;
        ObjectGuid _balnazzar;
    };

    CreatureAI* GetAI(Creature* creature) const override
    {
        return new npc_nikocraft_dreadlord_watcherAI(creature);
    }
};

class npc_nikocraft_balnazzar : public CreatureScript
{
public:
    npc_nikocraft_balnazzar() : CreatureScript("npc_nikocraft_balnazzar") { }

    bool OnGossipHello(Player* player, Creature* creature) override
    {
        if (creature->IsQuestGiver())
            player->PrepareQuestMenu(creature->GetGUID());
        if (OnKneel(player))
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "I am ready. Send me to the Lich King.", GOSSIP_SENDER_MAIN, ACTION_TO_THE_KING);
        SendGossipMenuFor(player, TEXT_BALNAZZAR, creature->GetGUID());
        return true;
    }

    bool OnGossipSelect(Player* player, Creature* creature, uint32 /*sender*/, uint32 action) override
    {
        CloseGossipMenuFor(player);
        if (action == ACTION_TO_THE_KING && OnKneel(player))
        {
            creature->Say("Then go. Kneel or crawl - it is all the same to me.", LANG_UNIVERSAL);
            SendToThrone(player);
        }
        return true;
    }

    bool OnQuestAccept(Player* player, Creature* creature, Quest const* quest) override
    {
        if (quest->GetQuestId() == QUEST_KNEEL)
            creature->Say(Acore::StringFormat("Tell me when you are ready, {}.", player->GetName()), LANG_UNIVERSAL);
        return false;
    }
};

class npc_nikocraft_mordelyn : public CreatureScript
{
public:
    npc_nikocraft_mordelyn() : CreatureScript("npc_nikocraft_mordelyn") { }

    bool OnGossipHello(Player* player, Creature* creature) override
    {
        if (creature->IsQuestGiver())
            player->PrepareQuestMenu(creature->GetGUID());
        if (OnKneel(player))
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "Send me to the Lich King again.", GOSSIP_SENDER_MAIN, ACTION_TO_THE_KING);
        if (OnLoyalQuest(player))
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "The voice still speaks. Send me to the Master.", GOSSIP_SENDER_MAIN, ACTION_TO_THE_KING);
        SendGossipMenuFor(player, player->getClass() == CLASS_DEATH_KNIGHT ? TEXT_MORDELYN_KNIGHT : TEXT_MORDELYN, creature->GetGUID());
        return true;
    }

    bool OnGossipSelect(Player* player, Creature* creature, uint32 /*sender*/, uint32 action) override
    {
        CloseGossipMenuFor(player);
        if (action == ACTION_TO_THE_KING && OnKneel(player))
        {
            creature->Say("Back you go. Do not keep him waiting this time.", LANG_UNIVERSAL);
            SendToThrone(player);
        }
        else if (action == ACTION_TO_THE_KING && OnLoyalQuest(player))
        {
            creature->Say("Then you are His, as I am. Go. He has been waiting.", LANG_UNIVERSAL);
            SendToThrone(player);
        }
        return true;
    }
};

class npc_nikocraft_throne_lich_king : public CreatureScript
{
public:
    npc_nikocraft_throne_lich_king() : CreatureScript("npc_nikocraft_throne_lich_king") { }

    struct npc_nikocraft_throne_lich_kingAI : public ScriptedAI
    {
        explicit npc_nikocraft_throne_lich_kingAI(Creature* creature) : ScriptedAI(creature) { }

        enum { EVENT_KNEEL = 1, EVENT_STRIKE, EVENT_MESSAGE, EVENT_LOGOUT, EVENT_SEND_BACK };

        void Reset() override { }
        void AttackStart(Unit* /*who*/) override { }
        void MoveInLineOfSight(Unit* /*who*/) override { }

        void IsSummonedBy(WorldObject* summoner) override
        {
            if (Player* player = summoner ? summoner->ToPlayer() : nullptr)
            {
                me->SetFacingToObject(player);
                if (OnLoyalQuest(player))
                    me->Yell("The dreadlord's last word could not silence me in you. Good. Come, knight - and choose.", LANG_UNIVERSAL);
                else
                    me->Yell("So. The dreadlord sends me a stray. Come closer, mortal - kneel, or walk away. I will not ask twice.", LANG_UNIVERSAL);
            }
        }

        // the player submitted: the quest is rewarded now (that and the pending class go into the same save)
        void Submit(Player* player)
        {
            if (!_player.IsEmpty() || !player)
                return;
            if (!player->GetQuestRewardStatus(QUEST_KNEEL))
            {
                if (!Eligible(player))
                    return;
                player->KilledMonsterCredit(CREDIT_KNEEL);
                Quest const* quest = sObjectMgr->GetQuestTemplate(QUEST_KNEEL);
                if (quest && player->GetQuestStatus(QUEST_KNEEL) == QUEST_STATUS_COMPLETE && player->CanRewardQuest(quest, false))
                    player->RewardQuest(quest, 0, me, false);
                if (!player->GetQuestRewardStatus(QUEST_KNEEL))
                    return;
            }
            MarkPending(player);
            CharacterDatabase.Execute("REPLACE INTO character_nikocraft_deathknight (guid, convertedAt, welcomed) VALUES ({}, UNIX_TIMESTAMP(), 0)",
                player->GetGUID().GetCounter());
            LOG_INFO("module", "NikoCraft: {} submitted to the Lich King - a Death Knight after the logout", player->GetName());
            _player = player->GetGUID();
            me->SetFacingToObject(player);
            me->Say("Then kneel.", LANG_UNIVERSAL);
            player->SetStandState(UNIT_STAND_STATE_KNEEL);
            _events.ScheduleEvent(EVENT_STRIKE, 3s);
            _events.ScheduleEvent(EVENT_MESSAGE, 5s);
            _events.ScheduleEvent(EVENT_LOGOUT, 9s);
        }

        void Refuse(Player* player)
        {
            if (!_player.IsEmpty() || !player)
                return;
            _player = player->GetGUID();
            _refused = true;
            me->Say("Then crawl back to your little life. You will return. They always do.", LANG_UNIVERSAL);
            _events.ScheduleEvent(EVENT_SEND_BACK, 3s);
        }

        void UpdateAI(uint32 diff) override
        {
            _events.Update(diff);
            while (uint32 const event = _events.ExecuteEvent())
            {
                Player* player = ObjectAccessor::GetPlayer(*me, _player);
                if (!player)
                {
                    _events.Reset();
                    me->DespawnOrUnsummon(1000);
                    return;
                }
                switch (event)
                {
                    case EVENT_STRIKE:
                        me->Yell("Die... and rise, Death Knight!", LANG_UNIVERSAL);
                        // on yourself: it is a harmful spell (a stun), and a friendly Lich King that can't be fought
                        // can't land one on you
                        player->CastSpell(player, SPELL_TEACH_DEATH_GATE, true);
                        if (!player->HasAura(SPELL_TEACH_DEATH_GATE))
                            player->AddAura(SPELL_TEACH_DEATH_GATE, player);
                        if (!player->HasSpell(SPELL_DEATH_GATE))
                            player->learnSpell(SPELL_DEATH_GATE);
                        player->SetStandState(UNIT_STAND_STATE_DEAD);
                        break;
                    case EVENT_MESSAGE:
                        me->Whisper(CONVERTED, LANG_UNIVERSAL, player, true);
                        ChatHandler(player->GetSession()).SendSysMessage(CONVERTED);
                        break;
                    case EVENT_LOGOUT:
                        if (!player->HasSpell(SPELL_DEATH_GATE))
                            player->learnSpell(SPELL_DEATH_GATE);
                        // not saved with the character: no black screen and no stun at the next login
                        player->RemoveAurasDueToSpell(SPELL_TEACH_DEATH_GATE);
                        player->SetStandState(UNIT_STAND_STATE_STAND);
                        LogOutSoon(player, 0);
                        me->DespawnOrUnsummon(2000);
                        break;
                    case EVENT_SEND_BACK:
                        player->SetPhaseMask(PHASEMASK_NORMAL, true);
                        player->TeleportTo(GATES);
                        me->DespawnOrUnsummon(1000);
                        break;
                    default:
                        break;
                }
            }
        }

    private:
        EventMap _events;
        ObjectGuid _player;
        bool _refused = false;
    };

    bool OnGossipHello(Player* player, Creature* creature) override
    {
        // the Lich King's knight: keep his voice, and break with every side
        if (OnLoyalQuest(player))
        {
            AddGossipItemFor(player, GOSSIP_ICON_CHAT, "I kept your voice, Master. I am your knight.", GOSSIP_SENDER_MAIN, ACTION_PLEDGE,
                "Every faction but the Scourge - the Alliance, the Horde, your own people - becomes your enemy, and your bots follow you. "
                "Acherus is your home. This cannot be undone.", 0, false);
            SendGossipMenuFor(player, TEXT_LICH_KING, creature->GetGUID());
            return true;
        }
        if (!Eligible(player))
        {
            SendGossipMenuFor(player, TEXT_LICH_KING_NOT_YOU, creature->GetGUID());
            return true;
        }
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "I kneel. I am yours.", GOSSIP_SENDER_MAIN, ACTION_SUBMIT,
            "You will die and rise as a Death Knight. This cannot be undone - and you will be logged out.", 0, false);
        AddGossipItemFor(player, GOSSIP_ICON_CHAT, "I will never serve you.", GOSSIP_SENDER_MAIN, ACTION_REFUSE);
        SendGossipMenuFor(player, TEXT_LICH_KING, creature->GetGUID());
        return true;
    }

    bool OnGossipSelect(Player* player, Creature* creature, uint32 /*sender*/, uint32 action) override
    {
        CloseGossipMenuFor(player);
        auto* ai = dynamic_cast<npc_nikocraft_throne_lich_kingAI*>(creature->AI());
        if (!ai)
            return true;
        if (action == ACTION_PLEDGE && OnLoyalQuest(player))
        {
            Quest const* quest = sObjectMgr->GetQuestTemplate(QUEST_LOYAL);
            if (quest && player->CanRewardQuest(quest, false))
                player->RewardQuest(quest, 0, creature, false);
            if (Loyal(player))
            {
                Pledge(player);
                creature->Yell("Rise, my knight. Let the living learn what it means to stand against the Scourge.", LANG_UNIVERSAL);
                ChatHandler(player->GetSession()).SendSysMessage("|cff9fd3ffYou are the Lich King's knight. Every side is your enemy now; the Scourge is "
                    "yours. Acherus is your home: a quartermaster, an innkeeper, a vault and the Master's wings wait by the throne - and the Master "
                    "himself, with work for his knight in Northrend.|r");
                // the knight's own Lich King stands where this one does (the pledge put the knight in the knights' phase too):
                // this one, summoned for the scene, goes
                creature->DespawnOrUnsummon(3000);
            }
            return true;
        }
        if (action == ACTION_SUBMIT)
            ai->Submit(player);
        else if (action == ACTION_REFUSE && Eligible(player))
            ai->Refuse(player);
        return true;
    }

    // the quest turned in by hand (it is rewarded by the gossip as a rule): the same scene
    bool OnQuestReward(Player* player, Creature* creature, Quest const* quest, uint32 /*opt*/) override
    {
        if (quest->GetQuestId() == QUEST_KNEEL)
            if (auto* ai = dynamic_cast<npc_nikocraft_throne_lich_kingAI*>(creature->AI()))
                ai->Submit(player);
        return false;
    }

    CreatureAI* GetAI(Creature* creature) const override
    {
        return new npc_nikocraft_throne_lich_kingAI(creature);
    }
};

// the Lich King's knight's home: Acherus in the throne's phase - an innkeeper, and the Master's gryphons
class npc_nikocraft_loyal_innkeeper : public CreatureScript
{
public:
    npc_nikocraft_loyal_innkeeper() : CreatureScript("npc_nikocraft_loyal_innkeeper") { }

    bool OnGossipHello(Player* player, Creature* creature) override
    {
        AddGossipItemFor(player, GOSSIP_ICON_INTERACT_1, "Make Acherus my home.", GOSSIP_SENDER_MAIN, ACTION_HOME);
        SendGossipMenuFor(player, DEFAULT_GOSSIP_MESSAGE, creature->GetGUID());
        return true;
    }

    bool OnGossipSelect(Player* player, Creature* creature, uint32 /*sender*/, uint32 action) override
    {
        CloseGossipMenuFor(player);
        if (action == ACTION_HOME)
        {
            player->SetHomebind(WorldLocation(MAP_ACHERUS, THRONE_PLAYER.GetPositionX(), THRONE_PLAYER.GetPositionY(), THRONE_PLAYER.GetPositionZ(),
                THRONE_PLAYER.GetOrientation()), player->GetAreaId());
            creature->Whisper("Your hearth is the Master's hall now.", LANG_UNIVERSAL, player);
        }
        return true;
    }
};

// the Master's wings: Wingmaster Kral in Acherus and a Bonewing Keeper at each Scourge post in Northrend - every other
// stop of the network (KnightFlights: Acherus, Stratholme's gates, the posts), for the Lich King's knight only
class npc_nikocraft_loyal_gryphon : public CreatureScript
{
public:
    npc_nikocraft_loyal_gryphon() : CreatureScript("npc_nikocraft_loyal_gryphon") { }

    // the stop this handler stands at (none of the list to offer): within 60 yards of it
    static bool AtStop(Creature const* creature, KnightFlight const& f)
    {
        return creature->GetMapId() == f.map && creature->GetExactDist2d(f.x, f.y) < 60.f;
    }

    bool OnGossipHello(Player* player, Creature* creature) override
    {
        if (!Loyal(player))
        {
            SendGossipMenuFor(player, TEXT_WINGS_NOT_YOU, creature->GetGUID());
            return true;
        }
        uint32 count = 0;
        KnightFlight const* flights = KnightFlights(count);
        for (uint32 i = 0; i < count; ++i)
            if (!AtStop(creature, flights[i]))
                AddGossipItemFor(player, GOSSIP_ICON_TAXI, flights[i].gossip, GOSSIP_SENDER_MAIN, ACTION_FLY + i);
        SendGossipMenuFor(player, TEXT_WINGS, creature->GetGUID());
        return true;
    }

    bool OnGossipSelect(Player* player, Creature* /*creature*/, uint32 /*sender*/, uint32 action) override
    {
        CloseGossipMenuFor(player);
        uint32 count = 0;
        KnightFlight const* flights = KnightFlights(count);
        if (!Loyal(player) || action < ACTION_FLY || action >= ACTION_FLY + count)
            return true;
        KnightFlight const& f = flights[action - ACTION_FLY];
        player->TeleportTo(f.map, f.x, f.y, f.z + 0.5f, f.o);
        return true;
    }
};

class nikocraft_deathknight_player : public PlayerScript
{
public:
    nikocraft_deathknight_player() : PlayerScript("nikocraft_deathknight_player", {
        PLAYERHOOK_ON_MAP_CHANGED, PLAYERHOOK_ON_LOGIN, PLAYERHOOK_ON_LOGOUT, PLAYERHOOK_ON_DELETE_FROM_DB, PLAYERHOOK_ON_SPELL_CAST,
        PLAYERHOOK_ON_CREATURE_KILL, PLAYERHOOK_ON_PLAYER_COMPLETE_QUEST, PLAYERHOOK_ON_QUEST_REWARD_ITEM }) { }

    // the starter chain: Etched in Runes - a rune engraved at a runeforge
    void OnPlayerSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override
    {
        if (spell && player->GetQuestStatus(QUEST_RUNES) == QUEST_STATUS_INCOMPLETE && IsRune(spell->GetSpellInfo()))
            player->KilledMonsterCredit(CREDIT_RUNE);
    }

    // ... Knight of the Ebon Blade: the Scourge in the Plaguelands (called for your bots' kills too); the Lich King's knight's
    // questline: the camps in Northrend - and Wintergarde's defenders rise for the knight
    void OnPlayerCreatureKill(Player* killer, Creature* killed) override
    {
        if (!killed)
            return;
        if (killer->GetQuestStatus(QUEST_EBON_BLADE) == QUEST_STATUS_INCOMPLETE && IsPlaguelandsScourge(killer, killed))
            killer->KilledMonsterCredit(CREDIT_SCOURGE);
        if (uint32 const credit = KnightKillCredit(killer, killed))
        {
            killer->KilledMonsterCredit(credit);
            if (credit == CREDIT_KNIGHT_RAISED)
                RaiseDefender(killer, killed);
        }
    }

    // the knight's last reward, Rivendare's Deathcharger (no other quest rewards it): a knight below Journeyman Riding learns
    // it with the mount (the spell would set a higher riding skill back to 150, so only below it)
    void OnPlayerQuestRewardItem(Player* player, Item* item, uint32 /*count*/) override
    {
        if (item && item->GetEntry() == ITEM_DEATHCHARGER_REINS && player->GetPureMaxSkillValue(SKILL_RIDING) < 150)
            player->learnSpell(SPELL_JOURNEYMAN_RIDING);
    }

    // ... quests rewarded: the Lich King's voice leaves you (Unmasked); a deathcharger (Knight of the Ebon Blade) - with
    // the stock reward's Journeyman Riding only for a knight below it (it sets riding to 150 at most)
    void OnPlayerCompleteQuest(Player* player, Quest const* quest) override
    {
        if (!quest)
            return;
        if (quest->GetQuestId() == QUEST_UNMASKED)
            ChatHandler(player->GetSession()).SendSysMessage("|cff9fd3ffBalnazzar's last word echoes in your skull - and the cold voice that followed you out of Acherus falters, and is gone.|r");
        else if (quest->GetQuestId() == QUEST_EBON_BLADE)
        {
            if (player->GetPureMaxSkillValue(SKILL_RIDING) < 150)
                player->CastSpell(player, SPELL_SUMMON_DEATHCHARGER, true);
            else if (!player->HasSpell(SPELL_DEATHCHARGER))
                player->learnSpell(SPELL_DEATHCHARGER);
        }
    }

    void OnPlayerMapChanged(Player* player) override
    {
        if (Loyal(player))
        {
            // the Lich King's knight: the Scourge's side wherever it goes, Acherus in the throne's phase and its own (its home)
            if (player->GetMapId() != MAP_ACHERUS && (player->GetPhaseMask() == PHASE_THRONE || player->GetPhaseMask() == PHASE_KNIGHT_HOME))
                player->SetPhaseMask(PHASEMASK_NORMAL, true);
            ApplyAllegiance(player);
            return;
        }
        if (player->GetMapId() == MAP_ACHERUS)
            PrepareThrone(player);
        else if (player->GetPhaseMask() == PHASE_THRONE)
            player->SetPhaseMask(PHASEMASK_NORMAL, true);
    }

    void OnPlayerLogin(Player* player) override
    {
        ApplyAllegiance(player);    // the Lich King's knight (its side isn't saved with it: a login is its race's)
        if (!Converted(player) || !NikoCraftClassless::Is(player))
            return;
        if (player->getClass() != CLASS_DEATH_KNIGHT)
        {
            // it submitted, but the save with the class never came (the server went down): finish it now
            MarkPending(player);
            ChatHandler(player->GetSession()).SendSysMessage("The Lich King's will is not yet done with you - your conversion to a Death Knight finishes now.");
            LogOutSoon(player, 3);
            return;
        }
        QueryResult result = CharacterDatabase.Query("SELECT welcomed FROM character_nikocraft_deathknight WHERE guid = {}", player->GetGUID().GetCounter());
        if (result && (*result)[0].Get<uint8>())
            return;
        // the first login as a Death Knight: the Death Knight's basics come with its skill lines - the character may
        // have had those lines before (Death Gate, taught as an Adventurer, brings Unholy with it), when the
        // class-bound spells on them weren't for it yet
        for (uint32 skill : { 770u, 771u, 772u, 776u })
            if (player->HasSkill(skill))
                player->learnSkillRewardedSpells(skill, player->GetPureSkillValue(skill));
        for (uint32 spell : { SPELL_DEATH_GATE, SPELL_RUNEFORGING })
            if (!player->HasSpell(spell))
                player->learnSpell(spell);
        ChatHandler handler(player->GetSession());
        handler.SendSysMessage("|cff9fd3ffA cold voice fills your head: \"Rise, Death Knight. Acherus is yours now - its masters will teach you what you have become.\"|r");
        handler.SendSysMessage("You keep everything you learned as an Adventurer. Death Gate brings you back to Acherus; Runeforging engraves your weapons.");
        handler.SendSysMessage("The Lich King waits beside you, on his platform - he has work for his newest knight.");
        CharacterDatabase.Execute("INSERT INTO character_nikocraft_deathknight (guid, convertedAt, welcomed) VALUES ({}, UNIX_TIMESTAMP(), 1) "
            "ON DUPLICATE KEY UPDATE welcomed = 1", player->GetGUID().GetCounter());
    }

    void OnPlayerLogout(Player* player) override
    {
        ClearPending(player);
    }

    void OnPlayerDeleteFromDB(CharacterDatabaseTransaction trans, uint32 guid) override
    {
        trans->Append("DELETE FROM character_nikocraft_deathknight WHERE guid = {}", guid);
    }
};

void AddSC_nikocraft_deathknight()
{
    new npc_nikocraft_loyal_innkeeper();
    new npc_nikocraft_loyal_gryphon();
    new npc_nikocraft_dreadlord_watcher();
    new npc_nikocraft_balnazzar();
    new npc_nikocraft_mordelyn();
    new npc_nikocraft_throne_lich_king();
    new nikocraft_deathknight_player();
}
