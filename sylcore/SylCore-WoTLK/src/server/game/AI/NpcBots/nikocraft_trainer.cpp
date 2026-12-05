/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Class trainers for a classless character - see nikocraft_trainer.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_trainer.h"
#include "nikocraft_scale.h"
#include "nikocraft_classless.h"
#include "Chat.h"
#include "Creature.h"
#include "DBCStores.h"
#include "Opcodes.h"
#include "Player.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <unordered_map>

namespace
{
    std::string const PREFIX = "NCTrainer\t";

    // the trainer each character last had open (Train comes back without saying which)
    std::unordered_map<uint32, ObjectGuid> s_open;
    std::mutex s_openLock;

    void Send(Player* player, std::string msg)
    {
        if (msg.size() > 254)
            msg.resize(254);
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player, player, msg);
        player->SendDirectMessage(&data);
    }

    // the skill line a spell is listed under: its class line if it has one
    uint32 LineOf(uint32 spellId)
    {
        uint32 line = 0;
        SkillLineAbilityMapBounds const bounds = sSpellMgr->GetSkillLineAbilityMapBounds(spellId);
        for (auto itr = bounds.first; itr != bounds.second; ++itr)
        {
            SkillLineEntry const* entry = sSkillLineStore.LookupEntry(itr->second->SkillLine);
            if (!entry)
                continue;
            if (entry->categoryId == SKILL_CATEGORY_CLASS)
                return entry->id;
            if (!line)
                line = entry->id;
        }
        return line;
    }

    std::string NameOf(WorldSession* session, uint32 line)
    {
        SkillLineEntry const* entry = sSkillLineStore.LookupEntry(line);
        if (!entry)
            return "Other";
        char const* name = entry->name[session->GetSessionDbcLocale()];
        if (!name || !*name)
            name = entry->name[LOCALE_enUS];
        std::string text = name ? name : "Other";
        // the protocol's separators
        std::replace(text.begin(), text.end(), '\t', ' ');
        return text;
    }
}

namespace NikoCraftTrainer
{
    bool Wanted(Player const* player, Creature const* trainer)
    {
        if (!player || !trainer || !trainer->IsTrainer() || !NikoCraftClassless::Is(player))
            return false;
        CreatureTemplate const* info = trainer->GetCreatureTemplate();
        return (info->trainer_type == TRAINER_TYPE_CLASS || info->trainer_type == TRAINER_TYPE_PETS) && info->trainer_class;
    }

    std::vector<Service> Services(Player* player, Creature* trainer)
    {
        std::vector<Service> services;
        TrainerSpellData const* spells = trainer ? trainer->GetTrainerSpells() : nullptr;
        if (!spells)
            return services;
        float const discount = player->GetReputationPriceDiscount(trainer);
        uint32 const maxLevel = sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL);
        // as WorldSession::SendTrainerList picks them
        for (auto const& [id, spell] : spells->spellList)
        {
            bool valid = true;
            for (uint32 learned : spell.learnedSpell)
                if (learned && !player->IsSpellFitByClassAndRace(learned))
                    valid = false;
            if (!valid || (spell.reqSpell && !player->HasSpell(spell.reqSpell)))
                continue;
            // a rank above the level cap can never be learned: left out
            if (spell.reqLevel > maxLevel)
                continue;
            Service s;
            s.spell = spell.spell;
            TrainerSpellState const state = player->GetTrainerSpellState(&spell);
            s.state = uint8(state == TRAINER_SPELL_GREEN_DISABLED ? TRAINER_SPELL_GREEN : state);
            s.cost = uint32(std::floor(NikoCraftScale::TrainingCost(player, spell.reqLevel, spell.spellCost) * discount));    // Scale to Me
            s.level = spell.reqLevel;
            s.line = LineOf(spell.learnedSpell[0] ? spell.learnedSpell[0] : spell.spell);
            s.skill = spell.reqSkill;
            s.skillValue = spell.reqSkillValue;
            s.skillMet = !spell.reqSkill || player->GetBaseSkillValue(spell.reqSkill) >= spell.reqSkillValue;
            if (spell.learnedSpell[0])
                s.reqSpell = sSpellMgr->GetPrevSpellInChain(spell.learnedSpell[0]);
            s.reqMet = !s.reqSpell || player->HasSpell(s.reqSpell);
            services.push_back(s);
        }
        // by the level they need, then by spell
        std::sort(services.begin(), services.end(), [](Service const& a, Service const& b) {
            return a.level != b.level ? a.level < b.level : a.spell < b.spell;
        });
        return services;
    }

    void OnTrainerList(Player* player, Creature* trainer)
    {
        if (!Wanted(player, trainer))
            return;
        {
            std::lock_guard lock(s_openLock);
            s_open[player->GetGUID().GetCounter()] = trainer->GetGUID();
        }
        std::vector<Service> const services = Services(player, trainer);
        Send(player, Acore::StringFormat("{}B\t0x{:016X}\t{}", PREFIX, trainer->GetGUID().GetRawValue(), services.size()));
        // headers: every skill line a service is listed under, and a skill one needs
        std::map<uint32, bool> lines;
        for (Service const& s : services)
        {
            lines[s.line] = true;
            if (s.skill)
                lines[s.skill] = true;
        }
        for (auto const& [line, unused] : lines)
            Send(player, Acore::StringFormat("{}H\t{}\t{}", PREFIX, line, NameOf(player->GetSession(), line)));
        std::string chunk;
        for (Service const& s : services)
        {
            std::string const one = Acore::StringFormat("{},{},{},{},{},{},{},{},{},{};", s.spell, uint32(s.state), s.cost, s.level, s.line,
                s.skill, s.skillValue, uint32(s.skillMet), s.reqSpell, uint32(s.reqMet));
            if (PREFIX.size() + 2 + chunk.size() + one.size() > 250)
            {
                Send(player, PREFIX + "S\t" + chunk);
                chunk.clear();
            }
            chunk += one;
        }
        if (!chunk.empty())
            Send(player, PREFIX + "S\t" + chunk);
        Send(player, PREFIX + "E");
    }

    bool HandleAddonMessage(WorldSession* session, std::string const& msg)
    {
        if (msg.compare(0, PREFIX.size(), PREFIX) != 0)
            return false;
        Player* player = session ? session->GetPlayer() : nullptr;
        if (!player || !player->IsInWorld())
            return true;
        ObjectGuid guid;
        {
            std::lock_guard lock(s_openLock);
            auto const it = s_open.find(player->GetGUID().GetCounter());
            if (it != s_open.end())
                guid = it->second;
        }
        if (guid.IsEmpty())
            return true;
        std::string const body = msg.substr(PREFIX.size());
        if (body.size() > 2 && body[0] == 'T' && body[1] == '\t')
        {
            // the game's own purchase: the trainer in reach, the spell on its list, can be learned, money
            uint32 const spellId = uint32(std::strtoul(body.c_str() + 2, nullptr, 10));
            WorldPacket buy(CMSG_TRAINER_BUY_SPELL, 12);
            buy << guid << spellId;
            session->HandleTrainerBuySpellOpcode(buy);
        }
        else if (body != "Q")
            return true;
        if (Creature* trainer = player->GetNPCIfCanInteractWith(guid, UNIT_NPC_FLAG_TRAINER))
            OnTrainerList(player, trainer);
        return true;
    }
}
