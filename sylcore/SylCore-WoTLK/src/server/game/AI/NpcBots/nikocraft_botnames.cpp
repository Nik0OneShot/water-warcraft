/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 * See nikocraft_botnames.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_botnames.h"
#include "CharacterCache.h"
#include "Config.h"
#include "CreatureData.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Random.h"
#include "botcommon.h"
#include "botdatamgr.h"
#include <algorithm>
#include <cctype>
#include <mutex>
#include <unordered_set>

namespace
{
    struct Syllables
    {
        std::vector<char const*> first;
        std::vector<char const*> last;
    };

    struct RaceNames
    {
        Syllables male;
        Syllables female;
    };

    // ---------------------------------------------------------------------------------------
    // Name syllables per race. Every first x last combination is a candidate name.
    // ---------------------------------------------------------------------------------------
    RaceNames const HUMAN = {
        { { "Al", "Bran", "Ced", "Dar", "Ed", "Gar", "Hal", "Jor", "Mar", "Ren", "Ster", "Tor", "Wil", "Gav", "Ell",
            "Rod", "Ger", "Ben", "Lor", "Col", "Dun", "Fen", "Har", "Ky", "Mal", "Bry", "Cor", "Dev", "Os", "Thom" },
          { "ric", "an", "mund", "win", "ard", "ias", "en", "ton", "ley", "ius", "wyn", "ald", "el", "rick", "ford",
            "gar", "os", "ian", "ett", "ock", "mar", "ad", "ren", "dric", "lan", "son", "ner", "bert", "ric", "vin" } },
        { { "Ali", "Bri", "Cal", "Ela", "Gwen", "Is", "Jes", "Kat", "Lia", "Mar", "Nel", "Ro", "Sa", "Tes", "Vi",
            "Wyn", "Ann", "Ev", "Mel", "Rhi", "Cla", "Dor", "Fio", "Hel", "Lu", "Ade", "Edi", "Mir", "Ros", "Syl" },
          { "a", "ia", "elle", "ine", "wyn", "beth", "ra", "na", "ssa", "lyn", "ora", "ica", "ette", "issa", "anne",
            "enna", "ise", "ana", "ria", "ly", "eth", "ie", "ola", "essa", "yn", "ara", "inda", "ena", "ita", "ey" } },
    };
    RaceNames const DWARF = {
        { { "Bal", "Bram", "Dar", "Dur", "Grim", "Hur", "Kor", "Mag", "Mur", "Thor", "Brom", "Dun", "Gim", "Har", "Kel",
            "Mor", "Rur", "Thar", "Ul", "Bel", "Fal", "Gar", "Mund", "Roth", "Tor", "Bof", "Dol", "Fun", "Gor", "Rag" },
          { "in", "ek", "grim", "dan", "rak", "gar", "mir", "ok", "dur", "nar", "rum", "li", "thor", "gin", "brand",
            "rik", "ak", "und", "bold", "ri", "dek", "gal", "mek", "nus", "tak", "bur", "ram", "dor", "ik", "aldur" } },
        { { "Bel", "Dag", "Ed", "Gret", "Hil", "Ing", "Kat", "Mag", "Ris", "Tor", "Bry", "Dis", "Fri", "Gun", "Hel",
            "Ast", "Bor", "Dar", "Gwyn", "Jor", "Mod", "Ran", "Sig", "Thy", "Yr" },
          { "da", "ga", "hild", "na", "la", "ra", "gret", "wyn", "dis", "ka", "li", "mira", "dra", "va", "ny",
            "ri", "dra", "nni", "rid", "gun", "ja", "lin", "sa", "tha", "ella" } },
    };
    RaceNames const NIGHTELF = {
        { { "Ael", "Cal", "Dar", "Elen", "Fan", "Ili", "Kel", "Lor", "Mal", "Nar", "Rel", "Shan", "Tal", "Ty", "Val",
            "Ara", "Ath", "Ery", "Ith", "Jar", "Sil", "Thal", "Ur", "Ven", "Zen", "Bel", "Fal", "Gal", "Ny", "Or" },
          { "andor", "anis", "dris", "el", "ion", "iros", "or", "oran", "thas", "ien", "vyn", "ar", "ian", "ris", "ael",
            "adar", "os", "endil", "aron", "ius", "as", "ir", "eth", "al", "orin", "ador", "anar", "elas", "is", "ynn" } },
        { { "Ala", "Bel", "Cyn", "Del", "Ely", "Fan", "Ila", "Ly", "Mae", "Nai", "Sha", "Tal", "Tyr", "Vel", "Ys",
            "Ari", "Ere", "Isi", "Ke", "Lu", "Mi", "Na", "Sae", "Thy", "Ze", "Ani", "Elu", "Ira", "Myr", "Syl" },
          { "ara", "andra", "ia", "iel", "ira", "ys", "ana", "essa", "nara", "wyn", "enne", "ella", "ine", "ora", "anthe",
            "ise", "ari", "elle", "yn", "anna", "iss", "ae", "ra", "ali", "ena", "ithe", "ria", "lia", "eth", "dra" } },
    };
    RaceNames const GNOME = {
        { { "Bin", "Fiz", "Gim", "Mek", "Nob", "Pip", "Spark", "Tink", "Wiz", "Fen", "Gel", "Jin", "Kli", "Nim", "Ozz",
            "Bob", "Cog", "Dab", "Fid", "Gub", "Kaz", "Mil", "Nix", "Rig", "Tob" },
          { "kle", "zle", "wick", "bolt", "cog", "ble", "nik", "wiz", "gear", "gin", "fuse", "bub", "dle", "ton", "spin",
            "ket", "bit", "per", "ster", "nut", "kin", "dox", "wit", "zap", "mo" } },
        { { "Bel", "Fiz", "Gin", "Kel", "Lin", "Mil", "Nix", "Pip", "Tib", "Wen", "Zin", "Bri", "Dib", "Jil", "Rix",
            "Cat", "Dot", "Fen", "Mae", "Nel", "Pix", "Sas", "Tess", "Wiz", "Zee" },
          { "zy", "la", "bit", "ny", "kle", "wick", "sy", "ble", "ka", "dle", "li", "pop", "zie", "ette", "na",
            "sprock", "bell", "bee", "tsy", "ra", "spin", "ie", "nie", "dy", "fizz" } },
    };
    RaceNames const DRAENEI = {
        { { "Ar", "Bor", "Ehn", "Ik", "Kor", "Mal", "Nob", "Oz", "Rak", "Tor", "Vel", "Zor", "Dor", "Has", "Jul",
            "Ah", "Bet", "Ehm", "Gar", "Hum", "Lur", "Mor", "Nah", "Pel", "Tah" },
          { "aan", "aal", "uun", "oon", "aar", "ek", "ius", "ohr", "enn", "aru", "ell", "kor", "iin", "os", "adan",
            "amon", "ehk", "ir", "odar", "uus", "el", "ahk", "ohn", "aris", "un" } },
        { { "Ah", "Bel", "Dei", "Ish", "Kae", "Mii", "Nor", "Sae", "Tae", "Yra", "Lah", "Ena", "Fia", "Oma", "Vee",
            "Aza", "Ele", "Iri", "Jae", "Kys", "Lae", "Muu", "Nai", "Sei", "Zah" },
          { "ara", "iah", "ela", "ina", "ree", "aa", "ia", "aal", "ella", "ira", "ana", "yna", "ee", "ora", "ui",
            "iel", "aya", "ena", "ri", "osa", "ali", "eth", "ima", "ra", "sha" } },
    };
    RaceNames const ORC = {
        { { "Bro", "Dur", "Gor", "Grom", "Krag", "Mok", "Nar", "Rok", "Thar", "Zug", "Drak", "Gar", "Kar", "Lok", "Muk",
            "Ruk", "Sar", "Tor", "Urk", "Vol", "Zar", "Grul", "Dag", "Har", "Kro", "Bor", "Gash", "Jor", "Nag", "Ogr" },
          { "gar", "nak", "gash", "rok", "thar", "tak", "zug", "grim", "mash", "dan", "gor", "kar", "ruk", "ash", "osh",
            "nar", "dak", "tog", "uk", "gul", "rag", "ok", "mok", "kal", "um", "gol", "rash", "dush", "ka", "mar" } },
        { { "Aga", "Bre", "Dra", "Gar", "Kra", "Mag", "Nok", "Oka", "Ru", "Sha", "Tha", "Ur", "Zhe", "Gro", "Lo",
            "Aru", "Dar", "Gri", "Kel", "Mor", "Nar", "Rha", "Sel", "Ul", "Zo" },
          { "ka", "sha", "tha", "gra", "ra", "ga", "na", "za", "ya", "kra", "ma", "rka", "ssa", "ta", "la",
            "gash", "ruk", "nka", "dra", "sha", "gi", "mi", "ki", "rsha", "zza" } },
    };
    RaceNames const UNDEAD = {
        { { "Ab", "Bel", "Cor", "Dav", "Ed", "Gar", "Hal", "Jas", "Lor", "Mor", "Ner", "Rot", "Sal", "Ver", "Wil",
            "Cad", "Fen", "Gil", "Mal", "Ral", "Ash", "Crow", "Dre", "Grav", "Mord", "Pall", "Sev", "Thor", "Vex", "Wrath" },
          { "dred", "gore", "ian", "mund", "ius", "rick", "ston", "vyn", "iel", "rot", "as", "ard", "win", "ias", "ric",
            "ley", "ward", "eth", "nus", "an", "ock", "ane", "en", "us", "or", "ley", "ith", "ius", "at", "on" } },
        { { "Ade", "Bel", "Cor", "Del", "Ela", "Hes", "Isa", "Lil", "Mor", "Ra", "Sel", "Ve", "Wil", "Dar", "Gwen",
            "Ash", "Cy", "Ev", "Li", "Mae", "Nyx", "Ro", "Sa", "Tess", "Vy" },
          { "ith", "ia", "ora", "wyn", "ena", "ise", "la", "a", "essa", "ine", "ys", "beth", "lia", "ra", "elle",
            "ra", "dre", "lyn", "via", "na", "sa", "ra", "ette", "ly", "ra" } },
    };
    RaceNames const TAUREN = {
        { { "Ahm", "Bai", "Dar", "Hak", "Kur", "Mah", "Nah", "Ohm", "Tah", "Ul", "Bra", "Gra", "Hul", "Mak", "Tol",
            "Ako", "Bru", "Gam", "Hon", "Kam", "Mol", "Nom", "Ota", "Tak", "Wak" },
          { "o", "ak", "en", "ahn", "ohk", "uk", "ar", "ahm", "oo", "an", "ek", "ul", "aru", "ehn", "ohn",
            "aka", "ihn", "ota", "um", "an", "ahk", "ehu", "oth", "uun", "ow" } },
        { { "Ahy", "Ena", "Ha", "Ina", "Kai", "Mai", "Nai", "Ta", "Una", "Ya", "Ma", "Ke", "So", "Wi", "Ae",
            "Ala", "Chi", "Elu", "Hiw", "Kim", "Lan", "Mag", "Oni", "Sha", "Wen" },
          { "na", "hu", "la", "mi", "ni", "ra", "sa", "wa", "ya", "ka", "ta", "ma", "ki", "ha", "nu",
            "ona", "ana", "ewa", "ila", "hka", "ya", "ota", "una", "eha", "ri" } },
    };
    RaceNames const TROLL = {
        { { "Ba", "Ja", "Ka", "Mo", "Ra", "Sen", "Vol", "Za", "Zul", "Bwon", "Gal", "Hak", "Jin", "Rok", "Tal",
            "Do", "Ga", "Jo", "Ko", "Ma", "Ne", "Ro", "Te", "Vu", "Zi" },
          { "jin", "zal", "kar", "rok", "tal", "nu", "ji", "zu", "tu", "ka", "lo", "ruk", "san", "jo", "ma",
            "kaz", "zak", "rah", "jun", "tok", "nak", "bo", "dar", "zem", "gu" } },
        { { "Ja", "Ka", "La", "Ma", "Na", "Ra", "Sha", "Ta", "Ya", "Ze", "Ji", "Mi", "Vi", "Zo", "Hi",
            "Ama", "Dei", "Ira", "Kae", "Lu", "Mae", "Ore", "Sei", "Vae", "Zul" },
          { "ni", "ka", "la", "ra", "sa", "ja", "na", "ya", "zi", "ma", "ri", "ta", "wa", "lu", "ki",
            "jala", "nia", "zara", "sha", "ji", "ira", "rah", "zi", "ana", "wa" } },
    };
    RaceNames const BLOODELF = {
        { { "Ael", "Bel", "Cal", "Dar", "Fal", "Kael", "Lor", "Mal", "Quel", "Sal", "Tor", "Vel", "Ath", "Hal", "Ren",
            "Ron", "Sil", "Thal", "Vyr", "Zan", "Ar", "Dath", "Ely", "Gal", "Ith", "Lir", "Nor", "Rom", "Sor", "Vae" },
          { "thas", "anar", "ael", "ion", "oran", "dor", "arin", "eth", "ius", "anis", "as", "endar", "ar", "ian", "os",
            "iel", "ador", "an", "ith", "aron", "ennis", "orin", "ayel", "ellas", "is", "ondar", "ael", "irion", "enor", "ath" } },
        { { "Ael", "Bel", "Cyl", "Dae", "Ely", "Ili", "Lae", "Lia", "Mae", "Nae", "Sae", "Sya", "Tae", "Vae", "Zae",
            "Ala", "Ara", "Iri", "Lis", "Vel", "Ama", "Cae", "Eri", "Kae", "Lor", "Mel", "Nym", "Ori", "Rae", "Syl" },
          { "ara", "eth", "ira", "ia", "anna", "elle", "ys", "ena", "ssa", "yra", "iel", "ine", "ae", "ora", "enn",
            "ari", "ise", "ana", "yn", "ithe", "ria", "lyn", "esa", "issa", "andra", "ella", "ani", "eth", "ya", "is" } },
    };

    // Player-style handles, any race
    std::vector<char const*> const HANDLE_FIRST = {
        "Shadow", "Storm", "Frost", "Blood", "Moon", "Sun", "Night", "Iron", "Grim", "Dark", "Wild", "Bright",
        "Thunder", "Fire", "Stone", "Steel", "Silver", "Dawn", "Dusk", "Ash", "Ember", "Star", "Rune", "Mist",
        "Wolf", "Raven", "Hawk", "Bear", "Doom", "Soul", "Gale", "Holy", "Void", "Sky", "Oak", "Thorn", "Rage" };
    std::vector<char const*> const HANDLE_LAST = {
        "blade", "fang", "heart", "walker", "strike", "fury", "song", "shield", "bane", "weaver", "claw", "hunter",
        "mane", "born", "fist", "hammer", "arrow", "wind", "flame", "cloak", "fall", "shade", "spark", "wing",
        "thorn", "gaze", "ward", "root", "howl", "brew", "light", "whisper", "rider", "caller", "mender" };

    // ---------------------------------------------------------------------------------------
    // Guilds
    // ---------------------------------------------------------------------------------------
    std::vector<char const*> const GUILDS_ALLIANCE = {
        "Stormwind Vanguard", "Lions of Lordaeron", "Ironforge Irregulars", "Dawnbreakers", "Knights of Elwynn",
        "Moonglade Wardens", "Wildhammer Riders", "Westfall Militia", "Order of the Gilded Rose", "Silver Lions",
        "Bronzebeard Brigade", "Darnassian Sentinels", "Exodar Vindicators", "Gnomish Engineers Union", "Redridge Rangers",
        "Shield of Lordaeron", "Sons of Anduin", "The Kul Tiran Fleet", "Lakeshire Lodge", "Light of the Exodar",
        "Duskwood Watch", "Sisters of Elune", "Teldrassil Guard", "Thandol Crossing", "Highland Kings",
        "Alliance Expedition", "The Blue Recluse", "Goldshire Inn Regulars", "Brewnall Village", "Stonetalon Pathfinders",
        "Valiance Expedition", "Explorers League", "Arathor Reborn", "Hammerfall Hunters", "Azure Watch",
        "Northshire Scholars", "The Wolfhart Pack", "Menethil Harbormasters", "Grizzled Veterans", "Ashenvale Druids",
        "Theramore Remembered", "Stoutlager Society", "Frostmane Breakers", "Kharanos Keepers", "Pride of Gilneas" };
    std::vector<char const*> const GUILDS_HORDE = {
        "Blood and Thunder", "Sons of the Storm", "Bloodhoof Runners", "Darkspear Raiders", "Sunfury Remnant",
        "Forsaken Few", "Thunder Bluff Elders", "Orgrimmar Bruisers", "Warsong Outriders", "Frostwolf Clan",
        "Shattered Hand", "Black Tooth Grin", "Sen'jin Watch", "Silvermoon Magisters", "Undercity Apothecaries",
        "Crossroads Caravan", "Dragonmaw Riders", "Burning Blade", "Mag'har Wanderers", "Echo Isles Hexers",
        "Razor Hill Raiders", "Sunreaver Accord", "Deathstalkers", "Mulgore Plainsrunners", "Tauren Brave Society",
        "Spirits of Durotar", "Iron Horde Rejects", "Grommash Hold Guard", "Bonechewers", "Bleeding Hollow",
        "Stormreavers", "Brill Town Watch", "Tranquillien Rangers", "Sentinel Hill Haters", "Kor'kron Hopefuls",
        "Earthen Ring Circle", "Hellscream Legion", "Splintertree Post", "Thrallmar Vanguard", "Hammerfall Hold",
        "Tarren Mill Trappers", "Valley of Spirits", "Desolace Nomads", "Royal Apothecary Club", "Shadowmoon Exiles" };
    std::vector<char const*> const GUILDS_ANY = {
        "Casual Friday", "Ninja Looters Inc", "Wipe Club", "Not In The Fire", "Pugs and Kisses", "Bads Gone Good",
        "Repair Bill", "Loot Council Lite", "Sleepy Raiders", "Dad Guild", "Late Night Pugs", "Murloc Militia",
        "Gank Squad", "Need Before Greed", "Afk Auto Run", "Leeroy Fan Club", "Mostly Harmless", "Critical Mass",
        "Wednesday Raiders", "Tank and Spank", "Pull More Mobs", "Free Epics Plz", "Mana Break", "Hearthstone Heroes",
        "Fishing Enthusiasts", "Lag Monsters", "Coffee Before Raids", "Myth and Legend", "Eternal Vigil", "Avalon",
        "Requiem", "Exodus", "Vanguard", "Ascension", "Nightfall", "Aftermath", "Momentum", "Renegade Squad",
        "Clockwork", "Sanctuary" };

    struct Config
    {
        bool names = true;
        bool guilds = true;
        uint32 guildChance = 65;
    } s_config;
    bool s_configLoaded = false;

    std::mutex s_lock;
    std::unordered_set<std::string> s_usedNames;
    std::vector<std::string> s_guildOrder[2];     // per team, shuffled once per session (first entries = "big" guilds)

    RaceNames const* NamesFor(uint8 race)
    {
        switch (race)
        {
            case RACE_HUMAN:    return &HUMAN;
            case RACE_DWARF:    return &DWARF;
            case RACE_NIGHTELF: return &NIGHTELF;
            case RACE_GNOME:    return &GNOME;
            case RACE_DRAENEI:  return &DRAENEI;
            case RACE_ORC:      return &ORC;
            case RACE_UNDEAD_PLAYER: return &UNDEAD;
            case RACE_TAUREN:   return &TAUREN;
            case RACE_TROLL:    return &TROLL;
            case RACE_BLOODELF: return &BLOODELF;
            default:            return nullptr;
        }
    }

    bool IsValidName(std::string const& name)
    {
        if (name.size() < 3 || name.size() > 12)
            return false;
        for (size_t i = 0; i < name.size(); ++i)
        {
            unsigned char c = static_cast<unsigned char>(name[i]);
            if (!std::isalpha(c))
                return false;
            if (i && std::isupper(c))
                return false;
            if (i >= 2 && std::tolower(name[i]) == std::tolower(name[i - 1]) && std::tolower(name[i]) == std::tolower(name[i - 2]))
                return false;
        }
        return std::isupper(static_cast<unsigned char>(name[0])) != 0;
    }

    std::string Capitalize(std::string s)
    {
        for (size_t i = 0; i < s.size(); ++i)
            s[i] = char(i ? std::tolower(static_cast<unsigned char>(s[i])) : std::toupper(static_cast<unsigned char>(s[i])));
        return s;
    }

    std::vector<char const*> const& FactionGuilds(TeamId team)
    {
        return team == TEAM_HORDE ? GUILDS_HORDE : GUILDS_ALLIANCE;
    }

    // caller holds s_lock
    std::vector<std::string> const& GuildOrderLocked(TeamId team)
    {
        std::vector<std::string>& order = s_guildOrder[team == TEAM_HORDE ? 1 : 0];
        if (order.empty())
        {
            for (char const* g : FactionGuilds(team))
                order.emplace_back(g);
            for (char const* g : GUILDS_ANY)
                order.emplace_back(g);
            Acore::Containers::RandomShuffle(order);
        }
        return order;
    }

    uint32 Hash(uint32 x)
    {
        x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
        return x;
    }

    char const* HeroClassName(uint8 botClass)
    {
        switch (botClass)
        {
            case BOT_CLASS_BM:           return "Blademaster";
            case BOT_CLASS_SPHYNX:       return "Obsidian Destroyer";
            case BOT_CLASS_ARCHMAGE:     return "Archmage";
            case BOT_CLASS_DREADLORD:    return "Dreadlord";
            case BOT_CLASS_SPELLBREAKER: return "Spellbreaker";
            case BOT_CLASS_DARK_RANGER:  return "Dark Ranger";
            case BOT_CLASS_NECROMANCER:  return "Necromancer";
            case BOT_CLASS_SEA_WITCH:    return "Sea Witch";
            case BOT_CLASS_CRYPT_LORD:   return "Crypt Lord";
            default:                     return nullptr;
        }
    }
}

namespace NikoCraftBotNames
{
    void LoadConfig()
    {
        s_config.names = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Names.Enable", true);
        s_config.guilds = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Guilds.Enable", true);
        s_config.guildChance = std::min<uint32>(sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.Guilds.Chance", 65), 100);
        s_configLoaded = true;
    }

    static void EnsureConfig()
    {
        if (!s_configLoaded)
            LoadConfig();
    }

    bool NamesEnabled() { EnsureConfig(); return s_config.names; }
    bool GuildsEnabled() { EnsureConfig(); return s_config.guilds; }

    TeamId TeamForRace(uint8 race)
    {
        if (race && race < MAX_RACES)
        {
            uint32 mask = 1u << (race - 1);
            if (mask & RACEMASK_ALLIANCE)
                return TEAM_ALLIANCE;
            if (mask & (RACEMASK_HORDE))
                return TEAM_HORDE;
        }
        return TEAM_NEUTRAL;
    }

    void ReserveName(std::string const& name)
    {
        std::lock_guard<std::mutex> guard(s_lock);
        s_usedNames.insert(name);
    }

    std::string GenerateName(uint8 race, uint8 gender)
    {
        RaceNames const* names = NamesFor(race);
        if (!names)
            return {};
        Syllables const& syl = gender ? names->female : names->male;

        std::lock_guard<std::mutex> guard(s_lock);
        for (uint32 attempt = 0; attempt < 200; ++attempt)
        {
            std::string name;
            if (urand(0, 99) < 12)
                name = Capitalize(std::string(Acore::Containers::SelectRandomContainerElement(HANDLE_FIRST)) + Acore::Containers::SelectRandomContainerElement(HANDLE_LAST));
            else
                name = Capitalize(std::string(Acore::Containers::SelectRandomContainerElement(syl.first)) + Acore::Containers::SelectRandomContainerElement(syl.last));

            if (!IsValidName(name) || s_usedNames.contains(name))
                continue;
            if (!sCharacterCache->GetCharacterGuidByName(name).IsEmpty())
                continue;

            s_usedNames.insert(name);
            return name;
        }
        return {};
    }

    std::string PickGuild(uint8 race)
    {
        TeamId team = TeamForRace(race);
        if (!GuildsEnabled() || team == TEAM_NEUTRAL || urand(1, 100) > s_config.guildChance)
            return {};

        std::lock_guard<std::mutex> guard(s_lock);
        std::vector<std::string> const& order = GuildOrderLocked(team);
        // earlier guilds in this session's order are bigger: weight 1 / (1 + 0.25 * index)
        double total = 0.0;
        for (size_t i = 0; i < order.size(); ++i)
            total += 1.0 / (1.0 + 0.25 * double(i));
        double roll = rand_norm() * total;
        for (size_t i = 0; i < order.size(); ++i)
        {
            roll -= 1.0 / (1.0 + 0.25 * double(i));
            if (roll <= 0.0)
                return order[i];
        }
        return order.back();
    }

    std::string GuildForEntry(uint32 entry, uint8 race)
    {
        TeamId team = TeamForRace(race);
        if (!GuildsEnabled() || team == TEAM_NEUTRAL)
            return {};
        uint32 h = Hash(entry * 2654435761u);
        if (h % 100 >= s_config.guildChance)
            return {};
        // stable choice independent of this session's shuffle
        std::vector<char const*> const& faction = FactionGuilds(team);
        uint32 index = (h >> 8) % uint32(faction.size() + GUILDS_ANY.size());
        return index < faction.size() ? faction[index] : GUILDS_ANY[index - faction.size()];
    }

    std::vector<std::string> GuildList(TeamId team)
    {
        std::vector<std::string> list;
        for (char const* g : FactionGuilds(team))
            list.emplace_back(g);
        for (char const* g : GUILDS_ANY)
            list.emplace_back(g);
        return list;
    }

    void ApplyToBotTemplates()
    {
        uint32 guilded = 0, heroes = 0, guildless = 0;
        CreatureTemplateContainer const* templates = sObjectMgr->GetCreatureTemplates();
        for (auto const& [entry, ctemplate] : *templates)
        {
            if (!ctemplate.IsNPCBot() || entry >= BOT_ENTRY_CREATE_BEGIN)
                continue;
            NpcBotExtras const* extras = BotDataMgr::SelectNpcBotExtras(entry);
            if (!extras || extras->bclass == BOT_CLASS_NONE)
                continue;

            CreatureTemplate& mutableTemplate = const_cast<CreatureTemplate&>(ctemplate);
            if (char const* heroName = HeroClassName(extras->bclass))
            {
                mutableTemplate.SubName = heroName;
                ++heroes;
            }
            else
            {
                mutableTemplate.SubName = GuildForEntry(entry, extras->race);
                ++(mutableTemplate.SubName.empty() ? guildless : guilded);
            }
            mutableTemplate.InitializeQueryData();
        }
        LOG_INFO("server.loading", ">> NikoCraft bot identities: {} persistent bots with guild tags, {} guildless, {} hero classes (names: {}, guilds: {})",
            guilded, guildless, heroes, NamesEnabled() ? "generated" : "off", GuildsEnabled() ? "on" : "off");
    }
}
