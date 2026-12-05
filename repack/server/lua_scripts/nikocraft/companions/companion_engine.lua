--[[
    NikoCraft companions: your hired bots talk to you in party chat, each with its own personality,
    and remember your history together (NikoCraft personalities & bond).

      - greetings when hired (rookies admit they're new, old friends say welcome back), farewells
      - milestones: skill ranks, bond levels, first boss, 100th kill, hours together, first wins, ...
      - your level-ups, deaths and resurrections, their own deaths, boss and elite kills
      - entering dungeons, battlegrounds, arenas and new zones; finished quests
      - idle talk by mood and quirk, and memories ("Remember {firstboss}?")
      - combat barks by courage (brave / cautious)

    Talkativeness decides how often a bot speaks (quiet bots rarely, chatty ones often).
    Lines: companion_data.lua. Timing below. Apply changes with `.reload eluna`.
    Takes over the party remarks of chatter_engine.lua while enabled.
]]

NikoCompanions = NikoCompanions or {}
NikoCompanions.Enabled = true

local C = {
    TickMs          = 10000,
    Idle            = { 420, 900 }, -- seconds between idle remarks (divided by the speaker's talkativeness)
    OwnerCooldown   = 12,           -- seconds between two remarks from any of your bots
    BotCooldown     = 40,           -- seconds between two remarks from the same bot
    ZoneCooldown    = 300,          -- seconds between two "new zone" remarks
    Talk            = { quiet = 0.4, normal = 1.0, chatty = 1.7 },
    -- chance (%) for a normal-talk bot to react; scaled by talkativeness
    Chance = { levelup = 85, ownerdeath = 55, resurrect = 35, botdeath = 40, boss = 65, elite = 8,
               instance = 70, zone = 25, quest = 8, combat = 4 },
}

local CLASS_NAMES = {
    [1] = "warrior", [2] = "paladin", [3] = "hunter", [4] = "rogue", [5] = "priest", [6] = "death knight",
    [7] = "shaman", [8] = "mage", [9] = "warlock", [11] = "druid", [12] = "blademaster", [13] = "sphynx",
    [14] = "archmage", [15] = "dreadlord", [16] = "spellbreaker", [17] = "dark ranger", [18] = "necromancer",
    [19] = "sea witch", [20] = "crypt lord",
}

local function D() return NikoCompanions.Data end
local function now() return os.time() end
local function rnd(a, b) return math.random(a, b) end
local function pick(t) return t[math.random(#t)] end

-- ---------------------------------------------------------------------------------------------
-- state per owner
-- ---------------------------------------------------------------------------------------------
local states = {}

local function S(player)
    local key = player:GetGUIDLow()
    local st = states[key]
    if not st then
        st = { last = 0, idle = now() + rnd(C.Idle[1], C.Idle[2]), zone = 0, zoneAt = 0, milestoneAt = 0,
               botLast = {}, recentList = {}, recentSet = {}, kills = {} }
        states[key] = st
    end
    return st
end

local function remember(st, text)
    st.recentList[#st.recentList + 1] = text
    st.recentSet[text] = true
    if #st.recentList > 150 then
        st.recentSet[table.remove(st.recentList, 1)] = nil
    end
end

-- ---------------------------------------------------------------------------------------------
-- personality, context, lines
-- ---------------------------------------------------------------------------------------------
local function persona(bot)
    local talk, courage, mood, quirk = bot:GetBotPersonality()
    return { talk = talk or "normal", courage = courage or "steady", mood = mood or "easygoing", quirk = quirk or "joker" }
end

local function talkFactor(p) return C.Talk[p.talk] or 1.0 end

local function rolls(percent, p)
    return math.random() * 100 < percent * talkFactor(p)
end

local function context(bot, owner, extra)
    local ctx = {
        owner = owner:GetName(), bot = bot:GetName(), level = tostring(owner:GetLevel()),
        class = CLASS_NAMES[bot:GetBotClass()] or "adventurer", rank = bot:GetBotSkillRank(),
    }
    local zone = GetAreaName(owner:GetZoneId())
    if zone and zone ~= "" then ctx.zone = zone end
    local bond = bot:GetBotBond()
    if bond then
        if bond.firstBoss ~= "" then ctx.firstboss = bond.firstBoss end
        if bond.lastBoss ~= "" then ctx.lastboss = bond.lastBoss end
        if bond.kills > 0 then ctx.kills = tostring(bond.kills) end
        if bond.bosses > 0 then ctx.bosses = tostring(bond.bosses) end
        if bond.quests > 0 then ctx.quests = tostring(bond.quests) end
        if bond.deaths > 0 then ctx.deaths = tostring(bond.deaths) end
        if bond.ownerDeaths > 1 then ctx.ownerdeaths = tostring(bond.ownerDeaths) end
        local hours = math.floor(bond.seconds / 3600)
        if hours >= 1 then ctx.hours = tostring(hours) end
        local days = bond.hiredAt > 0 and math.floor((now() - bond.hiredAt) / 86400) or 0
        if days >= 1 then ctx.days = tostring(days) end
        if bond.level >= 1 then ctx.bond = bond.levelName end
    end
    if extra then for k, v in pairs(extra) do ctx[k] = v end end
    return ctx
end

local function fill(template, ctx)
    local missing = false
    local text = template:gsub("{(%w+)}", function(key)
        local v = ctx[key]
        if v == nil then missing = true; return "" end
        return tostring(v)
    end)
    if missing then return nil end
    return text
end

local function compose(st, list, ctx)
    if not list or #list == 0 then return nil end
    local fallback
    for _ = 1, 12 do
        local text = fill(pick(list), ctx)
        if text then
            if not st.recentSet[text] then return text end
            fallback = fallback or text
        end
    end
    return fallback
end

-- the list for a mood (or the whole list if it isn't split by mood)
local function byMood(list, p)
    if not list then return nil end
    return list[p.mood] or list.easygoing or list
end

local function speak(bot, owner, text, private)
    if not text then return false end
    if private or not bot:BotPartySay(text) then
        bot:BotWhisper(text, owner)
    end
    return true
end

-- opts: extra (context values), force (ignore cooldowns), private (whisper)
local function say(bot, owner, list, opts)
    opts = opts or {}
    if not bot or not owner or not list then return false end
    local st = S(owner)
    local t = now()
    local botKey = bot:GetGUIDLow()
    if not opts.force then
        if t - st.last < C.OwnerCooldown then return false end
        if t - (st.botLast[botKey] or 0) < C.BotCooldown then return false end
    end
    local text = compose(st, list, context(bot, owner, opts.extra))
    if not text then return false end
    speak(bot, owner, text, opts.private)
    remember(st, text)
    st.last, st.botLast[botKey] = t, t
    return true
end

-- bots of this owner that can talk right now, picked by talkativeness
local function pickBot(owner, filter)
    local candidates, total = {}, 0
    for _, bot in ipairs(owner:GetBots() or {}) do
        if bot:IsAlive() and bot:IsInWorld() and bot:GetMapId() == owner:GetMapId() and bot:GetDistance(owner) < 60 then
            local p = persona(bot)
            if not filter or filter(bot, p) then
                local w = talkFactor(p)
                candidates[#candidates + 1] = { bot = bot, p = p, w = w }
                total = total + w
            end
        end
    end
    if total <= 0 then return nil end
    local r = math.random() * total
    for _, c in ipairs(candidates) do
        r = r - c.w
        if r <= 0 then return c.bot, c.p end
    end
    local last = candidates[#candidates]
    return last.bot, last.p
end

-- run fn(owner, bot) later, if both still exist
local function later(ms, owner, bot, fn)
    local ownerGuid = owner:GetGUID()
    local botGuid = bot and bot:GetGUID()
    CreateLuaEvent(function()
        local o = GetPlayerByGUID(ownerGuid)
        if not o or not o:IsInWorld() then return end
        local b
        if botGuid then
            local map = o:GetMap()
            local obj = map and map:GetWorldObject(botGuid)
            b = obj and obj:ToCreature()
            if not b then return end
        end
        local ok, err = pcall(fn, o, b)
        if not ok then PrintError("[NikoCraft companions] " .. tostring(err)) end
    end, ms, 1)
end

local function enabled() return NikoCompanions.Enabled and D() ~= nil end

-- ---------------------------------------------------------------------------------------------
-- hire / dismiss
-- ---------------------------------------------------------------------------------------------
RegisterBotEvent(BotEvents.ON_HIRE, function(event, player, bot)
    if not enabled() then return end
    later(1500, player, bot, function(owner, b)
        local p = persona(b)
        local bond = b:GetBotBond()
        local list
        if bond and (bond.seconds > 300 or bond.kills > 0) then
            list = byMood(D().Rehire, p)
        else
            list = D().Hire[b:GetBotSkillRank()] or D().Hire.Casual
        end
        say(b, owner, list, { force = true, private = true })
    end)
end)

RegisterBotEvent(BotEvents.ON_DISMISS, function(event, player, bot, removeType)
    if not enabled() or removeType ~= BotRemoveType.DISMISS then return end
    local p = persona(bot)
    local bond = bot:GetBotBond()
    local list = (bond and bond.level >= 3) and D().DismissClose or byMood(D().Dismiss, p)
    local text = compose(S(player), list, context(bot, player))
    if text then bot:BotSay(text, player) end
end)

-- ---------------------------------------------------------------------------------------------
-- milestones
-- ---------------------------------------------------------------------------------------------
local function milestoneList(kind, value, p)
    local M = D().Milestone
    if kind == BotMilestone.SKILL_RANK then return M.rank[value] and byMood(M.rank[value], p) end
    if kind == BotMilestone.BOND_LEVEL then return M.bond[value] and byMood(M.bond[value], p) end
    if kind == BotMilestone.KILLS then return byMood(M.kills, p) end
    if kind == BotMilestone.BOSSES then return byMood(value == 1 and M.firstBoss or M.bosses, p) end
    if kind == BotMilestone.LEVELS then return byMood(M.levels, p) end
    if kind == BotMilestone.HOURS then return byMood(M.hours, p) end
    if kind == BotMilestone.BG_WINS then return byMood(value == 1 and M.firstBgWin or M.bgWins, p) end
    if kind == BotMilestone.ARENA_WINS then return byMood(value == 1 and M.firstArenaWin or M.arenaWins, p) end
    if kind == BotMilestone.QUESTS then return byMood(M.quests, p) end
end

RegisterBotEvent(BotEvents.ON_MILESTONE, function(event, bot, owner, kind, value)
    if not enabled() or not owner then return end
    local st = S(owner)
    st.milestoneAt = now()
    later(rnd(1200, 2500), owner, bot, function(o, b)
        local p = persona(b)
        local extra = { count = tostring(value) }
        if kind == BotMilestone.BOSSES then
            local bond = b:GetBotBond()
            if bond and bond.lastBoss ~= "" then extra.boss = bond.lastBoss end
        end
        say(b, o, milestoneList(kind, value, p), { force = true, extra = extra })
    end)
end)

-- ---------------------------------------------------------------------------------------------
-- you: level up, death, resurrection, quests, places
-- ---------------------------------------------------------------------------------------------
RegisterPlayerEvent(13, function(event, player, oldLevel) -- PLAYER_EVENT_ON_LEVEL_CHANGE
    if not enabled() or player:GetLevel() <= oldLevel then return end
    local level = player:GetLevel()
    later(rnd(1500, 3000), player, nil, function(owner)
        local bot, p = pickBot(owner)
        if not bot or not rolls(C.Chance.levelup, p) then return end
        local list = (level >= 80) and D().LevelMax or byMood(D().LevelUp, p)
        say(bot, owner, list, { force = level >= 80 })
    end)
end)

RegisterPlayerEvent(8, function(event, killer, killed) -- PLAYER_EVENT_ON_KILLED_BY_CREATURE
    if not enabled() then return end
    later(rnd(800, 2000), killed, nil, function(owner)
        local bot, p = pickBot(owner)
        if bot and rolls(C.Chance.ownerdeath, p) then say(bot, owner, byMood(D().OwnerDeath, p)) end
    end)
end)

RegisterPlayerEvent(36, function(event, player) -- PLAYER_EVENT_ON_RESURRECT
    if not enabled() then return end
    later(rnd(1500, 3000), player, nil, function(owner)
        local bot, p = pickBot(owner)
        if bot and rolls(C.Chance.resurrect, p) then say(bot, owner, byMood(D().Resurrect, p)) end
    end)
end)

RegisterPlayerEvent(54, function(event, player, quest) -- PLAYER_EVENT_ON_COMPLETE_QUEST
    if not enabled() then return end
    local bot, p = pickBot(player)
    if bot and rolls(C.Chance.quest, p) then say(bot, player, byMood(D().Quest, p)) end
end)

RegisterPlayerEvent(28, function(event, player) -- PLAYER_EVENT_ON_MAP_CHANGE
    if not enabled() then return end
    later(rnd(4000, 7000), player, nil, function(owner)
        local map = owner:GetMap()
        if not map then return end
        local list
        if map:IsArena() then list = D().Arena
        elseif map:IsBattleground() then list = D().Battleground
        elseif map:IsDungeon() then list = D().Dungeon end
        if not list then return end
        local bot, p = pickBot(owner)
        if bot and rolls(C.Chance.instance, p) then
            say(bot, owner, byMood(list, p), { extra = { zone = map:GetName() } })
        end
    end)
end)

RegisterPlayerEvent(27, function(event, player, newZone, newArea) -- PLAYER_EVENT_ON_UPDATE_ZONE
    if not enabled() then return end
    local map = player:GetMap()
    if map and (map:IsDungeon() or map:IsBattleground() or map:IsArena()) then return end
    local st = S(player)
    local t = now()
    if newZone == st.zone or t - st.zoneAt < C.ZoneCooldown then st.zone = newZone; return end
    st.zone, st.zoneAt = newZone, t
    local name = GetAreaName(newZone)
    if not name or name == "" then return end
    later(rnd(3000, 8000), player, nil, function(owner)
        local bot, p = pickBot(owner)
        if bot and rolls(C.Chance.zone, p) then say(bot, owner, byMood(D().Zone, p), { extra = { zone = name } }) end
    end)
end)

-- ---------------------------------------------------------------------------------------------
-- fights: kills, deaths, combat barks
-- ---------------------------------------------------------------------------------------------
local function firstKillReport(st, guid)
    for _, g in ipairs(st.kills) do if g == guid then return false end end
    st.kills[#st.kills + 1] = guid
    if #st.kills > 20 then table.remove(st.kills, 1) end
    return true
end

local function onKill(owner, creature)
    if not owner or not creature then return end
    local st = S(owner)
    if not firstKillReport(st, creature:GetGUIDLow()) then return end
    local boss = creature:IsDungeonBoss() or creature:IsWorldBoss() or creature:GetRank() == 3
    local elite = not boss and (creature:GetRank() == 1 or creature:GetRank() == 2)
    if not boss and not elite then return end
    local name = creature:GetName()
    later(rnd(1500, 2500), owner, nil, function(o)
        if boss and now() - S(o).milestoneAt < 6 then return end -- a milestone already covers it
        local bot, p = pickBot(o)
        if not bot then return end
        if boss and rolls(C.Chance.boss, p) then
            say(bot, o, byMood(D().BossKill, p), { extra = { boss = name } })
        elseif elite and rolls(C.Chance.elite, p) then
            say(bot, o, byMood(D().EliteKill, p))
        end
    end)
end

RegisterPlayerEvent(7, function(event, killer, killed) -- PLAYER_EVENT_ON_KILL_CREATURE
    if enabled() and killer and killer:HasBots() then onKill(killer, killed) end
end)

RegisterBotEvent(BotEvents.ON_KILL, function(event, bot, victim)
    if not enabled() then return end
    local owner = bot:GetBotOwner()
    local creature = victim and victim:ToCreature()
    if owner and creature and not creature:IsNPCBot() then onKill(owner, creature) end
end)

RegisterBotEvent(BotEvents.ON_DEATH, function(event, bot, killer)
    if not enabled() then return end
    local owner = bot:GetBotOwner()
    if not owner then return end
    local p = persona(bot)
    if rolls(C.Chance.botdeath, p) then say(bot, owner, byMood(D().BotDeath, p)) end
end)

RegisterBotEvent(BotEvents.ON_ENTER_COMBAT, function(event, bot, target)
    if not enabled() then return end
    local owner = bot:GetBotOwner()
    if not owner then return end
    local p = persona(bot)
    if rolls(C.Chance.combat, p) then say(bot, owner, D().CombatStart[p.courage] or D().CombatStart.steady) end
end)

-- ---------------------------------------------------------------------------------------------
-- idle talk
-- ---------------------------------------------------------------------------------------------
local function idleTalk(owner, st)
    local bot, p = pickBot(owner)
    if not bot then return 1.0 end
    local r = math.random(100)
    local bond = bot:GetBotBond()
    local spoke = false
    if r <= 40 then
        spoke = say(bot, owner, D().Quirk[p.quirk])
    elseif r <= 65 and bond and bond.seconds > 1800 then
        spoke = say(bot, owner, D().Memory)
    end
    if not spoke then say(bot, owner, byMood(D().Idle, p)) end
    return talkFactor(p)
end

local lastError = 0
local function tick()
    if not enabled() then return end
    local t = now()
    for _, player in ipairs(GetPlayersInWorld()) do
        if player:IsInWorld() and player:HasBots() then
            local st = S(player)
            if t >= st.idle then
                local factor = 1.0
                if not player:IsInCombat() and not player:IsDead() then factor = idleTalk(player, st) end
                st.idle = t + math.floor(rnd(C.Idle[1], C.Idle[2]) / math.max(0.3, factor))
            end
        end
    end
end

CreateLuaEvent(function()
    local ok, err = pcall(tick)
    if not ok and now() - lastError > 60 then
        lastError = now()
        PrintError("[NikoCraft companions] " .. tostring(err))
    end
end, C.TickMs, 0)

NikoCompanions.Internal = { persona = persona, context = context, compose = compose, say = say, pickBot = pickBot, S = S }

PrintInfo("[NikoCraft] companions loaded")
