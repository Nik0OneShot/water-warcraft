/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Refunding one talent point - see nikocraft_talents.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_talents.h"
#include "nikocraft_classless.h"
#include "Chat.h"
#include "DBCStores.h"
#include "Player.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <cstdlib>
#include <map>
#include <utility>
#include <vector>

namespace
{
    std::string const PREFIX = "NCTalents\t";
    constexpr uint32 POINTS_PER_ROW = 5;

    // Player keeps the count of spent talent points protected. A pointer to member named through a derived class
    // is the standard way to reach it from here - changing Player.h would rebuild nearly the whole server
    struct TalentCounter : Player
    {
        static uint32 Player::* Used() { return &TalentCounter::m_usedTalentCount; }
    };

    std::string NameOf(Player const* player, TalentEntry const* talent)
    {
        if (SpellInfo const* info = sSpellMgr->GetSpellInfo(talent->RankID[0]))
            if (char const* name = info->SpellName[player->GetSession()->GetSessionDbcLocale()])
                if (*name)
                    return name;
        return "that talent";
    }

    uint32 RankOf(Player const* player, TalentEntry const* talent)
    {
        for (uint8 r = MAX_TALENT_RANK; r > 0; --r)
            if (talent->RankID[r - 1] && player->HasTalent(talent->RankID[r - 1], player->GetActiveSpec()))
                return r;
        return 0;
    }

    // why one point of this talent (at `rank` now) can't come back - empty when it can
    std::string WhyNot(Player const* player, TalentEntry const* talent, uint32 rank)
    {
        if (!rank)
            return "You have no points in " + NameOf(player, talent) + ".";
        if (player->IsInCombat())
            return "You can't refund talents in combat.";

        // the trees as they would be after the refund (the talent's own - a classless character's: all its class's,
        // their rows open together): points per row, and every talent with points
        std::map<uint32, uint32> perRow;
        std::vector<std::pair<TalentEntry const*, uint32>> learned;
        for (uint32 i = 0; i < sTalentStore.GetNumRows(); ++i)
        {
            TalentEntry const* t = sTalentStore.LookupEntry(i);
            if (!t || !NikoCraftTalents::SharesRows(player, t->TalentTab, talent->TalentTab))
                continue;
            uint32 const r = (t == talent) ? rank - 1 : RankOf(player, t);
            if (!r)
                continue;
            perRow[t->Row] += r;
            learned.emplace_back(t, r);
        }

        // a talent that needs this one (as learning checks it: rank DependsOnRank + 1 or more)
        for (auto const& [t, r] : learned)
            if (t->DependsOn == talent->TalentID && rank - 1 < t->DependsOnRank + 1)
                return Acore::StringFormat("{} needs {} point(s) in {} - take {} back first.", NameOf(player, t),
                    t->DependsOnRank + 1, NameOf(player, talent), NameOf(player, t));

        // every talent still needs 5 points per row in the rows above it (of its class's trees, for a classless
        // character)
        for (auto const& [t, r] : learned)
        {
            uint32 above = 0;
            for (auto const& [row, points] : perRow)
                if (row < t->Row)
                    above += points;
            if (above < t->Row * POINTS_PER_ROW)
                return Acore::StringFormat("{} needs {} points in the rows above it - that would leave {}.", NameOf(player, t),
                    t->Row * POINTS_PER_ROW, above);
        }
        return std::string();
    }

    void Send(Player* player, std::string msg)
    {
        if (msg.size() > 254)
            msg.resize(254);
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player, player, msg);
        player->SendDirectMessage(&data);
    }

    void Reply(Player* player, bool ok, std::string const& message)
    {
        Send(player, PREFIX + "R\t" + (ok ? "1" : "0") + "\t" + message);
    }

    uint32 MaxRank(TalentEntry const* talent)
    {
        uint32 max = 0;
        for (uint8 r = 0; r < MAX_TALENT_RANK; ++r)
            if (talent->RankID[r])
                max = r + 1;
        return max;
    }

    // the points that open a tree's rows: in it - a classless character's, in all its class's trees
    uint32 PointsInTab(Player const* player, uint32 tabId)
    {
        uint32 points = 0;
        for (uint32 i = 0; i < sTalentStore.GetNumRows(); ++i)
            if (TalentEntry const* t = sTalentStore.LookupEntry(i))
                if (NikoCraftTalents::SharesRows(player, t->TalentTab, tabId))
                    points += RankOf(player, t);
        return points;
    }

    // every talent with points in the active spec, in parts small enough for an addon message
    void SendState(Player* player)
    {
        std::vector<std::string> parts(1);
        for (auto const& [spellId, talent] : player->GetTalentMap())
        {
            if (talent->State == PLAYERSPELL_REMOVED || !talent->IsInSpec(player->GetActiveSpec()))
                continue;
            TalentSpellPos const* pos = GetTalentSpellPos(spellId);
            if (!pos)
                continue;
            std::string const entry = Acore::StringFormat("{}:{}", pos->talent_id, pos->rank + 1);
            if (parts.back().size() + entry.size() + 1 > 200)
                parts.emplace_back();
            parts.back() += (parts.back().empty() ? "" : ",") + entry;
        }
        std::string const flags = Acore::StringFormat("{}\t{}", NikoCraftClassless::Is(player) ? 1 : 0,
            (NikoCraftClassless::ClassMask(player) & (1 << (CLASS_DEATH_KNIGHT - 1))) ? 1 : 0);
        for (std::size_t i = 0; i < parts.size(); ++i)
            Send(player, Acore::StringFormat("{}S\t{}\t{}\t{}\t{}", PREFIX, i + 1, i + 1 == parts.size() ? 1 : 0, flags, parts[i]));
    }
}

namespace NikoCraftTalents
{
    bool SharesRows(Player const* player, uint32 tabA, uint32 tabB)
    {
        if (tabA == tabB)
            return true;
        if (!player || !NikoCraftClassless::Is(player))
            return false;
        TalentTabEntry const* a = sTalentTabStore.LookupEntry(tabA);
        TalentTabEntry const* b = sTalentTabStore.LookupEntry(tabB);
        return a && b && a->ClassMask && a->ClassMask == b->ClassMask;
    }

    uint32 Rank(Player const* player, uint32 talentId)
    {
        TalentEntry const* talent = sTalentStore.LookupEntry(talentId);
        return talent ? RankOf(player, talent) : 0;
    }

    bool Refund(Player* player, uint32 talentId, std::string& message)
    {
        TalentEntry const* talent = sTalentStore.LookupEntry(talentId);
        TalentTabEntry const* tab = talent ? sTalentTabStore.LookupEntry(talent->TalentTab) : nullptr;
        if (!talent || !tab || !(tab->ClassMask & NikoCraftClassless::ClassMask(player)))
        {
            message = "That isn't one of your talents.";
            return false;
        }
        uint32 const rank = RankOf(player, talent);
        message = WhyNot(player, talent, rank);
        if (!message.empty())
            return false;

        uint8 const specMask = player->GetActiveSpecMask();
        uint32 const spellId = talent->RankID[rank - 1];
        SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
        if (!spellInfo)
        {
            message = "That talent can't be refunded.";
            return false;
        }

        // what this rank put in the spell book, and what it taught on top, goes (a lower rank puts its own back)
        bool const inBook = talent->addToSpellBook && !spellInfo->HasAttribute(SPELL_ATTR0_PASSIVE) &&
            !spellInfo->HasEffect(SPELL_EFFECT_LEARN_SPELL);
        if (inBook)
            player->removeSpell(spellId, specMask, false);
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
            if (spellInfo->Effects[i].Effect == SPELL_EFFECT_LEARN_SPELL && sSpellMgr->IsAdditionalTalentSpell(spellInfo->Effects[i].TriggerSpell))
                player->removeSpell(spellInfo->Effects[i].TriggerSpell, specMask, false);

        if (rank > 1)
        {
            // one rank down, the way learning goes one rank up: addTalent swaps the ranks (talent, auras, the spell
            // book entry's unlearn packet) and moves the spent-points counter by the difference
            uint32 const lowerId = talent->RankID[rank - 2];
            player->addTalent(lowerId, specMask, uint8(rank));
            SpellInfo const* lower = sSpellMgr->GetSpellInfo(lowerId);
            if (lower && talent->addToSpellBook && !lower->HasAttribute(SPELL_ATTR0_PASSIVE) && !lower->HasEffect(SPELL_EFFECT_LEARN_SPELL))
                player->learnSpell(lowerId);
            else
                player->SendLearnPacket(lowerId, true);
            if (lower)
                for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
                    if (lower->Effects[i].Effect == SPELL_EFFECT_LEARN_SPELL && sSpellMgr->IsAdditionalTalentSpell(lower->Effects[i].TriggerSpell))
                        player->learnSpell(lower->Effects[i].TriggerSpell);
        }
        else
        {
            // the last point: what a talent reset does for each talent
            player->_removeTalentAurasAndSpells(spellId);
            if (!inBook)
                player->SendLearnPacket(spellId, false);
            player->_removeTalent(spellId, specMask);
            uint32& used = player->*TalentCounter::Used();
            if (used)
                --used;
        }

        // talents that let you wield something: as after a spec switch (Titan's Grip is a passive talent, so it isn't
        // in the spell book - only Death Knights have it as a spell)
        if (player->CanTitanGrip() && !player->HasTalent(46917, player->GetActiveSpec()) && !player->HasSpell(46917))
            player->SetCanTitanGrip(false);
        if (!player->HasSpell(674) && player->CanDualWield())
            player->SetCanDualWield(false);
        player->AutoUnequipOffhandIfNeed();

        player->SetFreeTalentPoints(player->GetFreeTalentPoints() + 1);
        player->SendTalentsInfoData(false);
        message = "Refunded a point of " + NameOf(player, talent) + ".";
        return true;
    }

    bool Learn(Player* player, uint32 talentId, std::string& message)
    {
        TalentEntry const* talent = sTalentStore.LookupEntry(talentId);
        TalentTabEntry const* tab = talent ? sTalentTabStore.LookupEntry(talent->TalentTab) : nullptr;
        if (!talent || !tab || !(tab->ClassMask & NikoCraftClassless::ClassMask(player)))
        {
            message = "That isn't one of your talents.";
            return false;
        }
        uint32 const rank = RankOf(player, talent);
        uint32 const max = MaxRank(talent);
        if (rank >= max)
        {
            message = NameOf(player, talent) + " has all its points already.";
            return false;
        }
        if (!player->GetFreeTalentPoints())
        {
            message = "You have no talent points left.";
            return false;
        }
        if (talent->DependsOn)
            if (TalentEntry const* dep = sTalentStore.LookupEntry(talent->DependsOn))
                if (RankOf(player, dep) < talent->DependsOnRank + 1)
                {
                    message = Acore::StringFormat("{} needs {} point(s) in {} first.", NameOf(player, talent),
                        talent->DependsOnRank + 1, NameOf(player, dep));
                    return false;
                }
        uint32 const inTab = PointsInTab(player, talent->TalentTab);
        if (inTab < talent->Row * POINTS_PER_ROW)
        {
            message = Acore::StringFormat("{} needs {} points in its {} first - {}.", NameOf(player, talent),
                talent->Row * POINTS_PER_ROW, NikoCraftClassless::Is(player) ? "class's trees" : "tree",
                inTab ? Acore::StringFormat("there are {}", inTab) : std::string("there are none"));
            return false;
        }

        player->LearnTalent(talentId, rank);
        if (RankOf(player, talent) != rank + 1)
        {
            message = NameOf(player, talent) + " can't be learned right now.";
            return false;
        }
        player->SendTalentsInfoData(false);
        message = Acore::StringFormat("Learned {} ({}/{}).", NameOf(player, talent), rank + 1, max);
        return true;
    }

    bool HandleAddonMessage(WorldSession* session, std::string const& msg)
    {
        if (msg.compare(0, PREFIX.size(), PREFIX) != 0)
            return false;
        Player* player = session ? session->GetPlayer() : nullptr;
        if (!player || !player->IsInWorld())
            return true;
        std::string const body = msg.substr(PREFIX.size());
        if (body.size() > 2 && (body[0] == 'R' || body[0] == 'L') && body[1] == '\t')
        {
            uint32 const talentId = uint32(std::strtoul(body.c_str() + 2, nullptr, 10));
            std::string message;
            bool const ok = body[0] == 'R' ? Refund(player, talentId, message) : Learn(player, talentId, message);
            Reply(player, ok, message);
            SendState(player);
        }
        else if (body == "Q")
            SendState(player);
        return true;
    }
}
