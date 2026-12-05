--[[
    NikoCraft chatter: data (zones, dungeons, vocabulary, message templates).
    The engine (chatter_engine.lua) fills {slots} in the templates, so every template can
    produce many different messages. Add your own lines anywhere; `.reload eluna` applies them.

    Slots: {zone} {zone2} {city} {dungeon} {dshort} {raid} {rshort} {size} {class} {cshort}
           {class2} {spec} {role} {role2} {roles} {roles2} {prof} {mob} {mat} {mat2} {boe} {price} {stack} {n}
           {level} {level2} {guild} {herb} {gs} {days} {time} {player}
]]

NikoChatter = NikoChatter or {}
local D = {}
NikoChatter.Data = D

-- zoneId = { name, minLevel, maxLevel, side } side: A, H or C (contested)
D.Zones = {
    [12] = { "Elwynn Forest", 1, 10, "A" },      [1] = { "Dun Morogh", 1, 10, "A" },
    [141] = { "Teldrassil", 1, 10, "A" },        [3524] = { "Azuremyst Isle", 1, 10, "A" },
    [85] = { "Tirisfal Glades", 1, 10, "H" },    [14] = { "Durotar", 1, 10, "H" },
    [215] = { "Mulgore", 1, 10, "H" },           [3430] = { "Eversong Woods", 1, 10, "H" },
    [40] = { "Westfall", 10, 20, "A" },          [38] = { "Loch Modan", 10, 20, "A" },
    [148] = { "Darkshore", 10, 20, "A" },        [3525] = { "Bloodmyst Isle", 10, 20, "A" },
    [130] = { "Silverpine Forest", 10, 20, "H" }, [17] = { "The Barrens", 10, 25, "H" },
    [3433] = { "Ghostlands", 10, 20, "H" },      [44] = { "Redridge Mountains", 15, 25, "A" },
    [406] = { "Stonetalon Mountains", 15, 27, "C" }, [10] = { "Duskwood", 18, 30, "A" },
    [331] = { "Ashenvale", 18, 30, "C" },        [11] = { "Wetlands", 20, 30, "A" },
    [267] = { "Hillsbrad Foothills", 20, 30, "C" }, [400] = { "Thousand Needles", 25, 35, "C" },
    [36] = { "Alterac Mountains", 30, 40, "C" }, [45] = { "Arathi Highlands", 30, 40, "C" },
    [405] = { "Desolace", 30, 40, "C" },         [33] = { "Stranglethorn Vale", 30, 45, "C" },
    [15] = { "Dustwallow Marsh", 35, 45, "C" },  [3] = { "Badlands", 35, 45, "C" },
    [8] = { "Swamp of Sorrows", 35, 45, "C" },   [357] = { "Feralas", 40, 50, "C" },
    [47] = { "The Hinterlands", 40, 50, "C" },   [440] = { "Tanaris", 40, 50, "C" },
    [51] = { "Searing Gorge", 43, 50, "C" },     [16] = { "Azshara", 45, 55, "C" },
    [4] = { "Blasted Lands", 45, 55, "C" },      [361] = { "Felwood", 48, 55, "C" },
    [490] = { "Un'Goro Crater", 48, 55, "C" },   [46] = { "Burning Steppes", 50, 58, "C" },
    [28] = { "Western Plaguelands", 51, 58, "C" }, [139] = { "Eastern Plaguelands", 53, 60, "C" },
    [618] = { "Winterspring", 55, 60, "C" },     [1377] = { "Silithus", 55, 60, "C" },
    [3483] = { "Hellfire Peninsula", 58, 63, "C" }, [3521] = { "Zangarmarsh", 60, 64, "C" },
    [3519] = { "Terokkar Forest", 62, 65, "C" }, [3518] = { "Nagrand", 64, 67, "C" },
    [3522] = { "Blade's Edge Mountains", 65, 68, "C" }, [3523] = { "Netherstorm", 67, 70, "C" },
    [3520] = { "Shadowmoon Valley", 67, 70, "C" }, [3537] = { "Borean Tundra", 68, 72, "C" },
    [495] = { "Howling Fjord", 68, 72, "C" },    [65] = { "Dragonblight", 71, 75, "C" },
    [394] = { "Grizzly Hills", 73, 75, "C" },    [66] = { "Zul'Drak", 74, 77, "C" },
    [3711] = { "Sholazar Basin", 76, 78, "C" },  [2817] = { "Crystalsong Forest", 77, 80, "C" },
    [67] = { "The Storm Peaks", 77, 80, "C" },   [210] = { "Icecrown", 77, 80, "C" },
    [4197] = { "Wintergrasp", 80, 80, "C" },
}

-- zoneId = city name (Trade and GuildRecruitment chatter only happens in these)
D.Cities = {
    [1519] = "Stormwind", [1537] = "Ironforge", [1657] = "Darnassus", [3557] = "the Exodar",
    [1637] = "Orgrimmar", [1638] = "Thunder Bluff", [1497] = "Undercity", [3487] = "Silvermoon",
    [3703] = "Shattrath", [4395] = "Dalaran",
}
D.CityNames = {
    A = { "Stormwind", "Ironforge", "Darnassus", "the Exodar" },
    H = { "Orgrimmar", "Thunder Bluff", "Undercity", "Silvermoon" },
    N = { "Shattrath", "Dalaran", "Booty Bay", "Gadgetzan", "Everlook", "Ratchet" },
}

-- { name, { abbreviations }, minLevel, maxLevel, side (optional) }
D.Dungeons = {
    { "Ragefire Chasm", { "RFC" }, 13, 18, "H" },
    { "Wailing Caverns", { "WC" }, 15, 25 },
    { "the Deadmines", { "DM", "VC", "Deadmines" }, 17, 26, "A" },
    { "Shadowfang Keep", { "SFK" }, 18, 26 },
    { "Blackfathom Deeps", { "BFD" }, 20, 30 },
    { "the Stockade", { "Stocks", "Stockades" }, 22, 30, "A" },
    { "Gnomeregan", { "Gnomer", "Gnomeregan" }, 24, 34 },
    { "Razorfen Kraul", { "RFK" }, 25, 35 },
    { "SM Graveyard", { "SM GY", "GY" }, 26, 36 },
    { "SM Library", { "SM Lib", "Lib" }, 29, 39 },
    { "SM Armory", { "SM Arm", "Armory" }, 32, 42 },
    { "SM Cathedral", { "SM Cath", "Cath" }, 35, 45 },
    { "Razorfen Downs", { "RFD" }, 35, 43 },
    { "Uldaman", { "Ulda", "Uld" }, 37, 45 },
    { "Zul'Farrak", { "ZF" }, 43, 50 },
    { "Maraudon", { "Mara" }, 45, 52 },
    { "the Sunken Temple", { "ST", "Sunken Temple" }, 50, 56 },
    { "Blackrock Depths", { "BRD" }, 52, 60 },
    { "Lower Blackrock Spire", { "LBRS" }, 55, 60 },
    { "Upper Blackrock Spire", { "UBRS" }, 58, 60 },
    { "Dire Maul", { "DM East", "DM West", "DM North", "Dire Maul" }, 55, 60 },
    { "Scholomance", { "Scholo", "Scholomance" }, 58, 60 },
    { "Stratholme", { "Strat", "Strat UD", "Strat Live" }, 58, 60 },
    { "Hellfire Ramparts", { "Ramps", "Ramparts" }, 59, 62 },
    { "the Blood Furnace", { "BF", "Blood Furnace" }, 61, 63 },
    { "the Slave Pens", { "SP", "Slave Pens" }, 62, 64 },
    { "the Underbog", { "UB", "Underbog" }, 63, 65 },
    { "Mana-Tombs", { "MT", "Mana Tombs" }, 64, 66 },
    { "Auchenai Crypts", { "AC", "Crypts" }, 65, 67 },
    { "Old Hillsbrad", { "OHB", "Durnholde" }, 66, 68 },
    { "Sethekk Halls", { "Sethekk" }, 67, 69 },
    { "the Steamvault", { "SV", "Steamvault" }, 68, 70 },
    { "the Mechanar", { "Mech", "Mechanar" }, 68, 70 },
    { "the Botanica", { "Bot", "Botanica" }, 69, 70 },
    { "Shadow Labyrinth", { "SLabs", "Slabs" }, 69, 70 },
    { "the Shattered Halls", { "SH", "Shattered Halls" }, 69, 70 },
    { "the Black Morass", { "BM", "Black Morass" }, 69, 70 },
    { "the Arcatraz", { "Arc", "Arcatraz" }, 69, 70 },
    { "Utgarde Keep", { "UK", "Utgarde" }, 68, 72 },
    { "the Nexus", { "Nexus" }, 69, 73 },
    { "Azjol-Nerub", { "AN", "Azjol" }, 70, 74 },
    { "Ahn'kahet", { "Ahnkahet", "OK", "Old Kingdom" }, 71, 75 },
    { "Drak'Tharon Keep", { "DTK" }, 72, 76 },
    { "the Violet Hold", { "VH", "Violet Hold" }, 73, 77 },
    { "Gundrak", { "Gundrak", "GD" }, 74, 78 },
    { "Halls of Stone", { "HoS" }, 75, 79 },
    { "Halls of Lightning", { "HoL" }, 77, 80 },
    { "Culling of Stratholme", { "CoS", "Culling" }, 78, 80 },
    { "the Oculus", { "Occ", "Oculus" }, 78, 80 },
    { "Utgarde Pinnacle", { "UP", "Pinnacle" }, 78, 80 },
    { "Trial of the Champion", { "ToC5", "ToC" }, 80, 80 },
    { "the Forge of Souls", { "FoS", "Forge" }, 80, 80 },
    { "Pit of Saron", { "PoS", "Pit" }, 80, 80 },
    { "Halls of Reflection", { "HoR" }, 80, 80 },
}

-- level 80 raids { name, { abbreviations } }
D.Raids = {
    { "Naxxramas", { "Naxx" } }, { "the Obsidian Sanctum", { "OS", "Sarth" } },
    { "the Eye of Eternity", { "EoE", "Malygos", "Maly" } }, { "Vault of Archavon", { "VoA" } },
    { "Ulduar", { "Uld", "Ulduar" } }, { "Trial of the Crusader", { "ToC", "ToGC" } },
    { "Onyxia's Lair", { "Ony", "Onyxia" } }, { "Icecrown Citadel", { "ICC" } },
    { "the Ruby Sanctum", { "RS", "Ruby" } },
}

D.Classes = { "warrior", "paladin", "hunter", "rogue", "priest", "death knight", "shaman", "mage", "warlock", "druid" }
D.ClassShort = { "warr", "pally", "hunter", "rogue", "priest", "dk", "shammy", "mage", "lock", "druid" }
D.Specs = {
    "arms", "fury", "prot", "holy", "ret", "beast mastery", "marks", "survival", "combat", "assassination",
    "subtlety", "disc", "shadow", "blood", "frost", "unholy", "elemental", "enhancement", "resto", "arcane",
    "fire", "affliction", "demonology", "destruction", "balance", "feral",
}
D.Roles = { "tank", "healer", "heals", "dps", "dps", "dps" }
D.RolesPlural = { "tanks", "healers", "heals", "dps", "dps", "dps" }
D.Professions = {
    "alchemy", "blacksmithing", "enchanting", "engineering", "herbalism", "inscription", "jewelcrafting",
    "leatherworking", "mining", "skinning", "tailoring", "cooking", "fishing", "first aid",
}
D.Mobs = {
    "murlocs", "kobolds", "gnolls", "spiders", "wolves", "bears", "raptors", "harpies", "centaurs", "quilboars",
    "trolls", "ogres", "naga", "elementals", "scourge", "demons", "cultists", "pirates", "bandits", "furbolgs",
    "satyrs", "worgen", "basilisks", "crocolisks", "yetis", "nerubians", "vrykul", "wildkin", "gorillas", "dragonkin",
}
D.Herbs = {
    "Peacebloom", "Silverleaf", "Earthroot", "Mageroyal", "Briarthorn", "Kingsblood", "Fadeleaf", "Sungrass",
    "Golden Sansam", "Dreamfoil", "Felweed", "Dreaming Glory", "Terocone", "Goldclover", "Tiger Lily",
    "Adder's Tongue", "Lichbloom", "Icethorn", "Frost Lotus", "Talandra's Rose",
}
D.Days = { "Tue/Thu", "Wed/Sun", "weekends", "Mon/Wed/Fri", "Thu/Sun", "Fri/Sat", "every night", "Tues and Weds" }
D.Times = { "8pm", "9pm", "7:30pm", "8:30 server", "9 server", "after reset", "10pm", "7pm" }

-- crafting materials (item ids; names and prices are read from the database)
D.Mats = {
    2589, 2592, 4306, 4338, 14047, 21877, 33470,                       -- cloth
    2770, 2771, 2772, 3858, 10620, 23424, 23425, 36909, 36912, 36910,  -- ore
    2840, 2841, 3575, 3859, 3860, 12359, 23445, 23446, 36916, 36913,   -- bars
    2447, 765, 2449, 785, 2450, 3820, 3356, 3818, 3358, 8831, 4625, 8838, 13464, 13463,
    22785, 22786, 22789, 22790, 22791, 36901, 36904, 36903, 36905, 36906, 37921,  -- herbs
    2318, 2319, 4234, 4304, 8170, 21887, 33568,                        -- leather
    10940, 10938, 11083, 11137, 11176, 16204, 22445, 22447, 34054, 34055, 34052, 34057, 20725, 22450, -- enchanting
    118, 858, 929, 1710, 3928, 13446, 22829, 33447, 33448, 40211, 40093, 46377, 46376, 46379, 13510, 13512, -- potions/flasks
}
D.Stacks = { 5, 10, 20, 20, 20, 40, 60, 100 }

-- ---------------------------------------------------------------------------------------------
-- Message templates
-- ---------------------------------------------------------------------------------------------
D.General = {
    "this zone takes forever", "finally leaving {zone}", "anyone want to group for the elite quest here?",
    "lf group for the {mob} quest in {zone}", "ding {level}!", "{mob} respawn rate here is insane",
    "ugh, ganked again", "anyone selling {mat}?", "what time is the daily reset?", "brb food",
    "which addons do you guys use for questing?", "remember when {zone} was packed?", "back from a break, did I miss anything?",
    "need a {class} for a group quest, /w me", "who's up for some world pvp?", "{zone} at night is so pretty",
    "can't find the last {mob} for this quest...", "how many quests are left in {zone}?", "the {mob} here hit like trucks",
    "someone keeps tagging all the {mob}", "made it to {level}, heading to {zone2} soon", "is anyone else doing the {mob} quest? let's share tags",
    "anyone want to duo? {level} {class}", "lag spike or is it just me?", "dinged {level}, finally", "{zone} music is underrated",
    "who else is leveling a {class} right now?", "i keep dying to {mob} lol", "this quest chain in {zone} is great",
    "trying {prof} for the first time, any tips?", "just hit {level} on my {class}! alt army grows", "the view from the hills in {zone} is unreal",
    "how long did it take you guys to hit 80?", "flight path here is a lifesaver", "anyone want to help kill the elite near the camp?",
    "where's everyone leveling these days?", "i swear the drop rate on these quest items is 1%", "camping a rare in {zone}, wish me luck",
    "{mob} everywhere, i can't even run to the next quest", "just got my first mount!", "riding skill money is pain",
    "anyone good at {prof}? need advice", "first time in {zone}, it's huge", "can someone help me with the group quest? I'll owe you one",
    "leveling {prof} and questing at the same time is rough", "ok who keeps pulling the whole camp", "i love this zone",
    "anybody heading to {city}?", "is it worth doing every quest in {zone}?", "out of bag space again...", "need to hearth and repair, brb",
    "durability at 10%... repair bills are killing me", "finally done with {zone}, on to {zone2}", "looking for chill people to quest with",
    "who has the best dad jokes", "the patrol here keeps one-shotting me", "{class}s, what spec are you leveling as?",
    "got a nice green from a {mob}, gonna sell it", "the elite in {zone} is soloable for a {class} right?", "anyone else doing the cooking dailies?",
    "inv me if you need a {role} for anything", "i should really train my skills", "{zone} feels empty today",
    "lf1 for the group quest, {level} {class}", "anyone want to run {dshort} after this?", "these {mob} drop so much junk",
    "hearthing to {city}, cya", "is the {mob} quest bugged or am i blind", "can't believe i'm finally {level}", "rested xp is the best",
    "AFK for a bit, kids are up", "the escort quest here is pain", "found a chest! empty...", "honestly {zone} is my favorite zone",
    "has anyone seen the rare spawn today?", "anyone want to trade quest items? I have extras", "i need 3 more {mob} for this quest",
    "watch out, horde around the lake", "watch out, alliance near the road", "who's raiding tonight?", "free water if anyone needs it",
    "let's goooo {level}!", "back to grinding {mob}", "quick question for {class}s: which stat first?", "my {prof} is finally maxed",
    "brb, gotta feed the cat", "just finished the chain in {zone}, great story", "group for the elite in {zone}? we have 2",
    "this is my third {class}, I have a problem", "i always forget where the flight master is", "a {mob} just stole my kill lol",
    "is anyone fishing in {zone}? any good spots?", "gratz to whoever just dinged!", "can anyone recommend a leveling route?",
    "sold my first epic, feeling rich", "looking for a friendly guild, /w me", "this zone's quests send you everywhere",
}

-- questions get replies from other bots after a few seconds
D.Questions = {
    { "where's the flight master in {zone}?", { "next to the inn", "check your map, it's the boot icon", "by the main road, can't miss it", "ask a guard", "near the town center" } },
    { "how do I get to {city} from here?", { "take the flight path", "hearth if it's set there", "boat from the docks", "run east along the road", "zeppelin is faster" } },
    { "what level is {zone2} for?", { "{level2}ish", "around {level2}", "{level2}-{level}", "a bit higher than here", "i went there at {level2}" } },
    { "where do I learn {prof}?", { "trainer in {city}", "there's one in every capital", "ask a guard, they mark it", "near the auction house usually", "check the trade district" } },
    { "what's a good spec for leveling a {class}?", { "{spec}", "{spec} for sure", "{spec}, easiest imo", "depends, {spec} is fine", "anything but healing lol" } },
    { "is {dshort} worth running for xp?", { "yeah, lots of quests for it", "definitely, the quest rewards are nice", "if you have the quests, yes", "faster than questing honestly", "skip it, just quest" } },
    { "what level can you fly?", { "60 in outland, 77 in northrend", "77 for cold weather flying", "60 for the basic flyer", "flying at 60, epic flying at 70", "60, but it's not cheap" } },
    { "anyone know where the {mob} camp is?", { "south of the road", "near the lake", "up in the hills to the north", "past the tower", "in the cave to the east" } },
    { "what does {herb} grow near?", { "near water mostly", "on hillsides", "everywhere in {zone2}", "check the map with track herbs", "next to trees" } },
    { "how much is riding skill now?", { "too much lol", "cheap if you're exalted", "a few gold at 20, way more later", "worth every copper", "check the trainer, it's cheaper with rep" } },
    { "do I need {prof} to make money?", { "gathering pays best", "herbalism + mining is easy money", "skinning is fine early", "just sell everything on the AH", "yes and no" } },
    { "is anyone else getting disconnected?", { "nope", "fine here", "had one earlier", "restart your client", "same, it's been weird today" } },
    { "best place to grind gold at {level}?", { "{zone2}", "farm {mob} in {zone2}", "just quest, it pays", "gather mats and sell them", "dungeons for greens" } },
    { "where's the {prof} trainer here?", { "inside the inn", "near the blacksmith", "upstairs in the big building", "there isn't one in this town", "next to the flight master" } },
    { "what's the best {class} race?", { "whatever looks cool", "the racial barely matters", "orc for pvp, human for pve lol", "play what you like", "tauren, because cow" } },
    { "how do I start the {dshort} quests?", { "quest giver in {city}", "they start in {zone2}", "check the quest log, some are near the entrance", "ask in the dungeon group", "someone will share them" } },
    { "is there a mailbox around here?", { "by the inn", "next to the bank", "every town has one, look near the center", "outside the inn", "right by the flight master" } },
    { "can a {class} solo {dshort} at 80?", { "easily", "yes, it's free gold", "with some effort", "yeah, even undergeared", "the last boss is annoying but yes" } },
    { "when does the {raid} reset?", { "tuesday", "weekly on reset day", "same as everything, tuesday", "check the raid info tab", "every week" } },
    { "how long to level {prof} to max?", { "a few hours with gold", "depends on mats", "about a weekend", "forever if you farm yourself", "less than you think" } },
    { "any {class}s around? quick question", { "what's up?", "sure, ask", "yep", "{class} here, go ahead", "maybe, what do you need?" } },
    { "is {zone2} dangerous for a {level}?", { "a bit", "you'll be fine", "watch out for elites", "stick to the roads", "only if you pull too much" } },
}

D.Barrens = {
    "where is mankrik's wife", "anyone know where mankrik's wife is?", "lol mankrik's wife again",
    "chuck norris can solo onyxia with a fishing pole", "how do I get out of the barrens", "the barrens never ends",
    "where is the crossroads?", "barrens chat is back", "lf mankrik's wife, any level", "is the barrens really this big",
    "chuck norris doesn't need a hearthstone, the world comes to him", "this zone is all yellow grass",
    "anyone else get lost in the barrens?", "what's the fastest way out of the barrens", "plainstriders everywhere",
}

D.TradeWTS = {
    "WTS {mat} x{stack}, {price} each", "WTS {mat} {price}/stack pst", "selling {mat} cheap, /w me",
    "WTS {stack} {mat}, make an offer", "WTS {mat} and {mat2}, /w for prices", "have {stack}x {mat} for sale, {price} per",
    "WTS {boe} {price}", "WTS {boe}, /w offers", "selling {boe} cheap, pst", "WTS {boe} and {mat}, /w me",
    "WTS {mat} bulk discount", "WTS {mat} x{stack} cheaper than AH", "WTS {boe} BoE, great for leveling {class}s",
    "anyone need {mat}? have tons", "WTS {mat}, {mat2}, cheap", "unloading my bags: {mat}, {boe}, /w",
}
D.TradeWTB = {
    "WTB {mat} x{stack}, paying {price} each", "buying {mat} /w me", "WTB {mat} and {mat2}, pst",
    "LF someone selling {mat}", "WTB {stack} {mat}, paying well", "WTB {boe} or similar, /w",
    "buying all your {mat}", "need {mat} for leveling {prof}, /w prices", "WTB {mat} quick, paying {price}",
}
D.TradeServices = {
    "{prof} LFW, can craft most things, tips appreciated", "LF {prof} to craft something, have mats",
    "enchanter LFW, your mats, tips welcome", "portals to {city} 5g, /w me", "mage portals, /w for any city",
    "LF jewelcrafter to cut some gems", "summons available, /w me", "lockpicking service, /w me",
    "LF tailor with frostweave bag pattern", "LF alchemist for flask transmute", "free {prof} crafts, bring mats",
    "can make most {prof} items, /w me", "need an engineer to make a repair bot", "LF scribe for glyphs, have inks",
    "LF blacksmith for a socket, tipping", "LF leatherworker with leg armor patterns",
}
D.TradeChat = {
    "price check {mat}?", "is the AH lagging for anyone else?", "trade chat is quiet today", "anyone selling {mat}?",
    "{mat} prices are insane right now", "who wants to duel outside the gates?", "how much is {boe} worth?",
    "lol trade chat", "anyone have spare {mat}?", "the AH is so empty", "is it worth selling {mat} to vendors?",
    "PC {boe}?", "what's the going rate for {mat}?", "anyone know a good gold farm?", "ah undercutters are ruthless",
    "{guild} best guild", "who's up for a {raid} pug tonight?", "free {mat} to the first person who whispers me",
}
D.GuildRecruit = {
    "<{guild}> is recruiting all classes! /w me for info", "{guild} LF {roles} for {raid}, raids {days} at {time}",
    "new guild {guild} looking for friendly people, leveling or 80", "<{guild}> casual social guild, all levels welcome",
    "{guild} recruiting {class}s and {class2}s for {raid} {size}", "LF chill people? <{guild}> is recruiting, /w",
    "<{guild}> LF more for {raid}, {gs}+ gs", "{guild} is a leveling guild with tabards and bank tabs, /w for invite",
    "<{guild}> needs a {role} for our {raid} {size} team, {days}", "join <{guild}>! we run dungeons every night",
    "{guild} recruiting, we have 6 bank tabs and a friendly crowd", "<{guild}> LF {class} and {role}, raid {days} at {time}",
}
D.LFG = {
    "LF{n}M {dshort} need {role}", "LFG {dshort}, {level} {class}", "LF {role} for {dshort} then go",
    "{dshort} LF1M {role}", "LFM {dshort} need {role} and {role2}", "any {role} want to run {dshort}?",
    "LF {role} {dshort}, have quests", "LFG {dshort} as {role}", "LF2M {dshort}, need {role}", "{level} {class} LFG {dshort}",
    "LF{n}M {dshort}, all quests shared", "{dshort} anyone? need {role}", "LF group {dshort}, I can {role}",
    "LFM {dshort} full clear", "need a {role} for {dshort}, quick run", "LF {cshort} for {dshort}",
    "{dshort} run, LF {role}, pst", "anyone want to run {dshort} a few times?", "LF {role} for {dshort} then {dshort}",
}
D.LFGHeroic = {
    "LF {role} H {dshort}, {gs}+ gs", "LFM heroic {dshort} need {role}", "H {dshort} LF1M {role}",
    "LF {role} for daily heroic {dshort}", "LFG H {dshort}, {gs} gs {class}", "need a {role} for H {dshort}, fast run",
}
D.LFGRaid = {
    "LFM {rshort} {size} need {roles}, {gs}+ gs", "LF {role} {rshort} {size}, {n}/{size}", "{rshort} {size} pug LF {roles}, /w gs",
    "LFM {rshort} {size}, need 1 {role} and {roles2}", "{rshort} {size} weekly, LF {role}", "LF more for {rshort}, {gs} gs required",
    "LF {role} {rshort} {size}, link achieve", "{rshort} {size} GDKP, LF all", "LFM {rshort} {size} fresh run, all welcome",
}

-- greetings when you pass by a friendly roaming bot
D.Greetings = { "hi", "hey", "o/", "hello", "well met", "hey there", "sup", "yo", "hiya", "greetings", "howdy", "heya" }
D.GreetingsA = { "for the Alliance!", "light be with you", "safe travels" }
D.GreetingsH = { "lok'tar!", "throm-ka", "strength and honor", "for the Horde!" }

-- replies when YOU talk in a public channel
D.Replies = {
    greet = { "hey", "hi {player}", "o/", "hello", "hey {player}", "hiya", "sup" },
    question = { "no idea sorry", "try asking a guard", "check the map", "same question lol", "I think so?", "not sure, sorry", "/shrug", "yes", "nope" },
    lfg = { "what level?", "good luck!", "I'd join but I'm questing", "try the dungeon finder", "what role do you need?", "how many do you have?" },
    wts = { "how much?", "/w", "too pricey lol", "price?", "maybe, what level?" },
    wtb = { "check the AH", "I might have some", "how much are you paying?", "/w me" },
    laugh = { "lol", "haha", "lmao", ":D" },
    thanks = { "np", "yw", "anytime", "no problem" },
    any = { "lol", "true", "agreed", "^", "this", "same", "fair", "nice" },
}

-- party chat from your hired bots
D.Party = {
    levelup = { "Grats!", "Ding! Nice.", "Gz!", "Level {level}, look at you.", "Grats on {level}!", "Another level, nice.", "Ding! Drinks on you." },
    ownerdeath = { "Oops.", "That went well.", "Get up, we're not done!", "Hang on, I've got you.", "Ouch.", "We'll get them next time." },
    botdeath = { "Ow...", "I'll be back.", "Ugh.", "Could use a rez.", "Not again..." },
    elitekill = { "Nice pull.", "Easy.", "Got it!", "Another one down.", "That one hit hard." },
    bosskill = { "GG!", "Boss down!", "Nice work, everyone.", "Loot time!", "That's how it's done." },
    idle = { "So where to next?", "I could use a drink.", "Nice weather here.", "Remember that one time in {dshort}?",
             "My feet hurt.", "We should hit {dshort} sometime.", "Need anything? I'm right here.", "Quiet day, huh?",
             "I heard {zone2} is nice this time of year.", "Let's go find some trouble." },
}
