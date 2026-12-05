/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The talent rework - see nikocraft_rework.h and docs/TALENT_REWORK.md in the repack.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_rework.h"
#include "bot_ai.h"
#include "nikocraft_classless.h"
#include "nikocraft_tanking.h"
#include "nikocraft_telegraph.h"
#include "CellImpl.h"
#include "CharmInfo.h"
#include "Config.h"
#include "CreatureAI.h"
#include "DBCStores.h"
#include "DynamicObject.h"
#include "GameTime.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Item.h"
#include "Log.h"
#include "Pet.h"
#include "Player.h"
#include "Random.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Totem.h"
#include "WorldPacket.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace
{
    using namespace NikoCraftRework;

    // warrior abilities by their family flags (word 0)
    constexpr uint32 FLAG_REND = 0x20, FLAG_OVERPOWER = 0x4, FLAG_SLAM = 0x200000, FLAG_MORTAL_STRIKE = 0x2000000;
    constexpr uint32 FLAG_CHARGE = 0x1, FLAG_INTERCEPT = 0x40000000;
    constexpr uint32 FLAG1_DEEP_WOUNDS = 0x10;      // word 1
    constexpr uint32 WARBRINGER = 57499;
    constexpr uint32 DEVASTATE[] = { 20243, 30016, 30022, 47497, 47498 };
    constexpr uint32 SHIELD_WALL = 871, SPELL_REFLECTION = 23920;
    constexpr uint32 BLOODTHIRST = 23881, WHIRLWIND = 1680;

    // paladin spells
    constexpr uint32 FLAG_JUDGEMENT = 0x800000;     // word 0: the Judgements that deal damage
    constexpr uint32 CONSECRATION[] = { 26573, 20116, 20922, 20923, 20924, 27173, 48818, 48819 };

    // hunter spells
    constexpr uint32 KILLER_INSTINCT[] = { 19370, 19371, 19373 };              // ranks, lowest first
    constexpr uint32 EXPOSE_WEAKNESS[] = { 34500, 34502, 34503 };
    constexpr uint32 MASTER_TACTICIAN[] = { 34506, 34507, 34508, 34838, 34839 };
    constexpr uint32 FLAG_HUNTERS_MARK = 0x400;                                // word 0
    constexpr uint32 FLAG_ASPECT_HAWK = 0x100000, FLAG2_ASPECT_DRAGONHAWK = 0x1000;   // words 0 and 2
    constexpr float LONG_SHOT_DISTANCE = 20.f;

    // the other seven classes
    constexpr uint32 FLAG_BLOOD_STRIKE = 0x400000, FLAG_HEART_STRIKE = 0x1000000;  // word 0
    constexpr uint32 FLAG_LIGHTNING_SHIELD = 0x400, FLAG1_WATER_SHIELD = 0x20, FLAG1_EARTH_SHIELD = 0x400;
    constexpr int32 EVASIVE_GUARD_ENERGY_PER_DODGE = 10;

    // the warlock tank: Searing Pain (rank 1), the demon abilities a Demonbound warlock keeps (Shadow Cleave, Challenging
    // Howl, Demon Charge, Immolation Aura - Metamorphosis's talent teaches them too: unlearning one of the two talents
    // takes them away, the other puts them back), the Voidwalker and its taunts (rank 1)
    constexpr uint32 SEARING_PAIN = 5676;
    constexpr uint32 DEMON_ABILITIES[] = { 50581, 59671, 54785, 50589 };
    constexpr uint32 VOIDWALKER = 1860, TORMENT = 3716, SUFFERING = 17735;
    constexpr uint64 VOID_WARDEN_EVERY_MS = 1000;
    constexpr uint64 VOID_TAUNT_EVERY_MS = 2500, VOID_PACK_EVERY_MS = 60000;   // Torment's and Suffering's cooldowns, halved
    constexpr float VOID_TAUNT_RANGE = 30.f;            // Taunt's
    constexpr float VOID_WARDEN_RANGE = 40.f;           // around the warlock: the fight it looks after
    constexpr float SUFFERING_RANGE = 10.f;             // Suffering takes the enemies around the Voidwalker
    constexpr std::size_t SUFFERING_AT = 3;             // loose enemies around it for a pack taunt

    // the shaman tank
    constexpr uint32 FLAG_EARTH_SHOCK = 0x100000;                  // word 0
    constexpr uint32 LIGHTNING_SHIELD_ORB = 26364;                 // the orb's damage, rank 1 (a rank for each shield rank)
    constexpr uint64 ORB_COOLDOWN_MS = 3000;
    constexpr int32 BEDROCK_THREAT_FACTOR = 2, GRANITE_WARD_PCT = 10, EARTHEN_RESOLVE_PCT = 1;

    std::mutex s_lock;
    std::unordered_map<ObjectGuid, ObjectGuid> s_lastTarget;      // Single-Minded: the target a player kept hitting
    std::unordered_map<ObjectGuid, uint64> s_lastExtraAttack;      // game time (ms) of a player's last extra attack
    std::unordered_map<ObjectGuid, uint64> s_voidWardenNext;       // Demonbound: game time (ms) a warlock's Voidwalker looks again,
    std::unordered_map<ObjectGuid, uint64> s_voidTauntNext;        // ... may taunt one again,
    std::unordered_map<ObjectGuid, uint64> s_voidPackNext;         // ... a pack again
    std::unordered_map<ObjectGuid, std::unordered_map<ObjectGuid, uint64>> s_orbStruck;  // Bedrock: game time (ms) a
    //                                                                    shaman's Lightning Shield last struck each attacker

    bool Hunter(SpellInfo const* spell)
    {
        return spell && spell->SpellFamilyName == SPELLFAMILY_HUNTER;
    }

    // the highest rank a unit has of a talent whose ranks aren't consecutive ids
    template <std::size_t N>
    AuraEffect const* HighestRank(Unit const* unit, uint32 const (&ranks)[N])
    {
        for (std::size_t r = N; r > 0; --r)
            if (AuraEffect const* eff = unit->GetAuraEffect(ranks[r - 1], EFFECT_0))
                return eff;
        return nullptr;
    }

    bool HawkAspect(SpellInfo const* spell)
    {
        return Hunter(spell) && ((spell->SpellFamilyFlags[0] & FLAG_ASPECT_HAWK) || (spell->SpellFamilyFlags[2] & FLAG2_ASPECT_DRAGONHAWK));
    }

    // the player's pet is out and attacking what the player attacks (its victim or, shooting, its target)
    bool PetOnSameTarget(Player const* owner)
    {
        Pet* pet = owner->GetPet();
        Unit const* victim = pet && pet->IsAlive() ? pet->GetVictim() : nullptr;
        return victim && (victim == owner->GetVictim() || victim->GetGUID() == owner->GetTarget());
    }

    // a Shaman shield of its own on the unit: Lightning Shield, Water Shield, Earth Shield
    bool ShamanShieldUp(Unit const* unit)
    {
        for (auto const& [id, app] : unit->GetAppliedAuras())
        {
            Aura const* aura = app->GetBase();
            SpellInfo const* spell = aura->GetSpellInfo();
            if (spell->SpellFamilyName == SPELLFAMILY_SHAMAN && aura->GetCasterGUID() == unit->GetGUID() &&
                ((spell->SpellFamilyFlags[0] & FLAG_LIGHTNING_SHIELD) || (spell->SpellFamilyFlags[1] & (FLAG1_WATER_SHIELD | FLAG1_EARTH_SHIELD))))
                return true;
        }
        return false;
    }

    // the unit's own Lightning Shield
    Aura* OwnLightningShield(Unit* unit)
    {
        AuraEffect* eff = unit->GetAuraEffect(SPELL_AURA_PROC_TRIGGER_SPELL, SPELLFAMILY_SHAMAN, FLAG_LIGHTNING_SHIELD, 0, 0, unit->GetGUID());
        return eff ? eff->GetBase() : nullptr;
    }

    // a druid form or Ghost Wolf: no shield in the hand
    bool AnimalForm(Unit const* unit)
    {
        switch (unit->GetShapeshiftForm())
        {
            case FORM_CAT: case FORM_TREE: case FORM_TRAVEL: case FORM_AQUA: case FORM_BEAR: case FORM_DIREBEAR:
            case FORM_GHOSTWOLF: case FORM_FLIGHT_EPIC: case FORM_FLIGHT: case FORM_MOONKIN:
                return true;
            default:
                return false;
        }
    }

    // Bedrock follows Heart of the Mountain, Rockbiter Weapon on the main hand and a shield (not in a druid form or
    // Ghost Wolf); its threat is set again when Spirit Weapons comes or goes. While it's up the Lightning Shield's orbs
    // are kept full (what Static Shock uses up)
    void UpdateBedrock(Player* player)
    {
        Aura* have = player->GetAura(BEDROCK);
        bool const talent = player->HasAura(HEART_OF_THE_MOUNTAIN);
        if (!talent && !have)
            return;
        bool const want = talent && player->IsAlive() && !AnimalForm(player) &&
            BedrockGear(player->GetWeaponForAttack(BASE_ATTACK, true), player->GetShield(true));
        int32 const threat = want ? BedrockThreat(player) : 0;
        if (have && (!want || !have->GetEffect(EFFECT_0) || have->GetEffect(EFFECT_0)->GetAmount() != threat))
        {
            player->RemoveAura(have);
            have = nullptr;
        }
        if (!want)
            return;
        if (!have)
            player->CastCustomSpell(player, BEDROCK, &threat, nullptr, nullptr, true);
        if (Aura* shield = OwnLightningShield(player))
            if (uint8 const full = shield->CalcMaxCharges(); shield->GetCharges() < full)
                shield->SetCharges(full);
    }

    // a unit of the warlock's group: a player in it, a bot of one of them, their pets
    bool InWarlocksGroup(Player const* warlock, Unit const* unit)
    {
        Creature const* creature = unit->ToCreature();
        Player const* leader = creature && creature->IsNPCBotOrPet() ? creature->GetBotOwner() : unit->GetCharmerOrOwnerPlayerOrPlayerItself();
        return leader && (leader == warlock || leader->IsInSameRaidWith(warlock));
    }

    // someone holding the enemies on purpose: a tank bot, a player in a tank stance - the Voidwalker leaves theirs alone
    bool HoldsAsTank(Unit const* unit)
    {
        if (Creature const* bot = unit->ToCreature(); bot && bot->IsNPCBot())
            return bot->GetBotAI() && bot->GetBotAI()->IsTank();
        return unit->IsPlayer() && NikoCraftTanking::TankStanceUp(unit);
    }

    // the highest rank of a pet spell (by its first rank) the pet knows, if it may cast it now - 0: none
    uint32 PetSpellReady(Pet* pet, uint32 firstRank)
    {
        uint32 best = 0;
        for (uint32 id = firstRank; id; id = sSpellMgr->GetNextSpellInChain(id))
            if (pet->HasSpell(id))
                best = id;
        return best && !pet->HasSpellCooldown(best) ? best : 0;
    }

    // Demonbound, the warlock tank: its pet cooldown aura on the warlock while the talent is known (a talent that teaches
    // gets no aura of its own); Fel Bastion off once the talent is gone; the demon abilities taught while it or
    // Metamorphosis is known (the two talents teach the same ones: unlearning one took them). The Voidwalker is Void
    // Warden and, set to Defensive, the offtank: every second it looks at the fight around the warlock for enemies
    // hitting someone of the group other than the warlock and itself (and not a tank holding them on purpose) - three or
    // more around it get Suffering with a pack taunt, the nearest (or the one it fights) Torment with a taunt, and it
    // holds that one; with none loose it goes for the warlock's target. Stay, Passive, or an attack the warlock ordered:
    // it does as told
    void UpdateDemonbound(Player* player)
    {
        bool const talent = player->HasTalent(DEMONBOUND, player->GetActiveSpec());
        if (talent && !player->HasAura(DEMONBOUND_PETS))
            player->AddAura(DEMONBOUND_PETS, player);
        else if (!talent && player->HasAura(DEMONBOUND_PETS))
            player->RemoveAurasDueToSpell(DEMONBOUND_PETS);
        if (!talent && player->HasAura(FEL_BASTION))
            player->RemoveAurasDueToSpell(FEL_BASTION);
        if (talent || player->HasTalent(METAMORPHOSIS_TALENT, player->GetActiveSpec()))
            for (uint32 id : DEMON_ABILITIES)
                if (!player->HasSpell(id))
                    player->learnSpell(id, true);

        Pet* pet = player->GetPet();
        bool const warden = talent && pet && pet->IsAlive() && pet->IsInWorld() && pet->GetEntry() == VOIDWALKER;
        if (warden && !pet->HasAura(VOID_WARDEN))
            pet->AddAura(VOID_WARDEN, pet);
        else if (!warden && pet && pet->HasAura(VOID_WARDEN))
            pet->RemoveAurasDueToSpell(VOID_WARDEN);
        if (!warden || !pet->HasReactState(REACT_DEFENSIVE) || !pet->AI())
            return;
        CharmInfo* charm = pet->GetCharmInfo();
        if (!charm || charm->HasCommandState(COMMAND_STAY) || (charm->IsCommandAttack() && pet->GetVictim()))
            return;
        uint64 const now = uint64(GameTime::GetGameTimeMS().count());
        {
            std::lock_guard lock(s_lock);
            uint64& next = s_voidWardenNext[player->GetGUID()];
            if (now < next)
                return;
            next = now + VOID_WARDEN_EVERY_MS;
        }
        if (!player->IsInCombat() && !pet->IsInCombat())
            return;
        std::list<Creature*> around;
        Acore::AnyUnitInObjectRangeCheck check(player, VOID_WARDEN_RANGE);
        Acore::CreatureListSearcher<Acore::AnyUnitInObjectRangeCheck> searcher(player, around, check);
        Cell::VisitGridObjects(player, searcher, VOID_WARDEN_RANGE);
        std::vector<Creature*> loose;
        for (Creature* k : around)
        {
            if (!k->IsAlive() || !k->IsInCombat() || k->IsNPCBotOrPet() || k->IsTotem() || !k->IsHostileTo(player))
                continue;
            Unit const* victim = k->GetVictim();
            if (victim && victim != player && victim != pet && InWarlocksGroup(player, victim) && !HoldsAsTank(victim) &&
                pet->IsValidAttackTarget(k))
                loose.push_back(k);
        }
        Unit* fighting = pet->GetVictim();
        if (loose.empty())
        {
            Unit* aim = player->GetVictim();
            if (!fighting && aim && aim->IsAlive() && pet->IsValidAttackTarget(aim))
                pet->AI()->AttackStart(aim);
            return;
        }
        // the taunts keep times of their own - Torment's and Suffering's (halved) - and Torment and Suffering go with them
        // when they're ready: the Voidwalker's own autocast Torment kept Torment's cooldown running, so a taunt that waited
        // for it came seldom (the self test: the enemy came over, never taunted)
        uint64 tauntReady = 0, packReady = 0;
        {
            std::lock_guard lock(s_lock);
            tauntReady = s_voidTauntNext[player->GetGUID()];
            packReady = s_voidPackNext[player->GetGUID()];
        }
        std::size_t const packSize = std::count_if(loose.begin(), loose.end(), [pet](Creature* k) { return pet->IsWithinDistInMap(k, SUFFERING_RANGE); });
        if (packSize >= SUFFERING_AT && now >= packReady)
        {
            if (uint32 const suffering = PetSpellReady(pet, SUFFERING))
                pet->CastSpell(pet, suffering, false);
            pet->CastSpell(pet, VOID_CHALLENGE, true);
            std::lock_guard lock(s_lock);
            s_voidPackNext[player->GetGUID()] = now + VOID_PACK_EVERY_MS;
        }
        Creature* hold = nullptr;
        if (fighting && std::find(loose.begin(), loose.end(), fighting) != loose.end())
            hold = fighting->ToCreature();
        if (!hold)
            hold = *std::min_element(loose.begin(), loose.end(), [pet](Creature* a, Creature* b) { return pet->GetExactDist(a) < pet->GetExactDist(b); });
        if (hold->GetVictim() != pet && now >= tauntReady && pet->IsWithinDistInMap(hold, VOID_TAUNT_RANGE))
        {
            if (uint32 const torment = PetSpellReady(pet, TORMENT))
                pet->CastSpell(hold, torment, false);
            pet->CastSpell(hold, FEL_CHALLENGE, true);
            std::lock_guard lock(s_lock);
            s_voidTauntNext[player->GetGUID()] = now + VOID_TAUNT_EVERY_MS;
        }
        if (fighting != hold)
            pet->AI()->AttackStart(hold);
    }

    // Bedrock: the Lightning Shield strikes an enemy that hit the shaman (each enemy once every 3 sec)
    void BedrockOrb(Player* player, Unit* attacker)
    {
        Aura const* shield = OwnLightningShield(player);
        if (!shield || !attacker->IsAlive() || !OrbReady(player, attacker))
            return;
        uint32 const orb = sSpellMgr->GetSpellWithRank(LIGHTNING_SHIELD_ORB, shield->GetSpellInfo()->GetRank());
        if (!orb || player->CastSpell(attacker, orb, true) != SPELL_CAST_OK)
            return;
        uint64 const now = uint64(GameTime::GetGameTimeMS().count());
        std::lock_guard lock(s_lock);
        auto& struck = s_orbStruck[player->GetGUID()];
        if (struck.size() > 64)
            for (auto it = struck.begin(); it != struck.end();)
                it = now - it->second >= ORB_COOLDOWN_MS ? struck.erase(it) : std::next(it);
        struck[attacker->GetGUID()] = now;
    }

    // percent more damage a player does: Killer Instinct (any attack), Focused Fire (any damage - opened 2026-11-27),
    // Long Shot (Hunter spells), Predatory Reflexes (a melee attack: a swing - no spell - or a melee spell); Merciless
    // Strikes, Dirty Fighting (Rogue abilities). Slaughter from the Shadows, Demonic Pact and Naturalist are the game's
    // own again (rework.py OPENED): their auras do it, for everything
    int32 DamageDonePct(Player const* player, Unit const* victim, SpellInfo const* spell, bool periodic)
    {
        int32 pct = 0;
        if (spell && spell->SpellFamilyName == SPELLFAMILY_ROGUE)
        {
            if (!periodic && spell->HasEffect(SPELL_EFFECT_ADD_COMBO_POINTS))
                if (int32 const v = Value(player, MERCILESS_STRIKES, 5))
                    if (victim->HealthBelowPct(35))
                        pct += v;
            if (int32 const v = Value(player, DIRTY_FIGHTING, 5))
                if (victim->HasAuraType(SPELL_AURA_MOD_STUN))
                    pct += v;
        }
        if (AuraEffect const* eff = HighestRank(player, KILLER_INSTINCT))
            if (victim->GetAuraEffect(SPELL_AURA_MOD_STALKED, SPELLFAMILY_HUNTER, FLAG_HUNTERS_MARK, 0, 0, player->GetGUID()))
                pct += eff->GetAmount();
        if (int32 const v = Value(player, FOCUSED_FIRE, 2))
            if (Pet const* pet = player->GetPet(); pet && pet->IsAlive())
                pct += v;
        if (Hunter(spell))
        {
            if (!periodic && spell->DmgClass == SPELL_DAMAGE_CLASS_RANGED)
                if (int32 const v = Value(player, LONG_SHOT, 3))
                    if (player->GetDistance(victim) >= LONG_SHOT_DISTANCE)
                        pct += v;
        }
        if (!periodic && (!spell || spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE))
        {
            if (AuraEffect const* eff = player->GetAuraEffect(PREDATORY_REFLEXES_BUFF, EFFECT_0))
                pct += eff->GetAmount();
            if (AuraEffect const* eff = player->GetAuraEffect(COUNTER_STRIKE, EFFECT_0))   // the tree pass: counter-strike
                pct += eff->GetAmount();
        }
        return pct;
    }

    // Hawk Eye: Aspect of the Hawk and of the Dragonhawk give melee attack power too, a share of their ranged attack
    // power - a passive aura kept in step with them
    void UpdateTalonedAspect(Player* player)
    {
        int32 const pct = Value(player, HAWK_EYE, 3, 1);
        AuraEffect const* have = player->GetAuraEffect(TALONED_ASPECT, EFFECT_0);
        if (!pct && !have)
            return;
        int32 power = 0;
        if (pct > 0)
            for (AuraEffect const* eff : player->GetAuraEffectsByType(SPELL_AURA_MOD_RANGED_ATTACK_POWER))
                if (HawkAspect(eff->GetSpellInfo()))
                    power += eff->GetAmount() * pct / 100;
        if ((have && have->GetAmount() == power) || (!have && power <= 0))
            return;
        player->RemoveAurasDueToSpell(TALONED_ASPECT);
        if (power > 0)
            player->CastCustomSpell(player, TALONED_ASPECT, &power, nullptr, nullptr, true);
    }

    bool Paladin(SpellInfo const* spell)
    {
        return spell && spell->SpellFamilyName == SPELLFAMILY_PALADIN;
    }

    bool DamagingJudgement(SpellInfo const* spell)
    {
        return Paladin(spell) && (spell->SpellFamilyFlags[0] & FLAG_JUDGEMENT) && spell->HasEffect(SPELL_EFFECT_SCHOOL_DAMAGE);
    }

    // standing in your own Consecration
    bool InOwnConsecration(Unit* unit)
    {
        for (uint32 id : CONSECRATION)
            if (DynamicObject* area = unit->GetDynObject(id))
                if (unit->IsWithinDist(area, area->GetRadius()))
                    return true;
        return false;
    }

    // Ardent Defender's damage reduction below 35% health (its aura holds -1 - its script works the absorb out - so the
    // value comes from the rank's spell)
    int32 ArdentDefender(Unit const* unit)
    {
        for (uint8 r = 3; r > 0; --r)
            if (AuraEffect const* eff = unit->GetAuraEffect(ARDENT_DEFENDER + r - 1, EFFECT_0))
                return eff->GetSpellInfo()->Effects[EFFECT_0].CalcValue();
        return 0;
    }

    bool Warrior(SpellInfo const* spell)
    {
        return spell && spell->SpellFamilyName == SPELLFAMILY_WARRIOR;
    }

    // Mortal Strike, Slam, Overpower
    bool ArmsStrike(SpellInfo const* spell)
    {
        return Warrior(spell) && (spell->SpellFamilyFlags[0] & (FLAG_MORTAL_STRIKE | FLAG_SLAM | FLAG_OVERPOWER));
    }

    bool BleedPoisonDisease(SpellInfo const* spell)
    {
        return spell && (spell->Mechanic == MECHANIC_BLEED || (spell->GetAllEffectsMechanicMask() & (1 << MECHANIC_BLEED)) ||
            spell->Dispel == DISPEL_POISON || spell->Dispel == DISPEL_DISEASE);
    }

    bool Enraged(Unit const* unit)
    {
        for (auto const& [id, app] : unit->GetAppliedAuras())
            if (app->IsPositive() && app->GetBase()->GetSpellInfo()->Dispel == DISPEL_ENRAGE)
                return true;
        return false;
    }

    // the target bleeds from the player's Rend or Deep Wounds
    bool BleedingFrom(Unit const* target, Unit const* player)
    {
        for (AuraEffect const* eff : target->GetAuraEffectsByType(SPELL_AURA_PERIODIC_DAMAGE))
        {
            SpellInfo const* spell = eff->GetSpellInfo();
            if (eff->GetCasterGUID() == player->GetGUID() && Warrior(spell) &&
                ((spell->SpellFamilyFlags[0] & FLAG_REND) || (spell->SpellFamilyFlags[1] & FLAG1_DEEP_WOUNDS)))
                return true;
        }
        return false;
    }

    bool BladeWallUp(Unit const* unit)
    {
        return unit->HasAura(BLADE_WALL_ONE) || unit->HasAura(BLADE_WALL_GREAT);
    }

    // Single-Minded: a stack (1% damage) for every hit on the same target, up to the rank's; another target starts over
    void SingleMinded(Player* player, Unit* target, int32 maxStacks)
    {
        bool same;
        {
            std::lock_guard lock(s_lock);
            ObjectGuid& last = s_lastTarget[player->GetGUID()];
            same = last == target->GetGUID();
            last = target->GetGUID();
        }
        Aura* aura = player->GetAura(SINGLE_MINDED_BUFF);
        if (aura && !same)
        {
            aura->Remove();
            aura = nullptr;
        }
        if (!aura)
            player->AddAura(SINGLE_MINDED_BUFF, player);
        else if (aura->GetStackAmount() < maxStacks)
            aura->ModStackAmount(1);
        else
            aura->RefreshDuration();
    }
}

// ---- the Paladin and Priest in tandem (docs/TALENT_REWORK.md, agreed 2026-11-26): their talents reach each other's
// spells. A spell modifier acts on its own class's spells only, so such a talent carries a hidden companion of the
// other class, rank for rank (kept in step here); a buff that now reaches the other class's spells brings a companion
// too, and they go together. The rest: procs, damage and healing, below.
namespace
{
    using namespace NikoCraftRework;

    constexpr uint32 HOLY_POWER[] = { 5923, 5924, 5925, 5926, 25829 };
    constexpr uint32 HOLY_SPECIALIZATION[] = { 14889, 15008, 15009, 15010, 15011 };
    constexpr uint32 SPIRITUAL_FOCUS[] = { 20205, 20206, 20207, 20209, 20208 };
    constexpr uint32 DIVINE_FURY[] = { 18530, 18531, 18533, 18534, 18535 };
    constexpr uint32 ASPIRATION[] = { 47507, 47508 };
    constexpr uint32 IMPROVED_PW_SHIELD[] = { 14748, 14768, 14769 };
    constexpr uint32 ILLUMINATION[] = { 20210, 20212, 20213, 20214, 20215 };
    constexpr uint32 ILLUMINATION_MANA = 20272;
    constexpr uint32 INSPIRATION[] = { 14892, 15362, 15363 };
    constexpr uint32 INSPIRATION_BUFF[] = { 14893, 15357, 15359 };
    constexpr uint32 INFUSION_OF_LIGHT[] = { 53569, 53576 };
    constexpr uint32 INFUSION_BUFF[] = { 53672, 54149 };
    constexpr uint32 LIGHTS_GRACE[] = { 31833, 31835, 31836 };
    constexpr uint32 LIGHTS_GRACE_BUFF = 31834;
    constexpr uint32 SURGE_OF_LIGHT_BUFF = 33151;
    constexpr uint32 BORROWED_TIME[] = { 52795, 52797, 52798, 52799, 52800 };
    constexpr uint32 BORROWED_TIME_BUFF[] = { 59887, 59888, 59889, 59890, 59891 };
    constexpr uint32 ART_OF_WAR[] = { 53486, 53488 };
    constexpr uint32 ART_OF_WAR_BUFF[] = { 53489, 59578 };
    constexpr uint32 SHADOW_WEAVING[] = { 15257, 15331, 15332 };
    constexpr uint32 SHADOW_WEAVING_BUFF = 15258;
    constexpr uint32 MISERY[] = { 33191, 33192, 33193 };
    constexpr uint32 MISERY_DEBUFF[] = { 33196, 33197, 33198 };
    constexpr uint32 TWISTED_FAITH[] = { 47573, 47577, 47578, 51166, 51167 };
    constexpr uint32 RAPTURE[] = { 47535, 47536, 47537 };
    constexpr uint32 RAPTURE_MANA = 47755;
    constexpr uint32 REFLECTIVE_SHIELD[] = { 33201, 33202 };
    constexpr uint32 REFLECTIVE_SHIELD_DAMAGE = 33619;
    constexpr uint32 SPIRITUAL_ATTUNEMENT[] = { 31785, 33776 };
    constexpr uint32 SPIRITUAL_ATTUNEMENT_MANA = 31786;
    constexpr uint32 VAMPIRIC_EMBRACE = 15286, VAMPIRIC_EMBRACE_HEAL = 15290;
    constexpr uint32 SACRED_SHIELD = 53601, HOLY_SHIELD_1 = 20925, WEAKENED_SOUL = 6788;
    constexpr uint32 FLAG_PW_SHIELD = 0x1, FLAG_RENEW = 0x40, FLAG_GREATER_HEAL = 0x1000, FLAG_MIND_BLAST = 0x2000;   // Priest, word 0
    constexpr uint32 FLAG_SW_PAIN = 0x8000;                                                                      // Priest, word 0
    constexpr uint32 FLAG_HOLY_SHOCK = 0x200000, FLAG_FLASH_OF_LIGHT = 0x40000000, FLAG_HOLY_LIGHT = 0x80000000;   // Paladin, word 0
    constexpr uint32 FLAG1_EXORCISM = 0x2;                                                                       // Paladin, word 1

    // a talent's rank (1..N) - its ranks aren't consecutive ids; 0: none. An aura on its way off doesn't count
    template <std::size_t N>
    uint8 RankOf(Unit const* unit, uint32 const (&ranks)[N])
    {
        for (std::size_t r = N; r > 0; --r)
            if (Aura const* aura = unit->GetAura(ranks[r - 1]); aura && !aura->IsRemoved())
                return uint8(r);
        return 0;
    }

    bool PaladinFlag(SpellInfo const* spell, uint32 flag0, uint32 flag1 = 0)
    {
        return spell && spell->SpellFamilyName == SPELLFAMILY_PALADIN && ((spell->SpellFamilyFlags[0] & flag0) || (spell->SpellFamilyFlags[1] & flag1));
    }

    bool PriestFlag(SpellInfo const* spell, uint32 flag0)
    {
        return spell && spell->SpellFamilyName == SPELLFAMILY_PRIEST && (spell->SpellFamilyFlags[0] & flag0);
    }

    bool PaladinHeal(SpellInfo const* spell)
    {
        return spell && spell->SpellFamilyName == SPELLFAMILY_PALADIN && spell->HasEffect(SPELL_EFFECT_HEAL);
    }

    bool PriestHeal(SpellInfo const* spell)
    {
        return spell && spell->SpellFamilyName == SPELLFAMILY_PRIEST && (spell->HasEffect(SPELL_EFFECT_HEAL) ||
            spell->HasEffect(SPELL_EFFECT_HEAL_PCT));
    }

    bool Exorcism(SpellInfo const* spell)
    {
        return PaladinFlag(spell, 0, FLAG1_EXORCISM);
    }

    bool HolyDamage(SpellInfo const* spell)
    {
        return spell && !spell->IsPositive() && (spell->GetSchoolMask() & SPELL_SCHOOL_MASK_HOLY);
    }

    bool ShadowDamage(SpellInfo const* spell)
    {
        return spell && !spell->IsPositive() && (spell->GetSchoolMask() & SPELL_SCHOOL_MASK_SHADOW);
    }

    // talent -> its companion of the other class, rank for rank
    struct Companion { uint32 const* ranks; uint8 count; uint32 first; };
    Companion const COMPANIONS[] = {
        { SPIRITUAL_FOCUS, 5, SPIRITUAL_FOCUS_PRIEST },
        { DIVINE_FURY, 5, DIVINE_FURY_PALADIN },
        { ASPIRATION, 2, ASPIRATION_PALADIN },
    };

    void SyncCompanions(Player* player, uint32 changed)
    {
        for (Companion const& c : COMPANIONS)
        {
            if (std::find(c.ranks, c.ranks + c.count, changed) == c.ranks + c.count)
                continue;
            uint8 rank = 0;
            for (uint8 r = c.count; r > 0 && !rank; --r)
                if (Aura const* aura = player->GetAura(c.ranks[r - 1]); aura && !aura->IsRemoved())
                    rank = r;
            for (uint8 r = 1; r <= c.count; ++r)
            {
                uint32 const id = c.first + r - 1;
                if (r == rank && !player->HasAura(id))
                    player->AddAura(id, player);
                else if (r != rank && player->HasAura(id))
                    player->RemoveAurasDueToSpell(id);
            }
        }
    }

    // the twins rule (2026-11-26 to 11-27) took the weaker of Holy Power and Holy Specialization off again; both count
    // now (the talents opened again, rework.py OPENED) - this only takes the old aura off a character that still has it
    void SyncLightTwins(Player* player)
    {
        if (player->HasAura(LIGHT_TWINS_CRIT))
            player->RemoveAurasDueToSpell(LIGHT_TWINS_CRIT);
    }

    // a buff and its companion: on together; `both` - either one used up takes the other
    struct Pair { uint32 buff; uint32 companion; bool both; };
    Pair const PAIRS[] = {
        { SURGE_OF_LIGHT_BUFF, SURGE_PALADIN, true },
        { INFUSION_BUFF[0], INFUSION_PRIEST, true },
        { INFUSION_BUFF[1], INFUSION_PRIEST + 1, true },
        { LIGHTS_GRACE_BUFF, LIGHTS_GRACE_PRIEST, false },
    };

    void PairApplied(Player* player, uint32 id)
    {
        for (Pair const& p : PAIRS)
            if (id == p.buff)
            {
                if (Aura* companion = player->GetAura(p.companion))
                    companion->RefreshDuration();
                else
                    player->AddAura(p.companion, player);
            }
    }

    void PairRemoved(Player* player, uint32 id)
    {
        for (Pair const& p : PAIRS)
        {
            uint32 const other = id == p.buff ? p.companion : (id == p.companion && p.both ? p.buff : 0);
            if (other)
                if (Aura* aura = player->GetAura(other); aura && !aura->IsRemoved())
                    aura->Remove();
        }
    }

    // Dusk and Dawn: a Holy spell that hits makes the next Shadow spell stronger, and the other way round
    void DuskAndDawnHit(Player* player, SpellInfo const* spell)
    {
        int32 bp = Value(player, DUSK_AND_DAWN, 2);
        if (!bp)
            return;
        if (HolyDamage(spell))
        {
            player->RemoveAurasDueToSpell(DUSK_FALLS);
            player->CastCustomSpell(player, DUSK_FALLS, &bp, nullptr, nullptr, true);
        }
        if (ShadowDamage(spell))
        {
            player->RemoveAurasDueToSpell(DAWN_BREAKS);
            player->CastCustomSpell(player, DAWN_BREAKS, &bp, nullptr, nullptr, true);
        }
    }

    // percent more damage from the tandem: Twisted Faith on Exorcism and Judgements, Shadow Weaving's stacks on Holy
    // damage; `consume`: a direct hit - it uses up Dusk Falls (a Shadow spell) or Dawn Breaks (a Holy one)
    int32 TandemDamagePct(Player* player, Unit const* victim, SpellInfo const* spell, bool consume)
    {
        int32 pct = 0;
        if (!spell)
            return 0;
        if (consume && (Exorcism(spell) || DamagingJudgement(spell)))
            if (uint8 const r = RankOf(player, TWISTED_FAITH))
                if (victim->GetAuraEffect(SPELL_AURA_PERIODIC_DAMAGE, SPELLFAMILY_PRIEST, FLAG_SW_PAIN, 0, 0, player->GetGUID()))
                    if (AuraEffect const* eff = player->GetAuraEffect(TWISTED_FAITH[r - 1], EFFECT_1))
                        pct += eff->GetAmount();
        if (HolyDamage(spell) && RankOf(player, SHADOW_WEAVING))
            if (Aura const* weaving = player->GetAura(SHADOW_WEAVING_BUFF, player->GetGUID()))
                pct += weaving->GetStackAmount();
        if (consume)
        {
            uint32 const next = ShadowDamage(spell) ? DUSK_FALLS : (HolyDamage(spell) ? DAWN_BREAKS : 0);
            if (next)
                if (Aura* buff = player->GetAura(next))
                {
                    if (AuraEffect const* eff = buff->GetEffect(EFFECT_0))
                        pct += eff->GetAmount();
                    buff->Remove();
                }
        }
        return pct;
    }

    // a spell of the player's hit or healed (the hit phase)
    void TandemProc(Player* player, Unit* target, uint32 procFlag, uint32 procExtra, SpellInfo const* spell, uint32 amount)
    {
        if (!spell || !(procExtra & (PROC_EX_NORMAL_HIT | PROC_EX_CRITICAL_HIT)))
            return;
        bool const crit = procExtra & PROC_EX_CRITICAL_HIT;
        bool const periodic = procFlag & PROC_FLAG_DONE_PERIODIC;
        if (crit && PriestHeal(spell))
        {
            // Infusion of Light: a Priest heal's crit too
            if (uint8 const r = RankOf(player, INFUSION_OF_LIGHT))
                player->CastSpell(player, INFUSION_BUFF[r - 1], true);
            // Illumination: a Priest heal's crit gives back 30% of its base mana too
            if (uint8 const r = RankOf(player, ILLUMINATION))
                if (roll_chance_i(20 * r))
                {
                    int32 const cost = int32(spell->ManaCost) + int32(CalculatePct(player->GetCreateMana(), spell->ManaCostPercentage));
                    int32 const mana = CalculatePct(cost, 30);
                    if (mana > 0)
                        player->CastCustomSpell(player, ILLUMINATION_MANA, &mana, nullptr, nullptr, true);
                }
        }
        // Inspiration: a Paladin heal's crit too
        if (crit && target && PaladinHeal(spell))
            if (uint8 const r = RankOf(player, INSPIRATION))
                player->CastSpell(target, INSPIRATION_BUFF[r - 1], true);
        // Light's Grace: after a Greater Heal too
        if (!periodic && PriestFlag(spell, FLAG_GREATER_HEAL))
            if (uint8 const r = RankOf(player, LIGHTS_GRACE))
                if (roll_chance_i(r == 3 ? 100 : 33 * r))
                    player->CastSpell(player, LIGHTS_GRACE_BUFF, true);
        // Twin Lights: Holy Shock's heal on a target with your Renew renews it
        if (!periodic && target && PaladinFlag(spell, FLAG_HOLY_SHOCK) && PaladinHeal(spell) && Value(player, TWIN_LIGHTS, 2))
            if (AuraEffect* renew = target->GetAuraEffect(SPELL_AURA_PERIODIC_HEAL, SPELLFAMILY_PRIEST, FLAG_RENEW, 0, 0, player->GetGUID()))
                renew->GetBase()->RefreshDuration();
        // The Art of War: a Mind Blast crit too
        if (crit && PriestFlag(spell, FLAG_MIND_BLAST))
            if (uint8 const r = RankOf(player, ART_OF_WAR))
                player->CastSpell(player, ART_OF_WAR_BUFF[r - 1], true);
        // Shadow Weaving: Judgements and Exorcism weave it too
        if (DamagingJudgement(spell) || Exorcism(spell))
            if (uint8 const r = RankOf(player, SHADOW_WEAVING))
                if (roll_chance_i(r == 3 ? 100 : 33 * r))
                    player->CastSpell(player, SHADOW_WEAVING_BUFF, true);
        // Misery: Judgements put it on too
        if (DamagingJudgement(spell) && target && target != player)
            if (uint8 const r = RankOf(player, MISERY))
                player->CastSpell(target, MISERY_DEBUFF[r - 1], true);
        // Vampiric Embrace: a Paladin spell's single-target Holy damage heals too (as a Shadow spell's: 15%, a fifth of it
        // to the party)
        if (amount && target && target != player && spell->SpellFamilyName == SPELLFAMILY_PALADIN && HolyDamage(spell) &&
            !spell->IsAffectingArea())
            if (AuraEffect const* embrace = player->GetAuraEffect(VAMPIRIC_EMBRACE, EFFECT_0))
            {
                int32 const total = int32(CalculatePct(amount, embrace->GetAmount()));
                int32 team = total / 5;
                int32 self = total - team;
                if (self > 0)
                    player->CastCustomSpell(player, VAMPIRIC_EMBRACE_HEAL, &team, &self, nullptr, true);
            }
        if (!periodic && amount)                // a hit that does damage (not a debuff like Misery's, not a tick)
            DuskAndDawnHit(player, spell);
    }

    // Sacred Shield on anyone (a bot tank too): Improved Power Word: Shield makes its shield stronger
    void SacredShieldApplied(Aura* aura)
    {
        if (aura->GetId() != SACRED_SHIELD)
            return;
        if (Unit* caster = aura->GetCaster())
            if (uint8 const r = RankOf(caster, IMPROVED_PW_SHIELD))
                if (AuraEffect* eff = aura->GetEffect(EFFECT_0))
                    eff->ChangeAmount(int32(int64(eff->GetAmount()) * (100 + 5 * r) / 100));
    }

    // auras going on and off a player: companions, the twins, pairs; Power Word: Shield and Weakened Soul on oneself
    // (Bulwark of Faith)
    void TandemAuraApply(Player* player, Aura* aura)
    {
        uint32 const id = aura->GetId();
        SyncCompanions(player, id);
        if (std::find(std::begin(HOLY_POWER), std::end(HOLY_POWER), id) != std::end(HOLY_POWER) ||
            std::find(std::begin(HOLY_SPECIALIZATION), std::end(HOLY_SPECIALIZATION), id) != std::end(HOLY_SPECIALIZATION))
            SyncLightTwins(player);
        PairApplied(player, id);
        if (aura->GetCasterGUID() != player->GetGUID())
            return;
        int32 const bulwark = Value(player, BULWARK_OF_FAITH, 2);
        if (!bulwark)
            return;
        if (PriestFlag(aura->GetSpellInfo(), FLAG_PW_SHIELD) && aura->GetSpellInfo()->HasAura(SPELL_AURA_SCHOOL_ABSORB))
        {
            player->RemoveAurasDueToSpell(BULWARK_OF_FAITH_BUFF);
            player->CastCustomSpell(player, BULWARK_OF_FAITH_BUFF, &bulwark, nullptr, nullptr, true);
        }
        if (id == WEAKENED_SOUL && aura->GetMaxDuration() > 0)
        {
            int32 const shorter = std::max(1000, aura->GetMaxDuration() - 2000 * (bulwark / 15));
            aura->SetMaxDuration(shorter);
            aura->SetDuration(shorter);
        }
    }

    void TandemAuraRemove(Player* player, Aura const* aura)
    {
        uint32 const id = aura->GetId();
        SyncCompanions(player, id);
        if (std::find(std::begin(HOLY_POWER), std::end(HOLY_POWER), id) != std::end(HOLY_POWER) ||
            std::find(std::begin(HOLY_SPECIALIZATION), std::end(HOLY_SPECIALIZATION), id) != std::end(HOLY_SPECIALIZATION))
            SyncLightTwins(player);
        PairRemoved(player, id);
        if (aura->GetCasterGUID() == player->GetGUID() && PriestFlag(aura->GetSpellInfo(), FLAG_PW_SHIELD) &&
            aura->GetSpellInfo()->HasAura(SPELL_AURA_SCHOOL_ABSORB))
            player->RemoveAurasDueToSpell(BULWARK_OF_FAITH_BUFF);
    }
}

// ---- the game's own class-wide talents, opened ---------------------------------------
// A talent whose tooltip names a kind of spell - "your abilities" (Impale), "all spells" (Spell Power), "your Fire
// spells" (Fire Power), "your healing spells" (Spiritual Healing) - reaches the same kind among your other classes'
// spells and your Classless ones too. On its own class's spells it acts as the game has it (its own mask). Talents for
// named spells (Fanaticism, Incite, Spell Impact) and buffs you cast (Arcane Power, Cold Blood) stay as they are.
// Every class's copy adds up. NikoCraft.Talents.OpenClassWide = 0 turns it off.
namespace
{
    // what such a talent reaches beyond its own class
    enum OpenKind : uint32
    {
        OPEN_MELEE    = 0x01,       // melee attacks (Armless Strike, Mortal Strike, Sinister Strike...)
        OPEN_RANGED   = 0x02,       // ranged attacks (Rock Throw, a hunter's shots, Throw)
        OPEN_MAGIC    = 0x04,       // spells
        OPEN_ANY      = OPEN_MELEE | OPEN_RANGED | OPEN_MAGIC,
        OPEN_DAMAGE   = 0x10,
        OPEN_HEAL     = 0x20,
        OPEN_PERIODIC = 0x40,       // periodic damage or healing only (as a target's kind: it has such an effect)
        OPEN_INSTANT  = 0x80,       // instant spells only (no cast time; channeled ones count)
    };

    struct OpenTalent
    {
        uint32 talentId;
        uint8 effects;              // a bit per effect index
        uint32 kind;
        uint32 schools;             // the target shares one of these schools
    };

    constexpr uint32 SCHOOLS_ALL = SPELL_SCHOOL_MASK_ALL;
    OpenTalent const OPEN_TALENTS[] = {
        { 662,  0x1, OPEN_MELEE | OPEN_DAMAGE, SCHOOLS_ALL },                       // Impale: crit damage, your abilities
        { 269,  0x1, OPEN_MELEE | OPEN_DAMAGE, SCHOOLS_ALL },                       // Lethality: crit damage, combo point builders
        { 1718, 0x3, OPEN_MELEE | OPEN_DAMAGE, SCHOOLS_ALL },                       // Find Weakness: your offensive abilities
        { 2048, 0x2, OPEN_MELEE | OPEN_DAMAGE, SCHOOLS_ALL },                       // Annihilation: crit, melee special abilities
        { 1349, 0x1, OPEN_RANGED | OPEN_DAMAGE, SCHOOLS_ALL },                      // Mortal Shots: crit damage, ranged abilities
        { 1826, 0x1, OPEN_MAGIC | OPEN_DAMAGE, SCHOOLS_ALL },                       // Spell Power: crit damage, all spells
        { 1851, 0x1, OPEN_MAGIC | OPEN_DAMAGE, SCHOOLS_ALL },                       // Burnout: crit damage, all spells
        { 73,   0x1, OPEN_MAGIC | OPEN_DAMAGE, SPELL_SCHOOL_MASK_FROST },           // Ice Shards: crit damage, Frost spells
        { 35,   0x3, OPEN_MAGIC | OPEN_DAMAGE, SPELL_SCHOOL_MASK_FIRE },            // Fire Power: Fire spells
        { 76,   0x1, OPEN_MAGIC | OPEN_DAMAGE, SPELL_SCHOOL_MASK_ARCANE },          // Arcane Focus: hit, Arcane spells
        { 967,  0x1, OPEN_MAGIC | OPEN_DAMAGE, SPELL_SCHOOL_MASK_FIRE | SPELL_SCHOOL_MASK_SHADOW },  // Ruin: Destruction spells
        { 981,  0x1, OPEN_MAGIC | OPEN_DAMAGE, SPELL_SCHOOL_MASK_FIRE | SPELL_SCHOOL_MASK_SHADOW },  // Devastation: the same
        { 966,  0x3, OPEN_MAGIC | OPEN_DAMAGE, SPELL_SCHOOL_MASK_FIRE },            // Emberstorm: Fire spells
        { 1042, 0x3, OPEN_MAGIC | OPEN_DAMAGE, SPELL_SCHOOL_MASK_SHADOW },          // Shadow Mastery: Shadow spells
        { 462,  0x3, OPEN_MAGIC | OPEN_DAMAGE, SPELL_SCHOOL_MASK_SHADOW },          // Darkness: Shadow spells
        { 463,  0x1, OPEN_MAGIC | OPEN_DAMAGE, SPELL_SCHOOL_MASK_SHADOW },          // Shadow Focus: hit, Shadow spells
        { 565,  0x1, OPEN_MAGIC | OPEN_DAMAGE, SPELL_SCHOOL_MASK_FIRE | SPELL_SCHOOL_MASK_FROST | SPELL_SCHOOL_MASK_NATURE }, // Elemental Fury
        { 1898, 0x3, OPEN_MAGIC | OPEN_DAMAGE | OPEN_HEAL | OPEN_INSTANT, SCHOOLS_ALL },     // Twin Disciplines: instant spells
        { 2238, 0x1, OPEN_ANY | OPEN_DAMAGE | OPEN_HEAL | OPEN_PERIODIC, SCHOOLS_ALL },      // Genesis: periodic effects
        { 404,  0x3, OPEN_ANY | OPEN_HEAL, SCHOOLS_ALL },                           // Spiritual Healing: your healing spells
        { 828,  0x3, OPEN_ANY | OPEN_HEAL, SCHOOLS_ALL },                           // Gift of Nature: all healing spells
        { 594,  0x1, OPEN_ANY | OPEN_HEAL, SCHOOLS_ALL },                           // Tidal Mastery: crit, healing spells
        { 1789, 0x1, OPEN_ANY | OPEN_HEAL | OPEN_PERIODIC, SCHOOLS_ALL },           // Empowered Rejuvenation: heals over time
    };

    struct OpenMod { uint8 effIndex; uint32 kind; uint32 schools; };
    std::unordered_map<uint32, std::vector<OpenMod>> s_openMods;   // a talent rank's spell -> its opened effects
    std::unordered_set<uint32> s_petSpells;                         // the pets' own (an imp's Firebolt is the imp's)
    std::once_flag s_openBuilt;
    std::atomic<bool> s_openEnabled{ true };

    void BuildOpenTalents()
    {
        for (OpenTalent const& t : OPEN_TALENTS)
        {
            TalentEntry const* talent = sTalentStore.LookupEntry(t.talentId);
            if (!talent)
            {
                LOG_ERROR("server.loading", "NikoCraft: open talents - talent {} not found", t.talentId);
                continue;
            }
            for (uint32 rank : talent->RankID)
                if (rank)
                    for (uint8 e = 0; e < MAX_SPELL_EFFECTS; ++e)
                        if (t.effects & (1 << e))
                            s_openMods[rank].push_back({ e, t.kind, t.schools });
        }
        // the pets' skill lines: the creature families' (hunter pets, the warlock's demons, the ghoul), and any "Pet - "
        std::unordered_set<uint32> petLines;
        for (uint32 i = 0; i < sCreatureFamilyStore.GetNumRows(); ++i)
            if (CreatureFamilyEntry const* family = sCreatureFamilyStore.LookupEntry(i))
                for (uint32 line : family->skillLine)
                    if (line)
                        petLines.insert(line);
        for (uint32 i = 0; i < sSkillLineStore.GetNumRows(); ++i)
            if (SkillLineEntry const* line = sSkillLineStore.LookupEntry(i))
                if (line->name[LOCALE_enUS] && std::string_view(line->name[LOCALE_enUS]).substr(0, 3) == "Pet")
                    petLines.insert(line->id);
        for (uint32 i = 0; i < sSkillLineAbilityStore.GetNumRows(); ++i)
            if (SkillLineAbilityEntry const* ability = sSkillLineAbilityStore.LookupEntry(i))
                if (petLines.count(ability->SkillLine))
                    s_petSpells.insert(ability->Spell);
        LOG_INFO("server.loading", ">> NikoCraft: {} class-wide talents reach other classes' spells ({} ranks; {} pet spells left out)",
            std::size(OPEN_TALENTS), s_openMods.size(), s_petSpells.size());
    }

    bool ClassFamily(uint32 family)
    {
        switch (family)
        {
            case SPELLFAMILY_MAGE: case SPELLFAMILY_WARRIOR: case SPELLFAMILY_WARLOCK: case SPELLFAMILY_PRIEST:
            case SPELLFAMILY_DRUID: case SPELLFAMILY_ROGUE: case SPELLFAMILY_HUNTER: case SPELLFAMILY_PALADIN:
            case SPELLFAMILY_SHAMAN: case SPELLFAMILY_DEATHKNIGHT:
                return true;
            default:
                return false;
        }
    }

    // a spell's kind: attack or spell, damage and/or healing, periodic, instant
    uint32 KindOf(SpellInfo const* spell)
    {
        uint32 kind = spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE ? OPEN_MELEE
            : spell->DmgClass == SPELL_DAMAGE_CLASS_RANGED ? OPEN_RANGED : OPEN_MAGIC;
        for (SpellEffectInfo const& eff : spell->Effects)
        {
            switch (eff.Effect)
            {
                case SPELL_EFFECT_SCHOOL_DAMAGE: case SPELL_EFFECT_HEALTH_LEECH: case SPELL_EFFECT_WEAPON_DAMAGE_NOSCHOOL:
                case SPELL_EFFECT_WEAPON_PERCENT_DAMAGE: case SPELL_EFFECT_WEAPON_DAMAGE: case SPELL_EFFECT_NORMALIZED_WEAPON_DMG:
                    kind |= OPEN_DAMAGE;
                    break;
                case SPELL_EFFECT_HEAL:
                    kind |= OPEN_HEAL;
                    break;
                default:
                    break;
            }
            if (!eff.IsAura())
                continue;
            switch (eff.ApplyAuraName)
            {
                case SPELL_AURA_PERIODIC_DAMAGE: case SPELL_AURA_PERIODIC_LEECH: case SPELL_AURA_PERIODIC_DAMAGE_PERCENT:
                    kind |= OPEN_DAMAGE | OPEN_PERIODIC;
                    break;
                case SPELL_AURA_PERIODIC_HEAL: case SPELL_AURA_OBS_MOD_HEALTH:
                    kind |= OPEN_HEAL | OPEN_PERIODIC;
                    break;
                default:
                    break;
            }
        }
        if (!spell->CastTimeEntry || spell->CastTimeEntry->CastTime <= 0)
            kind |= OPEN_INSTANT;
        return kind;
    }

    bool OpenReaches(OpenMod const& o, SpellInfo const* spell)
    {
        uint32 const kind = KindOf(spell);
        if (!(kind & o.kind & OPEN_ANY) || !(kind & o.kind & (OPEN_DAMAGE | OPEN_HEAL)))
            return false;
        if ((o.kind & OPEN_PERIODIC) && !(kind & OPEN_PERIODIC))
            return false;
        if ((o.kind & OPEN_INSTANT) && !(kind & OPEN_INSTANT))
            return false;
        return (spell->GetSchoolMask() & o.schools) != 0;
    }
}

namespace NikoCraftRework
{
    int32 BestMarked(Unit const* unit, int32 mark)
    {
        int32 best = 0;
        if (unit)
            for (AuraEffect const* eff : unit->GetAuraEffectsByType(SPELL_AURA_DUMMY))
                if (eff->GetMiscValue() == mark)
                    best = std::max(best, eff->GetAmount());
        return best;
    }

    int32 SumMarked(Unit const* unit, int32 mark)
    {
        int32 sum = 0;
        if (unit)
            for (AuraEffect const* eff : unit->GetAuraEffectsByType(SPELL_AURA_DUMMY))
                if (eff->GetMiscValue() == mark)
                    sum += eff->GetAmount();
        return sum;
    }

    void LoadConfig()
    {
        s_openEnabled = sConfigMgr->GetOption<bool>("NikoCraft.Talents.OpenClassWide", true);
    }

    void LoadOpenTalents()
    {
        std::call_once(s_openBuilt, BuildOpenTalents);
    }

    bool OpenTalentAffects(Player const* player, SpellInfo const* spell, SpellModifier const* mod)
    {
        if (!s_openEnabled || !player || !spell || !mod || !mod->ownerAura)
            return false;
        std::call_once(s_openBuilt, BuildOpenTalents);
        auto const it = s_openMods.find(mod->spellId);
        if (it == s_openMods.end() || !spell->IsAffectedBySpellMods())
            return false;
        SpellInfo const* talent = mod->ownerAura->GetSpellInfo();
        if (spell->SpellFamilyName == talent->SpellFamilyName)
            return false;                           // its own class's spells: the game's own mask, as ever
        if (spell->SpellFamilyName == SPELLFAMILY_GENERIC)
        {
            if (!player->HasSpell(spell->Id))       // a Classless spell you know - not an item's or a creature's
                return false;
        }
        else if (!ClassFamily(spell->SpellFamilyName) || s_petSpells.count(spell->Id))
            return false;
        for (OpenMod const& o : it->second)
        {
            SpellEffectInfo const& eff = talent->Effects[o.effIndex];
            if (eff.MiscValue == int32(mod->op) && eff.SpellClassMask == mod->mask)
                return OpenReaches(o, spell);
        }
        return false;
    }

    int32 Value(Unit const* unit, uint32 firstRank, uint8 ranks, uint8 effIndex)
    {
        if (!unit)
            return 0;
        for (uint8 r = ranks; r > 0; --r)
            if (AuraEffect const* eff = unit->GetAuraEffect(firstRank + r - 1, effIndex))
                return eff->GetAmount();
        return 0;
    }

    void ModifyDamageTaken(Unit* victim, SpellInfo const* spell, uint32& damage, Unit* attacker)
    {
        if (!damage || !victim)
            return;
        int32 pct = 0;
        // Stand Together: a player and its pet, while the pet attacks the player's target
        Player* owner = victim->IsPlayer() ? victim->ToPlayer() : (victim->IsPet() ? victim->ToPet()->GetOwner() : nullptr);
        if (owner)
            if (int32 const v = Value(owner, STAND_TOGETHER, 3))
                if (PetOnSameTarget(owner))
                    pct += v;
        if (!victim->IsPlayer())
        {
            if (pct > 0)
                damage = std::max<uint32>(1, uint32(uint64(damage) * uint32(100 - std::min(pct, 90)) / 100));
            return;
        }
        if (BleedPoisonDisease(spell))
            pct += Value(victim, SHRUG_IT_OFF, 5);
        if (int32 const v = Value(victim, INDOMITABLE_FURY, 3))
            if (Enraged(victim))
                pct += v;
        if (int32 const v = Value(victim, HOLD_THE_LINE, 5))
            if (victim->getAttackers().size() >= 3)
                pct += v;
        if (int32 const v = Value(victim, LAST_BASTION, 5))
            if (victim->HealthBelowPct(30))
                pct += std::max(0, v - ArdentDefender(victim));  // with Ardent Defender: the stronger counts
        if (int32 const v = Value(victim, CONSECRATED_GROUND, 5))
            if (InOwnConsecration(victim))
                pct += v;
        if (int32 const v = Value(victim, FROZEN_BULWARK, 5))
            if (victim->HasAura(FROST_PRESENCE))
                pct += v;
        if (int32 const v = Value(victim, PLAGUE_WARD, 5))
            if (attacker && (attacker->HasAura(FROST_FEVER, victim->GetGUID()) || attacker->HasAura(BLOOD_PLAGUE, victim->GetGUID())))
                pct += v;
        if (int32 const v = Value(victim, EARTHEN_GUARD, 3))
            if (ShamanShieldUp(victim))
                pct += v;
        if (pct > 0)
            damage = std::max<uint32>(1, uint32(uint64(damage) * uint32(100 - std::min(pct, 90)) / 100));
    }

    void ModifySpellDamageDone(Unit* attacker, Unit* victim, SpellInfo const* spell, int32& damage)
    {
        Player* player = attacker ? attacker->ToPlayer() : nullptr;
        if (damage <= 0 || !player || !victim)
            return;
        int32 pct = DamageDonePct(player, victim, spell, false) + TandemDamagePct(player, victim, spell, true);
        if (ArmsStrike(spell))
            if (int32 const v = Value(player, CALCULATED_STRIKES, 5))
                if (victim->GetHealthPct() > 75.f)
                    pct += v;
        if (pct > 0)
            damage += int32(int64(damage) * pct / 100);
    }

    void ModifyMeleeDamageDone(Unit* attacker, Unit* victim, uint32& damage)
    {
        Player const* player = attacker ? attacker->ToPlayer() : nullptr;
        if (!damage || !player || !victim)
            return;
        if (int32 const pct = DamageDonePct(player, victim, nullptr, false); pct > 0)
            damage += uint32(uint64(damage) * pct / 100);
    }

    void ModifyPeriodicDamageDone(Unit* attacker, Unit* victim, SpellInfo const* spell, uint32& damage)
    {
        Player* player = attacker ? attacker->ToPlayer() : nullptr;
        if (!damage || !player || !victim)
            return;
        if (int32 const pct = DamageDonePct(player, victim, spell, true) + TandemDamagePct(player, victim, spell, false); pct > 0)
            damage += uint32(uint64(damage) * pct / 100);
    }

    void OnProc(Unit* self, bool isVictim, Unit* target, uint32 procFlag, uint32 procExtra, SpellInfo const* procSpell, uint32 amount)
    {
        Player* player = self ? self->ToPlayer() : nullptr;
        if (player && !isVictim)
            TandemProc(player, target, procFlag, procExtra, procSpell, amount);     // heals on oneself too
        if (!player || !target || target == self)
            return;

        uint32 const meleeDone = PROC_FLAG_DONE_MELEE_AUTO_ATTACK | PROC_FLAG_DONE_SPELL_MELEE_DMG_CLASS;
        uint32 const meleeTaken = PROC_FLAG_TAKEN_MELEE_AUTO_ATTACK | PROC_FLAG_TAKEN_SPELL_MELEE_DMG_CLASS;
        bool const landed = procExtra & (PROC_EX_NORMAL_HIT | PROC_EX_CRITICAL_HIT);

        // Reckoning (changed): each weapon swing takes one of its charges
        if (!isVictim && (procFlag & PROC_FLAG_DONE_MELEE_AUTO_ATTACK))
            if (Aura* reckoning = player->GetAura(RECKONING_BUFF))
                reckoning->DropCharge();

        // Sanguine Strikes: a Blood Strike or Heart Strike that lands heals
        if (!isVictim && landed && procSpell && procSpell->SpellFamilyName == SPELLFAMILY_DEATHKNIGHT &&
            (procSpell->SpellFamilyFlags[0] & (FLAG_BLOOD_STRIKE | FLAG_HEART_STRIKE)))
            if (int32 const v = Value(player, SANGUINE_STRIKES, 2))
            {
                int32 const heal = int32(player->CountPctFromMaxHealth(v));
                player->CastCustomSpell(player, SANGUINE_STRIKES_HEAL, &heal, nullptr, nullptr, true);
            }

        // a damaging Judgement: Unwavering Faith heals, Humbling Judgement weakens the target
        if (!isVictim && landed && DamagingJudgement(procSpell))
        {
            if (int32 const v = Value(player, UNWAVERING_FAITH, 5))
            {
                int32 const heal = int32(player->CountPctFromMaxHealth(v));
                player->CastCustomSpell(player, UNWAVERING_FAITH_HEAL, &heal, nullptr, nullptr, true);
            }
            if (int32 const v = Value(player, HUMBLING_JUDGEMENT, 5))
            {
                int32 const weaker = -v;
                player->CastCustomSpell(target, HUMBLING_JUDGEMENT_DEBUFF, &weaker, nullptr, nullptr, true);
            }
        }

        // Righteous Fervor: a melee crit restores mana
        if (!isVictim && (procFlag & meleeDone) && (procExtra & PROC_EX_CRITICAL_HIT))
            if (int32 const v = Value(player, RIGHTEOUS_FERVOR, 3))
                if (uint32 const maxMana = player->GetMaxPower(POWER_MANA))
                {
                    int32 const mana = int32(uint64(maxMana) * v / 100);
                    player->CastCustomSpell(player, RIGHTEOUS_FERVOR_MANA, &mana, nullptr, nullptr, true);
                }
        if (!isVictim && (procFlag & meleeDone) && (procExtra & (PROC_EX_NORMAL_HIT | PROC_EX_CRITICAL_HIT)))
        {
            bool const crit = procExtra & PROC_EX_CRITICAL_HIT;
            if (int32 const maxStacks = Value(player, SINGLE_MINDED, 3))
                SingleMinded(player, target, maxStacks);
            if (crit)
            {
                if (int32 const v = Value(player, OPEN_WOUNDS, 5))
                    if (BleedingFrom(target, player))
                        player->CastCustomSpell(player, OPEN_WOUNDS_BUFF, &v, nullptr, nullptr, true);
                if (int32 const v = Value(player, RED_MIST, 5))
                    if (roll_chance_i(v))
                        player->CastSpell(player, RED_MIST_BUFF, true);
            }
            if (ArmsStrike(procSpell))
                if (int32 const v = Value(player, FOLLOW_THROUGH, 5))
                    if (ExtraAttackReady(player) && roll_chance_i(v))
                        player->CastSpell(player, FOLLOW_THROUGH_ATTACK, true);
            // Expose Weakness (a crit) and Master Tactician (a hit): any melee attack rolls them too - the game rolls the
            // ranged ones; with the rank's chance and its buff
            if (crit)
                if (AuraEffect const* eff = HighestRank(player, EXPOSE_WEAKNESS))
                    if (roll_chance_i(eff->GetSpellInfo()->ProcChance))
                        player->CastSpell(player, eff->GetSpellInfo()->Effects[EFFECT_0].TriggerSpell, true);
            if (AuraEffect const* eff = HighestRank(player, MASTER_TACTICIAN))
                if (roll_chance_i(eff->GetSpellInfo()->ProcChance))
                    player->CastSpell(player, eff->GetSpellInfo()->Effects[EFFECT_0].TriggerSpell, true);
        }
        // Bedrock: Earth Shock taunts its target (its double threat is the buff's); every enemy that hits the shaman gets
        // an orb of the Lightning Shield
        if (!isVictim && landed && procSpell && procSpell->SpellFamilyName == SPELLFAMILY_SHAMAN &&
            (procSpell->SpellFamilyFlags[0] & FLAG_EARTH_SHOCK) && BedrockUp(player))
            player->CastSpell(target, EARTHEN_CHALLENGE, true);
        // Fel Bastion: Searing Pain taunts its target (the double threat is the stance's)
        if (!isVictim && landed && procSpell && procSpell->SpellFamilyName == SPELLFAMILY_WARLOCK && procSpell->GetFirstRankSpell() &&
            procSpell->GetFirstRankSpell()->Id == SEARING_PAIN && player->HasAura(FEL_BASTION) && target->IsAlive())
            player->CastSpell(target, FEL_CHALLENGE, true);
        uint32 const hitTaken = PROC_FLAG_TAKEN_MELEE_AUTO_ATTACK | PROC_FLAG_TAKEN_SPELL_MELEE_DMG_CLASS | PROC_FLAG_TAKEN_RANGED_AUTO_ATTACK |
            PROC_FLAG_TAKEN_SPELL_RANGED_DMG_CLASS | PROC_FLAG_TAKEN_SPELL_NONE_DMG_CLASS_NEG | PROC_FLAG_TAKEN_SPELL_MAGIC_DMG_CLASS_NEG;
        if (isVictim && landed && (procFlag & hitTaken) && BedrockUp(player))
            BedrockOrb(player, target);

        // Predatory Reflexes, Counter-Strike: the melee attack they made stronger uses them up (the damage came first)
        if (!isVictim && (procFlag & meleeDone))
        {
            player->RemoveAurasDueToSpell(PREDATORY_REFLEXES_BUFF);
            player->RemoveAurasDueToSpell(COUNTER_STRIKE);
        }

        // the tree pass (2026-11-28): after a dodge - out of a telegraph, through a Tumble or the game's own, a swing or a
        // spell - the casters' talents make the next spell faster (Poised); after a dodge, a block or a parry - with the
        // guard or the game's own - the melee ones make the next melee attack harder (Counter-Strike)
        if (isVictim)
        {
            bool const dodgedAny = procExtra & PROC_EX_DODGE;
            bool const guardedAny = procExtra & (PROC_EX_BLOCK | PROC_EX_FULL_BLOCK | PROC_EX_PARRY);
            if (dodgedAny)
                if (int32 const pct = BestMarked(player, MARK_POISED))
                    player->CastCustomSpell(player, POISED, &pct, nullptr, nullptr, true);
            if (dodgedAny || guardedAny)
                if (int32 const pct = BestMarked(player, MARK_COUNTER))
                    player->CastCustomSpell(player, COUNTER_STRIKE, &pct, nullptr, nullptr, true);
        }

        if (isVictim && (procFlag & meleeTaken))
        {
            bool const bladeWall = BladeWallUp(player);
            bool const blocked = procExtra & (PROC_EX_BLOCK | PROC_EX_FULL_BLOCK);
            bool const parried = procExtra & PROC_EX_PARRY;
            bool const dodged = procExtra & PROC_EX_DODGE;
            int32 const reflexes = Value(player, PREDATORY_REFLEXES, 3);
            if (dodged)
            {
                // Light Feet: less damage for a few seconds; Evasive Guard: energy
                if (int32 const v = Value(player, LIGHT_FEET, 3))
                {
                    int32 const less = -v;
                    player->CastCustomSpell(player, LIGHT_FEET_BUFF, &less, nullptr, nullptr, true);
                }
                if (player->HasAura(EVASIVE_GUARD))
                    player->CastCustomSpell(player, EVASIVE_GUARD_ENERGY, &EVASIVE_GUARD_ENERGY_PER_DODGE, nullptr, nullptr, true);
            }
            if (reflexes && (dodged || parried))
                player->CastCustomSpell(player, PREDATORY_REFLEXES_BUFF, &reflexes, nullptr, nullptr, true);
            // Counterattack: an Adventurer's parry lights it as a hunter's does (the game: hunters only), and with
            // Predatory Reflexes a dodge too
            if ((parried && NikoCraftClassless::Is(player) && !player->IsClass(CLASS_HUNTER, CLASS_CONTEXT_ABILITY_REACTIVE)) ||
                (dodged && reflexes))
            {
                player->ModifyAuraState(AURA_STATE_HUNTER_PARRY, true);
                player->StartReactiveTimer(REACTIVE_HUNTER_PARRY);
            }
            if (blocked || (parried && bladeWall))
                if (int32 const v = Value(player, COUNTERWEIGHT, 5))
                    player->CastCustomSpell(player, COUNTERWEIGHT_BUFF, &v, nullptr, nullptr, true);
            // Sanctified Bulwark: a block heals 1% of the maximum health a rank
            if (blocked)
                if (int32 const v = Value(player, SANCTIFIED_BULWARK, 5))
                {
                    int32 const heal = std::max<int32>(1, int32(uint64(player->GetMaxHealth()) * v / 100));
                    player->CastCustomSpell(player, SANCTIFIED_BULWARK_HEAL, &heal, nullptr, nullptr, true);
                }
            // Bedrock: a block restores mana
            if (blocked && BedrockUp(player))
                if (uint32 const maxMana = player->GetMaxPower(POWER_MANA))
                {
                    int32 const mana = std::max<int32>(1, int32(uint64(maxMana) * EARTHEN_RESOLVE_PCT / 100));
                    player->CastCustomSpell(player, EARTHEN_RESOLVE, &mana, nullptr, nullptr, true);
                }
            // a parry under Blade Wall can strike back with the off-hand (one extra attack every 6 sec, with the rest)
            if (parried && bladeWall && player->IsWithinMeleeRange(target) && roll_chance_i(20) && TakeExtraAttack(player))
                player->CastSpell(target, STEEL_RIPOSTE, true);
        }
    }

    void OnAuraApply(Unit* unit, Aura* aura)
    {
        if (unit && aura)
            SacredShieldApplied(aura);
        Player* player = unit ? unit->ToPlayer() : nullptr;
        if (!player || !aura)
            return;
        // Relentless Victory: a kill that would let you use Victory Rush anyway (Victorious) finishes its cooldown
        if (aura->GetId() == VICTORIOUS && player->HasAura(RELENTLESS_VICTORY) && player->HasSpellCooldown(VICTORY_RUSH))
            player->RemoveSpellCooldown(VICTORY_RUSH, true);
        TandemAuraApply(player, aura);
        // Taste for Blood: Overpower usable while its buff lasts - the window's aura state on, so the client lights it too
        if (aura->GetId() == TASTE_FOR_BLOOD_BUFF)
            player->ModifyAuraState(AuraStateType(OVERPOWER_AURA_STATE), true);
        if (aura->GetOwner() != unit || aura->GetSpellInfo()->Dispel != DISPEL_ENRAGE)
            return;
        if (int32 const rage = Value(player, SEETHING_BLOOD, 3))
            player->ModifyPower(POWER_RAGE, rage * 10);
    }

    void OnKill(Player* killer, bool honorable)
    {
        if (!killer || !honorable)
            return;
        if (int32 const energy = Value(killer, KILLING_MOMENTUM, 5))
            killer->CastCustomSpell(killer, KILLING_MOMENTUM_ENERGY, &energy, nullptr, nullptr, true);
        int32 const rage = Value(killer, BLOODRUSH, 5);
        if (!rage)
            return;
        killer->ModifyPower(POWER_RAGE, rage * 10);
        if (roll_chance_i(Value(killer, BLOODRUSH, 5, 1)))
        {
            killer->RemoveSpellCooldown(BLOODTHIRST, true);
            killer->RemoveSpellCooldown(WHIRLWIND, true);
        }
    }

    void OnUpdate(Player* player)
    {
        UpdateTalonedAspect(player);
        UpdateBedrock(player);
        UpdateDemonbound(player);
        // Blade Wall's own aura: the game adds what a talent teaches and skips the talent's aura when it teaches anything
        // (Player::_addTalentAurasAndSpells) - Blade Wall teaches Blade Ward and Twin Slam, so learned from the talent
        // window its aura never came and nothing of it worked: on while the talent is known, off once it isn't
        bool const talent = player->HasTalent(BLADE_WALL, player->GetActiveSpec());
        if (talent && !player->HasAura(BLADE_WALL))
            player->AddAura(BLADE_WALL, player);
        else if (!talent && player->HasAura(BLADE_WALL))
            player->RemoveAurasDueToSpell(BLADE_WALL);
        if (!talent && !BladeWallUp(player))
            return;
        uint32 want = 0;
        if (talent && player->GetShapeshiftForm() == FORM_DEFENSIVESTANCE)
        {
            Item const* main = player->GetWeaponForAttack(BASE_ATTACK, true);
            Item const* off = player->GetWeaponForAttack(OFF_ATTACK, true);
            if (main && off)
                want = (main->GetTemplate()->InventoryType == INVTYPE_2HWEAPON && off->GetTemplate()->InventoryType == INVTYPE_2HWEAPON) ?
                    BLADE_WALL_GREAT : BLADE_WALL_ONE;
        }
        for (uint32 buff : { BLADE_WALL_ONE, BLADE_WALL_GREAT })
        {
            bool const on = player->HasAura(buff);
            if (buff == want && !on)
            {
                player->AddAura(buff, player);
                player->AddAura(buff + 1, player);
            }
            else if (buff != want && on)
            {
                player->RemoveAurasDueToSpell(buff);
                player->RemoveAurasDueToSpell(buff + 1);
            }
        }
    }

    void OnSpellCast(Player* player, SpellInfo const* spell, Unit* target)
    {
        if (!player || !spell)
            return;
        // Relentless Victory: Victory Rush used without a kill has a cooldown (the game's has none) - one that makes the
        // kill doesn't: the kill finishes it. Its hit is done by now (an instant melee spell)
        if (spell->Id == VICTORY_RUSH && !player->GetCommandStatus(CHEAT_COOLDOWN))
            if (int32 const seconds = Value(player, RELENTLESS_VICTORY, 1))
                if (!target || target->IsAlive() || !player->isHonorOrXPTarget(target))
                {
                    uint32 const ms = uint32(seconds) * IN_MILLISECONDS;
                    player->AddSpellCooldown(VICTORY_RUSH, 0, ms);
                    WorldPacket data;
                    player->BuildCooldownPacket(data, SPELL_COOLDOWN_FLAG_NONE, VICTORY_RUSH, ms);
                    player->SendDirectMessage(&data);
                }
        if (spell->Id == BLADE_WARD && player->HasAura(BLADE_WALL_GREAT))
            player->CastSpell(player, GREATSWORD_GUARD, true);
        // Overpower used: its window closes (one Overpower a dodge, as the combo point it took was), and Taste for Blood's
        // buff with it
        if (spell->Id == OVERPOWER)
        {
            player->ClearReactive(REACTIVE_OVERPOWER);    // the timer and the aura state (Unit.cpp)
            player->RemoveAurasDueToSpell(TASTE_FOR_BLOOD_BUFF);
            if (player->HasAuraState(AuraStateType(OVERPOWER_AURA_STATE)))
                player->ModifyAuraState(AuraStateType(OVERPOWER_AURA_STATE), false);
        }
        // the tree pass: Poised speeds one spell with a cast time - this one used it up; Feint is a timed dodge
        if (spell->CastTimeEntry && spell->CastTimeEntry->CastTime > 0 && spell->Id != POISED)
            player->RemoveAurasDueToSpell(POISED);
        if (spell->GetFirstRankSpell() && spell->GetFirstRankSpell()->Id == FEINT)
            NikoCraftTelegraph::Feinted(player);
        // Borrowed Time (the tandem): after Sacred Shield or Holy Shield too
        if (spell->Id == SACRED_SHIELD || (spell->GetFirstRankSpell() && spell->GetFirstRankSpell()->Id == HOLY_SHIELD_1))
            if (uint8 const r = RankOf(player, BORROWED_TIME))
                player->CastSpell(player, BORROWED_TIME_BUFF[r - 1], true);
        if (Warrior(spell) && (spell->SpellFamilyFlags[0] & (FLAG_CHARGE | FLAG_INTERCEPT)) && player->HasAura(WARBRINGER))
            player->RemoveMovementImpairingAuras(true);
    }

    bool BedrockUp(Unit const* unit)
    {
        return unit && unit->HasAura(BEDROCK);
    }

    bool BedrockGear(Item const* mainHand, Item const* offHand)
    {
        if (!mainHand || !offHand)
            return false;
        ItemTemplate const* shield = offHand->GetTemplate();
        if (shield->Class != ITEM_CLASS_ARMOR || shield->SubClass != ITEM_SUBCLASS_ARMOR_SHIELD)
            return false;
        SpellItemEnchantmentEntry const* imbue = sSpellItemEnchantmentStore.LookupEntry(mainHand->GetEnchantmentId(TEMP_ENCHANTMENT_SLOT));
        if (!imbue)
            return false;
        for (uint8 k = 0; k < MAX_SPELL_ITEM_ENCHANTMENT_EFFECTS; ++k)
            if (imbue->type[k] == ITEM_ENCHANTMENT_TYPE_TOTEM)    // Rockbiter Weapon's
                return true;
        return false;
    }

    int32 BedrockThreat(Unit const* /*unit*/)
    {
        // (Spirit Weapons lowered threat, made up for here; since the tree pass it doesn't - 36591 carries its guard bar
        // and counter-strike now)
        return int32(std::lround(float(BEDROCK_THREAT_FACTOR) * 100.f)) - 100;
    }

    bool OrbReady(Unit const* victim, Unit const* attacker)
    {
        uint64 const now = uint64(GameTime::GetGameTimeMS().count());
        std::lock_guard lock(s_lock);
        auto const v = s_orbStruck.find(victim->GetGUID());
        if (v == s_orbStruck.end())
            return true;
        auto const a = v->second.find(attacker->GetGUID());
        return a == v->second.end() || now - a->second >= ORB_COOLDOWN_MS;
    }

    bool OnTotemSummon(Totem* totem)
    {
        Unit* ownerUnit = totem ? totem->GetOwner() : nullptr;
        Player* owner = ownerUnit ? ownerUnit->ToPlayer() : nullptr;
        // the player's own totem (a bot's totems have the bot's master as their owner)
        if (!owner || totem->GetCreatorGUID() != owner->GetGUID() || !BedrockUp(owner))
            return false;
        SpellInfo const* created = sSpellMgr->GetSpellInfo(totem->GetUInt32Value(UNIT_CREATED_BY_SPELL));
        if (!created || !created->GetFirstRankSpell() || created->GetFirstRankSpell()->Id != STONECLAW_TOTEM)
            return false;
        owner->CastSpell(owner, EARTHEN_CHALLENGE_AREA, true);
        int32 const ward = int32(owner->CountPctFromMaxHealth(GRANITE_WARD_PCT));
        owner->CastCustomSpell(owner, GRANITE_WARD, &ward, nullptr, nullptr, true);
        return true;
    }

    bool IgnoresShield(Unit const* caster, SpellInfo const* spell)
    {
        if (!caster || !spell || !caster->IsPlayer() || !BladeWallUp(caster))
            return false;
        uint32 const id = spell->GetFirstRankSpell() ? spell->GetFirstRankSpell()->Id : spell->Id;
        return id == SHIELD_WALL || id == SPELL_REFLECTION || std::find(std::begin(DEVASTATE), std::end(DEVASTATE), spell->Id) != std::end(DEVASTATE);
    }

    bool ExtraAttackReady(Unit const* unit)
    {
        if (!unit || !unit->IsPlayer())
            return true;
        uint64 const now = uint64(GameTime::GetGameTimeMS().count());
        std::lock_guard lock(s_lock);
        auto const it = s_lastExtraAttack.find(unit->GetGUID());
        return it == s_lastExtraAttack.end() || now - it->second >= EXTRA_ATTACK_COOLDOWN_MS;
    }

    bool TakeExtraAttack(Unit const* unit)
    {
        if (!unit || !unit->IsPlayer())
            return true;
        uint64 const now = uint64(GameTime::GetGameTimeMS().count());
        std::lock_guard lock(s_lock);
        auto [it, fresh] = s_lastExtraAttack.emplace(unit->GetGUID(), now);
        if (fresh)
            return true;
        if (now - it->second < EXTRA_ATTACK_COOLDOWN_MS)
            return false;
        it->second = now;
        return true;
    }

    void ModHarmfulDuration(Unit const* target, SpellInfo const* spell, int32 original, int32& duration, bool crowdControl)
    {
        if (!target || !target->IsPlayer() || duration <= 0)
            return;
        if (BleedPoisonDisease(spell))
            if (int32 const v = Value(target, SHRUG_IT_OFF, 5))
                AddPct(duration, -v);
        if (crowdControl && original > 0)
            duration = std::max(duration, original * (100 - CROWD_CONTROL_LIMIT_PCT) / 100);
    }

    uint32 RageKeptOnShift(Unit const* unit)
    {
        Player const* player = unit ? unit->ToPlayer() : nullptr;
        if (!player)
            return 0;
        // Stance Mastery (a trainer spell) and Tactical Mastery (a talent): the warrior spells with icon 139, as the
        // stance code counts them (SpellAuraEffects.cpp, HandleAuraModShapeshift)
        uint32 rage = 0;
        auto const count = [&](uint32 spellId) {
            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId);
            if (spellInfo && spellInfo->SpellFamilyName == SPELLFAMILY_WARRIOR && spellInfo->SpellIconID == 139)
                rage += const_cast<Player*>(player)->CalculateSpellDamage(player, spellInfo, 0) * 10;
        };
        for (auto const& [id, spell] : player->GetSpellMap())
            if (spell->State != PLAYERSPELL_REMOVED && spell->IsInSpec(player->GetActiveSpec()))
                count(id);
        for (auto const& [id, talent] : player->GetTalentMap())
            if (talent->State != PLAYERSPELL_REMOVED && talent->IsInSpec(player->GetActiveSpec()))
                count(id);
        return rage;
    }

    void OnAuraRemove(Unit* unit, Aura const* aura)
    {
        Player* player = unit ? unit->ToPlayer() : nullptr;
        if (!player || !aura)
            return;
        TandemAuraRemove(player, aura);
        // ... gone: the window closes unless a dodge's is still open
        if (aura->GetId() == TASTE_FOR_BLOOD_BUFF && !player->HasReactive(REACTIVE_OVERPOWER) &&
            player->HasAuraState(AuraStateType(OVERPOWER_AURA_STATE)))
            player->ModifyAuraState(AuraStateType(OVERPOWER_AURA_STATE), false);
    }

    void ModifyHealDone(Unit* healer, Unit* target, SpellInfo const* spell, uint32& heal)
    {
        Player const* player = healer ? healer->ToPlayer() : nullptr;
        if (!heal || !player || !target)
            return;
        // Twin Lights: Holy Light and Flash of Light on a target with your Renew
        if (PaladinFlag(spell, FLAG_HOLY_LIGHT | FLAG_FLASH_OF_LIGHT))
            if (int32 const v = Value(player, TWIN_LIGHTS, 2))
                if (target->GetAuraEffect(SPELL_AURA_PERIODIC_HEAL, SPELLFAMILY_PRIEST, FLAG_RENEW, 0, 0, player->GetGUID()))
                    heal += uint32(uint64(heal) * v / 100);
    }

    void SacredWardAbsorbed(Unit* shielded, Unit* attacker, SpellInfo const* attackSpell, uint32 absorbed, AuraEffect const* aurEff)
    {
        if (!shielded || !attacker || attacker == shielded || !absorbed)
            return;
        if (attackSpell && attackSpell->Id == REFLECTIVE_SHIELD_DAMAGE)
            return;                             // never a reflection of a reflection
        Aura const* sacred = shielded->GetAura(SACRED_SHIELD);
        Unit* paladin = sacred ? sacred->GetCaster() : nullptr;
        uint8 const r = paladin ? RankOf(paladin, REFLECTIVE_SHIELD) : 0;
        if (!r)
            return;
        if (AuraEffect const* talent = paladin->GetAuraEffect(REFLECTIVE_SHIELD[r - 1], EFFECT_0))
        {
            int32 const bp = CalculatePct(int32(absorbed), talent->GetAmount());
            if (bp > 0)
                shielded->CastCustomSpell(attacker, REFLECTIVE_SHIELD_DAMAGE, &bp, nullptr, nullptr, true, nullptr, aurEff);
        }
    }

    void SacredWardBroken(Unit* shielded)
    {
        Aura const* sacred = shielded ? shielded->GetAura(SACRED_SHIELD) : nullptr;
        Unit* paladin = sacred ? sacred->GetCaster() : nullptr;
        uint8 const r = paladin ? RankOf(paladin, RAPTURE) : 0;
        if (!r || !paladin->GetMaxPower(POWER_MANA))
            return;
        // once every 12 sec, as Power Word: Shield's Rapture (the same cooldown)
        if (Player* player = paladin->ToPlayer())
        {
            if (player->HasSpellCooldown(RAPTURE[r - 1]))
                return;
            player->AddSpellCooldown(RAPTURE[r - 1], 0, 12 * IN_MILLISECONDS);
        }
        float const pct = r == 1 ? 1.5f : (r == 2 ? 2.f : 2.5f);
        int32 const mana = int32(CalculatePct(float(paladin->GetMaxPower(POWER_MANA)), pct));
        if (mana > 0)
            paladin->CastCustomSpell(paladin, RAPTURE_MANA, &mana, nullptr, nullptr, true);
    }

    void ShieldAbsorbedOn(Unit* shielded, uint32 absorbed)
    {
        uint8 const r = shielded && absorbed ? RankOf(shielded, SPIRITUAL_ATTUNEMENT) : 0;
        if (!r)
            return;
        if (AuraEffect const* eff = shielded->GetAuraEffect(SPIRITUAL_ATTUNEMENT[r - 1], EFFECT_0))
        {
            int32 const mana = int32(CalculatePct(absorbed, eff->GetAmount()));
            if (mana > 0)
                shielded->CastCustomSpell(shielded, SPIRITUAL_ATTUNEMENT_MANA, &mana, nullptr, nullptr, true);
        }
    }

    void OnLogout(Player* player)
    {
        if (!player)
            return;
        std::lock_guard lock(s_lock);
        s_lastTarget.erase(player->GetGUID());
        s_lastExtraAttack.erase(player->GetGUID());
        s_orbStruck.erase(player->GetGUID());
        s_voidWardenNext.erase(player->GetGUID());
        s_voidTauntNext.erase(player->GetGUID());
        s_voidPackNext.erase(player->GetGUID());
    }
}
