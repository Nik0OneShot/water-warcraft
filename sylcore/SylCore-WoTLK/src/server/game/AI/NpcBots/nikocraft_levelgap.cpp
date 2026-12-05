/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The level-gap rules (telegraph plan step 7) - see nikocraft_levelgap.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_levelgap.h"
#include "Config.h"
#include "Creature.h"
#include "GameTime.h"
#include "Unit.h"
#include <algorithm>
#include <mutex>
#include <unordered_map>

namespace
{
    bool s_enabled = true;
    uint32 s_max = 3;
    bool s_hardEnrages = false;
    uint32 s_woundMs = 10 * MINUTE * IN_MILLISECONDS;

    struct Wound
    {
        float share = 1.f;      // of its health, at the evade
        uint64 until = 0;       // game time (ms) it heals again
    };
    std::mutex s_lock;
    std::unordered_map<ObjectGuid, Wound> s_wounds;

    // the timed berserks (each found in the boss scripts and SmartAI, 2026-11-28 - none of them a health enrage): Berserk
    // 26662 (Patchwerk, Brutallus, the Icecrown bosses, Halion... and the Spawn of Fankriss's, the Living Embers'), 45078
    // (Zul'Aman, the Black Temple, Al'ar, Felmyst), 64238 (Malygos, Mimiron, the Twin Val'kyr), 47008 (Ulduar, Archavon,
    // Festergut, Putricide, the Lich King), 27680 (Sartura, the Twin Emperors, Thaddius, Magtheridon), 32965 (Terestian,
    // Kazzak), 41924 (the Illidari Council), 46587 (the Eredar Twins' Enrage), 28498 (Kel'Thuzad), 68378 (Noth, after his
    // third balcony), 62560 (Thorim's arena when nobody reaches him), 72525 (the gunship's adds, their battle experience
    // run out). Health enrages (Frenzy at 30%, Huhuran's and Eck's at 30% / 20%, Sartharion's at 30%) are left alone.
    constexpr uint32 TIMED_BERSERKS[] = { 26662, 27680, 28498, 32965, 41924, 45078, 46587, 47008, 62560, 64238, 68378, 72525 };
}

namespace NikoCraftLevelGap
{
    void LoadConfig()
    {
        s_enabled = sConfigMgr->GetOption<bool>("NikoCraft.LevelGap.Enable", true);
        s_max = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.LevelGap.Max", 3), 80);
        s_hardEnrages = sConfigMgr->GetOption<bool>("NikoCraft.LevelGap.HardEnrages", false);
        s_woundMs = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.LevelGap.WoundMinutes", 10), 24 * 60) * MINUTE * IN_MILLISECONDS;
    }

    bool Enabled()
    {
        return s_enabled;
    }

    uint32 Max()
    {
        return s_max;
    }

    bool PlayerSide(Unit const* unit)
    {
        if (!unit)
            return false;
        if (unit->IsPlayer())
            return true;
        if (unit->IsNPCBotOrPet() || unit->GetCharmerOrOwnerPlayerOrPlayerItself())
            return true;
        if (Unit const* owner = unit->GetCharmerOrOwner())
            return owner->IsNPCBotOrPet();
        return false;
    }

    uint8 Lift(Unit const* self, WorldObject const* target, uint8 own)
    {
        if (!s_enabled || !self || !target)
            return own;
        Unit const* other = target->ToUnit();
        if (!other || !other->IsCreature() || !PlayerSide(self) || PlayerSide(other))
            return own;
        // the enemy's level against `self` (a world boss's is `self`'s + 3) - its own, never lifted (it isn't on a player's side)
        uint32 const theirs = other->getLevelForTarget(self);
        if (theirs > uint32(own) + s_max)
            return uint8(std::min<uint32>(theirs - s_max, 255));
        return own;
    }

    uint8 Level(Unit const* self, WorldObject const* target)
    {
        if (!self)
            return 1;
        uint8 const own = target ? self->getLevelForTarget(target) : self->GetLevel();
        return Lift(self, target, own);
    }

    uint32 MaxSkill(Unit const* self, Unit const* target)
    {
        return uint32(Level(self, target)) * 5;
    }

    uint32 SkillLift(Unit const* self, Unit const* target)
    {
        if (!s_enabled || !self || !target)
            return 0;
        int32 const lift = int32(Level(self, target)) - int32(self->GetLevel());
        return lift > 0 ? uint32(lift) * 5 : 0;
    }

    uint8 DetectLevel(WorldObject const* detector, WorldObject const* stealthed)
    {
        uint8 const own = detector->getLevelForTarget(stealthed);
        Unit const* seeker = detector->ToUnit();
        Unit const* hider = stealthed ? stealthed->ToUnit() : nullptr;
        if (!s_enabled || !seeker || !hider || !seeker->IsCreature() || PlayerSide(seeker) || !PlayerSide(hider))
            return own;
        return uint8(std::min<uint32>(own, std::min<uint32>(uint32(hider->GetLevel()) + s_max, 255)));
    }

    bool HardEnrages()
    {
        return s_hardEnrages;
    }

    bool BlocksEnrage(Unit const* caster, uint32 spellId)
    {
        if (s_hardEnrages || !caster || !caster->IsCreature() || PlayerSide(caster))
            return false;
        return std::find(std::begin(TIMED_BERSERKS), std::end(TIMED_BERSERKS), spellId) != std::end(TIMED_BERSERKS);
    }

    void OnEvade(Creature* creature)
    {
        if (!s_woundMs || !creature || !creature->IsAlive() || PlayerSide(creature) || !creature->GetMaxHealth())
            return;
        // friendly creatures keep the game's own way (Valithria: her script sets her health)
        FactionTemplateEntry const* faction = creature->GetFactionTemplateEntry();
        if (!faction || !faction->IsHostileToPlayers())
            return;
        float const share = float(creature->GetHealth()) / float(creature->GetMaxHealth());
        std::lock_guard<std::mutex> guard(s_lock);
        if (share >= 1.f)
        {
            // full health: nothing to keep (an older wound it healed in the fight is gone too)
            s_wounds.erase(creature->GetGUID());
            return;
        }
        s_wounds[creature->GetGUID()] = { share, uint64(GameTime::GetGameTimeMS().count()) + s_woundMs };
    }

    bool KeepsWounds(Creature* creature)
    {
        if (!creature || !creature->IsAlive())
            return false;
        float share;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_wounds.find(creature->GetGUID());
            if (it == s_wounds.end())
                return false;
            if (uint64(GameTime::GetGameTimeMS().count()) >= it->second.until)
            {
                s_wounds.erase(it);
                return false;
            }
            share = it->second.share;
        }
        // a script's heal on its reset (or a respawn after a despawn on evade) is undone
        uint32 const cap = std::max<uint32>(1, uint32(float(creature->GetMaxHealth()) * share));
        if (creature->GetHealth() > cap)
            creature->SetHealth(cap);
        return true;
    }

    void Forget(Creature const* creature)
    {
        if (!creature)
            return;
        std::lock_guard<std::mutex> guard(s_lock);
        s_wounds.erase(creature->GetGUID());
    }

}
