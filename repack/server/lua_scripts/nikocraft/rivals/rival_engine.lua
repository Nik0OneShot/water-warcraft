--[[
    NikoCraft rivals: regular roaming bots that remember fights with you.

      - a rival that spots you taunts you (by mood and score; a nemesis yells), and your hired bots warn you
      - when a rival kills you it gloats; when you kill it, it swears revenge
      - .rivals lists your rivals: score, rivalry level, and where they are right now

    The counting and "go for the rival" behavior is C++ (nikocraft_rivals.cpp, NpcBot.NikoCraft.Rivals.Enable).
    Lines: rival_data.lua. Apply changes with `.reload eluna`.
]]

NikoRivals = NikoRivals or {}
NikoRivals.Enabled = true

local C = {
    TickMs        = 5000,
    SightRange    = 45,   -- yards
    SightCooldown = 900,  -- seconds before the same rival taunts you again
    WarnChance    = 50,   -- % that one of your hired bots warns you
    ReactChance   = 40,   -- % that one of your hired bots comments after a rival fight
}

local CLASS_NAMES = {
    [1] = "warrior", [2] = "paladin", [3] = "hunter", [4] = "rogue", [5] = "priest", [6] = "death knight",
    [7] = "shaman", [8] = "mage", [9] = "warlock", [11] = "druid", [12] = "blademaster", [13] = "sphynx",
    [14] = "archmage", [15] = "dreadlord", [16] = "spellbreaker", [17] = "dark ranger", [18] = "necromancer",
    [19] = "sea witch", [20] = "crypt lord",
}
local EMOTE = { LAUGH = 11, RUDE = 14, POINT = 25, ROAR = 15, CHEER = 4, CRY = 18 }

local function D() return NikoRivals.Data end
local function now() return os.time() end
local function pick(t) return t[math.random(#t)] end
local function chance(p) return math.random(100) <= p end

local seen = {} -- [playerGuidLow] = { [botEntry] = time }

local function fill(template, ctx)
    return (template:gsub("{(%w+)}", function(k) return ctx[k] ~= nil and tostring(ctx[k]) or "" end))
end

local function mood(bot)
    local _, _, m = bot:GetBotPersonality()
    return m or "easygoing"
end

local function context(bot, player, botKills, playerKills)
    local zone = GetAreaName(player:GetZoneId())
    return {
        player = player:GetName(), bot = bot:GetName(), rival = bot:GetName(),
        botkills = botKills, playerkills = playerKills, score = botKills .. "-" .. playerKills,
        zone = (zone and zone ~= "") and zone or "that place",
    }
end

local function byMood(list, m) return list[m] or list.easygoing end

local function isRegular(c)
    return c and c:IsNPCBot() and c:IsWandererBot() and not c:GetBotOwner() and c:IsAlive()
end

-- one of your hired bots says something in party chat
local function companionSay(player, list, ctx, percent)
    if not chance(percent) then return end
    local bots = player:GetBots() or {}
    local candidates = {}
    for _, b in ipairs(bots) do
        if b:IsAlive() and b:GetMapId() == player:GetMapId() then candidates[#candidates + 1] = b end
    end
    if #candidates == 0 then return end
    local b = pick(candidates)
    local text = fill(pick(list), ctx)
    if not b:BotPartySay(text) then b:BotWhisper(text, player) end
end

-- ---------------------------------------------------------------------------------------------
-- rivals spotting you
-- ---------------------------------------------------------------------------------------------
local function taunt(player, bot, r)
    local ctx = context(bot, player, r.botKills, r.playerKills)
    bot:SetFacingToObject(player)
    if r.level >= BotRivalry.NEMESIS then
        bot:PerformEmote(pick({ EMOTE.ROAR, EMOTE.POINT }))
        bot:BotYell(fill(pick(D().Nemesis), ctx), player)
    else
        local lead = (r.botKills > r.playerKills) and "ahead" or (r.botKills < r.playerKills) and "behind" or "even"
        bot:PerformEmote(lead == "ahead" and EMOTE.LAUGH or lead == "behind" and EMOTE.POINT or EMOTE.RUDE)
        bot:BotSay(fill(pick(byMood(D().Sighting[lead], mood(bot))), ctx), player)
    end
    companionSay(player, D().Warn, ctx, C.WarnChance)
end

local function scan(player)
    local map = player:GetMap()
    if not map or map:IsDungeon() or map:IsBattleground() or map:IsArena() then return end
    if player:IsDead() then return end
    local key = player:GetGUIDLow()
    local mine = seen[key] or {}
    seen[key] = mine
    local t = now()
    for _, c in ipairs(player:GetCreaturesInRange(C.SightRange) or {}) do
        if isRegular(c) then
            local r = c:GetBotRivalry(player)
            if r and r.level >= BotRivalry.GRUDGE then
                local entry = c:GetEntry()
                if t - (mine[entry] or 0) >= C.SightCooldown then
                    mine[entry] = t
                    taunt(player, c, r)
                    return -- one rival at a time
                end
            end
        end
    end
end

local lastError = 0
CreateLuaEvent(function()
    if not NikoRivals.Enabled or not D() then return end
    local ok, err = pcall(function()
        for _, player in ipairs(GetPlayersInWorld()) do
            if player:IsInWorld() then scan(player) end
        end
    end)
    if not ok and now() - lastError > 60 then
        lastError = now()
        PrintError("[NikoCraft rivals] " .. tostring(err))
    end
end, C.TickMs, 0)

-- ---------------------------------------------------------------------------------------------
-- rival kills
-- ---------------------------------------------------------------------------------------------
RegisterBotEvent(BotEvents.ON_RIVAL_KILL, function(event, bot, player, botWon, botKills, playerKills)
    if not NikoRivals.Enabled or not D() or not bot or not player then return end
    local ctx = context(bot, player, botKills, playerKills)
    local m = mood(bot)
    local key = player:GetGUIDLow()
    seen[key] = seen[key] or {}
    seen[key][bot:GetEntry()] = now() -- no sighting taunt right after a fight

    if botWon then
        local list = (botKills == 1 and playerKills == 0) and D().FirstBlood or byMood(D().Gloat, m)
        local text = fill(pick(list), ctx)
        local entry, guid = bot:GetEntry(), player:GetGUID()
        bot:PerformEmote(pick({ EMOTE.LAUGH, EMOTE.CHEER, EMOTE.RUDE }))
        if botKills + playerKills >= 8 then bot:BotYell(text, player) else bot:BotSay(text, player) end
        CreateLuaEvent(function()
            local p = GetPlayerByGUID(guid)
            if p then companionSay(p, D().OurLoss, ctx, C.ReactChance) end
        end, 3000, 1)
    else
        local list = (playerKills == 1 and botKills == 0) and D().FirstLoss or byMood(D().Revenge, m)
        bot:BotSay(fill(pick(list), ctx), player)
        companionSay(player, D().OurWin, ctx, C.ReactChance)
    end
end)

-- ---------------------------------------------------------------------------------------------
-- .rivals
-- ---------------------------------------------------------------------------------------------
local LEVEL_COLORS = { [1] = "ff8040", [2] = "ff4040", [3] = "ff2020" }

RegisterPlayerEvent(42, function(event, player, command) -- PLAYER_EVENT_ON_COMMAND
    if not player then return end
    local cmd = command:match("^[%.!]?(%S+)")
    if not cmd or cmd:lower() ~= "rivals" then return end

    local rivals = player:GetRivals() or {}
    if #rivals == 0 then
        player:SendBroadcastMessage("|cffff8000[rivals]|r No rivals yet. Kill a roaming bot of the other faction - or let one kill you.")
        return false
    end
    player:SendBroadcastMessage(string.format("|cffff8000[rivals]|r %d rival%s (they : you):", #rivals, #rivals == 1 and "" or "s"))
    for i = 1, math.min(#rivals, 12) do
        local r = rivals[i]
        local where = "not around right now"
        if r.online then
            local zone = GetAreaName(r.zoneId)
            where = string.format("level %d %s, %s", r.botLevel, CLASS_NAMES[r.botClass] or "", (zone and zone ~= "") and ("in " .. zone) or "somewhere")
        end
        player:SendBroadcastMessage(string.format("  |cff%s%s|r - %s - %d : %d - last fight %s - %s",
            LEVEL_COLORS[r.level] or "ffffff", r.name, r.levelName, r.botKills, r.playerKills,
            r.lastKill > 0 and os.date("%Y-%m-%d", r.lastKill) or "?", where))
    end
    return false
end)

PrintInfo("[NikoCraft] rivals loaded")
