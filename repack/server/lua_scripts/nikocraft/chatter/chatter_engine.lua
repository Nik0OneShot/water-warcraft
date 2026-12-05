--[[
    NikoCraft chatter engine: makes roaming bots talk like players.

      - General (your zone), Trade + GuildRecruitment (in cities), LookingForGroup
      - questions that other bots answer, replies when YOU talk in a public channel
      - friendly roaming bots greet you as you pass
      - your hired bots comment in party chat (level-ups, deaths, kills, idle talk)

    Content lives in chatter_data.lua. Tune the timings below and `.reload eluna`.
    Requires the NikoCraft NPCBots Lua API (GetNpcBots, BotChannelSay, BotPartySay, ...).
]]

NikoChatter = NikoChatter or {}
local C = {
    Enabled        = true,
    TickMs         = 5000,
    General        = { 45, 140 },  -- seconds between posts in your zone's General channel
    Trade          = { 30, 90 },   -- Trade, only while you're in a city
    LFG            = { 50, 130 },  -- LookingForGroup (falls back to Trade/General if you haven't joined it)
    Guild          = { 150, 320 }, -- GuildRecruitment, only in cities
    IdleParty      = { 480, 900 }, -- idle remarks from your hired bots
    GreetChance    = 10,           -- % per tick for each friendly roaming bot near you
    ReplyChance    = 35,           -- % that someone answers when you talk in a public channel
    PartyCooldown  = 20,           -- seconds between party remarks
    RecentMessages = 400,          -- never repeat any of the last N messages
    RecentSpeakers = 25,           -- don't let the same bot speak again within the last N posts
}
NikoChatter.Config = C

local function data() return NikoChatter.Data end
local function now() return os.time() end
local function rnd(a, b) return math.random(a, b) end
local function chance(p) return math.random(100) <= p end
local function pick(t) return t[math.random(#t)] end
math.randomseed(os.time())

local ALLIANCE_RACES = { [1] = true, [3] = true, [4] = true, [7] = true, [11] = true }
local HORDE_RACES = { [2] = true, [5] = true, [6] = true, [8] = true, [10] = true }
local CLASS_INDEX = { [1] = 1, [2] = 2, [3] = 3, [4] = 4, [5] = 5, [6] = 6, [7] = 7, [8] = 8, [9] = 9, [11] = 10 }
local QUALITY_COLOR = { [0] = "9d9d9d", [1] = "ffffff", [2] = "1eff00", [3] = "0070dd", [4] = "a335ee", [5] = "ff8000" }
local CHANNEL_BY_ID = { [1] = "General", [2] = "Trade", [22] = "LocalDefense", [25] = "GuildRecruitment", [26] = "LookingForGroup" }

local function teamOfRace(race)
    if ALLIANCE_RACES[race] then return 0 end
    if HORDE_RACES[race] then return 1 end
    return nil
end

local function sideOk(side, team)
    return side == nil or side == "C" or (side == "A" and team == 0) or (side == "H" and team == 1)
end

-- ---------------------------------------------------------------------------------------------
-- Items from the database (names and prices are always correct for this server)
-- ---------------------------------------------------------------------------------------------
local itemCache = { mats = nil, boe = {} }

local function money(copper)
    if copper >= 10000 then
        local g = math.floor(copper / 10000 + 0.5)
        if g >= 20 then g = math.floor(g / 5 + 0.5) * 5 end
        return g .. "g"
    end
    local s = math.max(1, math.floor(copper / 100 + 0.5))
    if s >= 20 then s = math.floor(s / 5 + 0.5) * 5 end
    return s .. "s"
end

local function link(entry, name, quality)
    return string.format("|cff%s|Hitem:%d:0:0:0:0:0:0:0:0|h[%s]|h|r", QUALITY_COLOR[quality] or "ffffff", entry, name)
end

local function loadMats()
    if itemCache.mats then return itemCache.mats end
    itemCache.mats = {}
    local q = WorldDBQuery("SELECT entry, name, Quality, SellPrice FROM item_template WHERE entry IN (" .. table.concat(data().Mats, ",") .. ")")
    if q then
        repeat
            table.insert(itemCache.mats, {
                link = link(q:GetUInt32(0), q:GetString(1), q:GetUInt32(2)),
                sell = math.max(q:GetUInt32(3), 5),
            })
        until not q:NextRow()
    end
    return itemCache.mats
end

local function loadBoe(level)
    local bracket = math.floor(level / 10)
    if itemCache.boe[bracket] then return itemCache.boe[bracket] end
    local list = {}
    local lo, hi = math.max(1, bracket * 10 - 2), bracket * 10 + 9
    local q = WorldDBQuery(string.format(
        "SELECT entry, name, Quality FROM item_template WHERE bonding = 2 AND class IN (2, 4) AND Quality IN (2, 3) " ..
        "AND RandomProperty = 0 AND RandomSuffix = 0 AND RequiredLevel BETWEEN %d AND %d " ..
        "AND name NOT LIKE '%%Monster%%' AND name NOT LIKE '%%Test%%' AND name NOT LIKE '%%OLD%%' " ..
        "AND name NOT LIKE '%%Deprecated%%' AND name NOT LIKE '%%PH]%%' ORDER BY RAND() LIMIT 80", lo, hi))
    if q then
        repeat
            table.insert(list, link(q:GetUInt32(0), q:GetString(1), q:GetUInt32(2)))
        until not q:NextRow()
    end
    itemCache.boe[bracket] = list
    return list
end

-- ---------------------------------------------------------------------------------------------
-- Picking a bot to speak
-- ---------------------------------------------------------------------------------------------
local recentSpeakers = {}

local function rememberSpeaker(name)
    table.insert(recentSpeakers, name)
    if #recentSpeakers > C.RecentSpeakers then table.remove(recentSpeakers, 1) end
end

local function spokeRecently(name)
    for _, n in ipairs(recentSpeakers) do
        if n == name then return true end
    end
    return false
end

-- opts: zoneId, minLevel, maxLevel, exclude (name)
local function pickSpeaker(team, opts)
    opts = opts or {}
    local inZone, inLevel, any = {}, {}, {}
    for _, bot in ipairs(GetNpcBots(true)) do
        if bot:IsWandererBot() and not bot:IsTempBot() and teamOfRace(bot:GetRace()) == team then
            local map = bot:GetMap()
            if map and not map:IsDungeon() and not map:IsBattleground() and not map:IsArena() then
                local name = bot:GetName()
                if name ~= opts.exclude and not spokeRecently(name) then
                    local lvl = bot:GetLevel()
                    local levelOk = (not opts.minLevel or lvl >= opts.minLevel) and (not opts.maxLevel or lvl <= opts.maxLevel)
                    if opts.zoneId and bot:GetZoneId() == opts.zoneId and levelOk then table.insert(inZone, bot) end
                    if levelOk then table.insert(inLevel, bot) end
                    table.insert(any, bot)
                end
            end
        end
    end
    local pool = (#inZone > 0 and inZone) or (#inLevel > 0 and inLevel) or any
    if #pool == 0 then return nil end
    return pick(pool)
end

-- ---------------------------------------------------------------------------------------------
-- Filling templates
-- ---------------------------------------------------------------------------------------------
local function zoneName(zoneId)
    local d = data()
    local z = d.Zones[zoneId]
    if z then return z[1] end
    return d.Cities[zoneId] or "this zone"
end

local function pickZone(level, team, excludeId)
    local d, list = data(), {}
    for id, z in pairs(d.Zones) do
        if id ~= excludeId and z[2] <= level + 6 and z[3] >= level and sideOk(z[4], team) then
            table.insert(list, z)
        end
    end
    if #list == 0 then
        for _, z in pairs(d.Zones) do table.insert(list, z) end
    end
    return pick(list)
end

local function pickDungeon(level, team, heroic)
    local d, list = data(), {}
    for _, dg in ipairs(d.Dungeons) do
        local ok
        if heroic then ok = dg[4] >= 72 else ok = level >= dg[3] - 2 and level <= dg[4] + 2 end
        if ok and sideOk(dg[5], team) then table.insert(list, dg) end
    end
    if #list == 0 then list = d.Dungeons end
    return pick(list)
end

local function newContext(speaker, player, zoneId, team)
    local ctx = { team = team, zoneId = zoneId }
    if speaker then
        ctx.level = speaker:GetLevel()
        ctx.class = data().Classes[CLASS_INDEX[speaker:GetBotClass()] or 1]
        ctx.guild = speaker:GetBotGuild()
        ctx.speakerName = speaker:GetName()
    else
        ctx.level = player and player:GetLevel() or 40
    end
    if player then ctx.player = player:GetName() end
    return ctx
end

local function slotValue(ctx, slot)
    local d = data()
    if ctx[slot] ~= nil and type(ctx[slot]) ~= "table" then return tostring(ctx[slot]) end

    if slot == "zone" then
        ctx.zone = zoneName(ctx.zoneId)
    elseif slot == "zone2" or slot == "level2" then
        local z = pickZone(ctx.level, ctx.team, ctx.zoneId)
        ctx.zone2, ctx.level2 = z[1], tostring(z[2])
    elseif slot == "city" then
        ctx.city = pick(chance(65) and d.CityNames[ctx.team == 1 and "H" or "A"] or d.CityNames.N)
    elseif slot == "dungeon" or slot == "dshort" then
        local dg = pickDungeon(ctx.level, ctx.team, ctx.heroic)
        ctx.dungeon, ctx.dshort = dg[1], pick(dg[2])
    elseif slot == "raid" or slot == "rshort" then
        local r = pick(d.Raids)
        ctx.raid, ctx.rshort = r[1], pick(r[2])
    elseif slot == "size" then
        ctx.size = chance(60) and "10" or "25"
    elseif slot == "class" then
        ctx.class = pick(d.Classes)
    elseif slot == "class2" then
        ctx.class2 = pick(d.Classes)
    elseif slot == "cshort" then
        ctx.cshort = pick(d.ClassShort)
    elseif slot == "spec" then
        ctx.spec = pick(d.Specs)
    elseif slot == "role" then
        ctx.role = pick(d.Roles)
    elseif slot == "role2" then
        local r
        repeat r = pick(d.Roles) until r ~= ctx.role or #d.Roles < 2
        ctx.role2 = r
    elseif slot == "roles" then
        ctx.roles = pick(d.RolesPlural)
    elseif slot == "roles2" then
        local r
        -- differ from the other role slots (no "1 tank and tanks")
        repeat r = pick(d.RolesPlural) until (r ~= ctx.roles and (not ctx.role or r:find(ctx.role, 1, true) ~= 1)) or #d.RolesPlural < 2
        ctx.roles2 = r
    elseif slot == "prof" then
        ctx.prof = pick(d.Professions)
    elseif slot == "mob" then
        ctx.mob = pick(d.Mobs)
    elseif slot == "mat" or slot == "price" then
        local mats = loadMats()
        if #mats > 0 then
            local m = pick(mats)
            ctx.mat = m.link
            ctx.price = money(m.sell * rnd(4, 12))
        else
            ctx.mat, ctx.price = "mats", money(rnd(50, 5000))
        end
    elseif slot == "mat2" then
        local mats = loadMats()
        ctx.mat2 = #mats > 0 and pick(mats).link or "more mats"
    elseif slot == "boe" then
        local boe = loadBoe(ctx.level)
        if #boe > 0 then ctx.boe = pick(boe) else slotValue(ctx, "mat"); ctx.boe = ctx.mat end
    elseif slot == "stack" then
        ctx.stack = tostring(pick(d.Stacks))
    elseif slot == "n" then
        ctx.n = tostring(rnd(1, 3))
    elseif slot == "guild" then
        local names = GetBotGuildNames(ctx.team or 0)
        ctx.guild = (#names > 0) and pick(names) or "Casual Friday"
    elseif slot == "herb" then
        ctx.herb = pick(d.Herbs)
    elseif slot == "gs" then
        ctx.gs = tostring(rnd(56, 116) * 50)
    elseif slot == "days" then
        ctx.days = pick(d.Days)
    elseif slot == "time" then
        ctx.time = pick(d.Times)
    elseif slot == "player" then
        ctx.player = "friend"
    else
        return nil
    end
    return ctx[slot] ~= nil and tostring(ctx[slot]) or nil
end

-- lowercase / punctuation variety on the template text (before slots are filled, so links stay intact)
local function style(template, kind)
    local t = template
    if kind ~= "guild" and chance(35) then
        t = t:lower() -- slot names are lowercase already; links and guild names are inserted later
    end
    if chance(25) then t = t:gsub("[!%.]$", "") end
    if (kind == "trade" or kind == "lfg") and chance(20) and not t:find("/w") and not t:find("pst") then
        t = t .. pick({ " pst", " /w me", " /w", " plz", "" })
    end
    if kind == "general" and chance(8) then t = t .. pick({ " lol", " :)", " haha", " :D" }) end
    return t
end

local function fill(template, ctx)
    return (template:gsub("{(%w+)}", function(slot) return slotValue(ctx, slot) or ("{" .. slot .. "}") end))
end

-- never repeat recent messages
local recentText, recentSet = {}, {}
local function isFresh(text) return not recentSet[text] end
local function remember(text)
    table.insert(recentText, text)
    recentSet[text] = true
    if #recentText > C.RecentMessages then
        recentSet[table.remove(recentText, 1)] = nil
    end
end

-- builds a fresh message from a template list; ctxFactory creates a new context per attempt
local function compose(list, kind, ctxFactory)
    for _ = 1, 10 do
        local ctx = ctxFactory()
        local text = fill(style(pick(list), kind), ctx)
        if not text:find("{") and isFresh(text) then
            remember(text)
            return text, ctx
        end
    end
    return nil
end

-- ---------------------------------------------------------------------------------------------
-- Posting
-- ---------------------------------------------------------------------------------------------
local function say(bot, channel, text)
    if not bot or not text then return 0 end
    rememberSpeaker(bot:GetName())
    return bot:BotChannelSay(channel, text)
end

-- posts to the first channel in the list that anyone receives
local function sayFirst(bot, channels, text)
    for _, ch in ipairs(channels) do
        if say(bot, ch, text) > 0 then return ch end
    end
    return nil
end

local function scheduleReplies(channel, team, zoneId, answers, asker, count)
    for i = 1, count do
        CreateLuaEvent(function()
            local bot = pickSpeaker(team, { zoneId = zoneId, exclude = asker })
            if not bot then return end
            local text = compose(answers, "general", function() return newContext(bot, nil, zoneId, team) end)
            if text then say(bot, channel, text) end
        end, rnd(4000, 14000) + (i - 1) * rnd(3000, 8000), 1)
    end
end

local function postGeneral(player, team, zoneId)
    local d = data()
    local zone = d.Zones[zoneId]
    local opts = { zoneId = zoneId }
    if zone then opts.minLevel, opts.maxLevel = zone[2] - 3, zone[3] + 5 end
    local bot = pickSpeaker(team, opts)
    if not bot then return end
    local function ctxf() return newContext(bot, nil, zoneId, team) end

    local roll = rnd(1, 100)
    if zoneId == 17 and roll <= 35 then
        say(bot, "General", compose(d.Barrens, "general", ctxf))
    elseif roll <= 30 then
        local q = pick(d.Questions)
        local text = compose({ q[1] }, "general", ctxf)
        if text then
            say(bot, "General", text)
            scheduleReplies("General", team, zoneId, q[2], bot:GetName(), chance(30) and 2 or 1)
        end
    elseif roll <= 40 then
        say(bot, "General", compose(d.LFG, "lfg", ctxf))
    else
        say(bot, "General", compose(d.General, "general", ctxf))
    end
end

local function postTrade(player, team, zoneId)
    local d = data()
    local bot = pickSpeaker(team, {})
    if not bot then return end
    local function ctxf() return newContext(bot, nil, zoneId, team) end
    local roll = rnd(1, 100)
    local list, kind = d.TradeChat, "general"
    if roll <= 40 then list, kind = d.TradeWTS, "trade"
    elseif roll <= 60 then list, kind = d.TradeWTB, "trade"
    elseif roll <= 80 then list, kind = d.TradeServices, "trade" end
    say(bot, "Trade", compose(list, kind, ctxf))
end

local function postLFG(player, team, zoneId)
    local d = data()
    local bot = pickSpeaker(team, {})
    if not bot then return end
    local level = bot:GetLevel()
    local list, heroic = d.LFG, false
    if level >= 80 then
        local roll = rnd(1, 100)
        if roll <= 45 then list, heroic = d.LFGHeroic, true elseif roll <= 85 then list = d.LFGRaid end
    end
    local text = compose(list, "lfg", function()
        local ctx = newContext(bot, nil, zoneId, team)
        ctx.heroic = heroic
        return ctx
    end)
    local fallback = d.Cities[zoneId] and "Trade" or "General"
    sayFirst(bot, { "LookingForGroup", fallback }, text)
end

local function postGuild(player, team, zoneId)
    local d = data()
    local bot = pickSpeaker(team, {})
    if not bot then return end
    local text = compose(d.GuildRecruit, "guild", function() return newContext(bot, nil, zoneId, team) end)
    sayFirst(bot, { "GuildRecruitment", "Trade" }, text)
end

-- ---------------------------------------------------------------------------------------------
-- Per-player tick: channel chatter, greetings, idle party talk
-- ---------------------------------------------------------------------------------------------
local players = {}

local function stateFor(player)
    local key = player:GetGUIDLow()
    local st = players[key]
    if not st then
        local t = now()
        st = {
            general = t + rnd(10, 40), trade = t + rnd(10, 30), lfg = t + rnd(20, 60),
            guild = t + rnd(60, 150), idle = t + rnd(C.IdleParty[1], C.IdleParty[2]),
            greeted = {}, party = 0,
        }
        players[key] = st
    end
    return st
end

local function greetNearby(player, st, team)
    local d = data()
    for _, c in ipairs(player:GetCreaturesInRange(12, 0, 0, 1)) do
        if c:IsNPCBot() and c:IsWandererBot() and not c:IsInCombat() then
            local key = c:GetName()
            local last = st.greeted[key]
            if (not last or now() - last > 900) and chance(C.GreetChance) then
                st.greeted[key] = now()
                if teamOfRace(c:GetRace()) == team then
                    c:PerformEmote(3) -- wave
                    local line = pick(d.Greetings)
                    if chance(20) then line = pick(team == 1 and d.GreetingsH or d.GreetingsA) end
                    c:BotSay(line, player)
                elseif chance(40) then
                    c:PerformEmote(pick({ 14, 11 })) -- rude, laugh
                end
            end
        end
    end
end

local function companionsActive() return NikoCompanions and NikoCompanions.Enabled end

local function partySay(player, st, list, extra)
    if companionsActive() then return end -- companions/companion_engine.lua handles party talk
    if now() - st.party < C.PartyCooldown then return end
    local bots = player:GetBots()
    if #bots == 0 then return end
    local bot = pick(bots)
    local text = compose(list, "party", function()
        local ctx = newContext(bot, player, player:GetZoneId(), player:GetTeam())
        if extra then for k, v in pairs(extra) do ctx[k] = v end end
        return ctx
    end)
    if text and bot:BotPartySay(text) then st.party = now() end
end

local lastError = 0
local function tick()
    if not C.Enabled or not data() then return end
    local t = now()
    for _, player in ipairs(GetPlayersInWorld()) do
        if player:IsInWorld() then
            local st = stateFor(player)
            local team = player:GetTeam()
            local zoneId = player:GetZoneId()
            local map = player:GetMap()
            local inInstance = map and (map:IsDungeon() or map:IsBattleground() or map:IsArena())
            local inCity = data().Cities[zoneId] ~= nil

            if not inInstance and t >= st.general then
                postGeneral(player, team, zoneId)
                st.general = t + rnd(C.General[1], C.General[2])
            end
            if inCity and t >= st.trade then
                postTrade(player, team, zoneId)
                st.trade = t + rnd(C.Trade[1], C.Trade[2])
            end
            if t >= st.lfg then
                postLFG(player, team, zoneId)
                st.lfg = t + rnd(C.LFG[1], C.LFG[2])
            end
            if inCity and t >= st.guild then
                postGuild(player, team, zoneId)
                st.guild = t + rnd(C.Guild[1], C.Guild[2])
            end
            if not inInstance then greetNearby(player, st, team) end
            if t >= st.idle then
                if not player:IsInCombat() then partySay(player, st, data().Party.idle) end
                st.idle = t + rnd(C.IdleParty[1], C.IdleParty[2])
            end
        end
    end
end

CreateLuaEvent(function()
    local ok, err = pcall(tick)
    if not ok and now() - lastError > 60 then
        lastError = now()
        PrintError("[NikoCraft chatter] " .. tostring(err))
    end
end, C.TickMs, 0)

-- ---------------------------------------------------------------------------------------------
-- Replies when the player talks in a public channel
-- ---------------------------------------------------------------------------------------------
local function replyKind(msg)
    local m = " " .. msg:lower() .. " "
    if m:find("[^%a]hi[^%a]") or m:find("hello") or m:find("[^%a]hey[^%a]") or m:find("[^%a]sup[^%a]") or m:find("o/") then return "greet" end
    if m:find("[^%a]wts[^%a]") or m:find("selling") then return "wts" end
    if m:find("[^%a]wtb[^%a]") or m:find("buying") then return "wtb" end
    if m:find("[^%a]lf%d?m?[^%a]") or m:find("lfg") or m:find("looking for") then return "lfg" end
    if m:find("thank") or m:find("[^%a]ty[^%a]") or m:find("thx") then return "thanks" end
    if m:find("lol") or m:find("haha") or m:find("lmao") then return "laugh" end
    if m:find("%?") then return "question" end
    return "any"
end

RegisterPlayerEvent(22, function(event, player, msg, msgType, lang, channelId)
    if not C.Enabled or not data() then return end
    local channel = CHANNEL_BY_ID[channelId]
    if not channel then return end
    local kind = replyKind(msg)
    local p = (kind == "any") and 10 or C.ReplyChance
    if not chance(p) then return end

    local team, zoneId, name, playerName = player:GetTeam(), player:GetZoneId(), player:GetName(), player:GetName()
    local replies = data().Replies[kind]
    local count = chance(20) and 2 or 1
    for i = 1, count do
        CreateLuaEvent(function()
            local bot = pickSpeaker(team, { zoneId = zoneId, exclude = name })
            if not bot then return end
            local text = compose(replies, "general", function()
                local ctx = newContext(bot, nil, zoneId, team)
                ctx.player = playerName
                return ctx
            end)
            if text then say(bot, channel, text) end
        end, rnd(3000, 9000) + (i - 1) * rnd(2000, 6000), 1)
    end
end)

-- ---------------------------------------------------------------------------------------------
-- Hired bots: party remarks
-- ---------------------------------------------------------------------------------------------
RegisterPlayerEvent(13, function(event, player, oldLevel)  -- level up
    if not C.Enabled then return end
    local guid, level = player:GetGUID(), player:GetLevel()
    CreateLuaEvent(function()
        local p = GetPlayerByGUID(guid)
        if p then partySay(p, stateFor(p), data().Party.levelup, { level = tostring(level) }) end
    end, rnd(1500, 3500), 1)
end)

RegisterPlayerEvent(8, function(event, killer, killed)  -- you died to a creature
    if not C.Enabled or not chance(40) then return end
    partySay(killed, stateFor(killed), data().Party.ownerdeath)
end)

RegisterBotEvent(BotEvents.ON_DEATH, function(event, bot, killer)
    if not C.Enabled or companionsActive() or not chance(35) then return end
    local owner = bot:GetBotOwner()
    if not owner then return end
    local st = stateFor(owner)
    if now() - st.party < C.PartyCooldown then return end
    local text = compose(data().Party.botdeath, "party", function() return newContext(bot, owner, owner:GetZoneId(), owner:GetTeam()) end)
    if text and bot:BotPartySay(text) then st.party = now() end
end)

RegisterBotEvent(BotEvents.ON_KILL, function(event, bot, victim)
    if not C.Enabled or companionsActive() then return end
    local owner = bot:GetBotOwner()
    local creature = victim and victim:ToCreature()
    if not owner or not creature then return end
    local rank = creature:GetRank()
    local list
    if rank == 3 and chance(60) then list = data().Party.bosskill
    elseif (rank == 1 or rank == 2 or rank == 4) and chance(15) then list = data().Party.elitekill end
    if not list then return end
    local st = stateFor(owner)
    if now() - st.party < C.PartyCooldown then return end
    local text = compose(list, "party", function() return newContext(bot, owner, owner:GetZoneId(), owner:GetTeam()) end)
    if text and bot:BotPartySay(text) then st.party = now() end
end)

-- for testing / other scripts
NikoChatter.Internal = { compose = compose, newContext = newContext, pickSpeaker = pickSpeaker, isFresh = isFresh }

PrintInfo("[NikoCraft] chatter engine loaded")
