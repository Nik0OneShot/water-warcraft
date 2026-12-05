--[[
    NikoCraft: bot info commands.

      .botinfo                 everything about the targeted bot: skill, personality, bond history
                               (no target: a short line for each of your bots)
      .botpersona <talk> <courage> <mood> <quirk>     set the targeted bot's personality (GM)
      .botpersona random | reset                       reroll it / back to its natural one (GM)

    Anyone can use .botinfo on their own bots; GMs on any bot (roaming bots show since when they're a regular).
]]

local PREFIX = "|cffff8000[bot]|r "
local RANK_COLORS = { Casual = "9d9d9d", Seasoned = "ffffff", Veteran = "1eff00", Elite = "0070dd", Gladiator = "a335ee" }
local BOND_COLORS = { [0] = "9d9d9d", [1] = "ffffff", [2] = "1eff00", [3] = "0070dd", [4] = "ff8000" }

local function skillText(bot)
    if bot:GetBotSkill() == 0 then return "skill tiers off" end
    local rank = bot:GetBotSkillRank()
    return string.format("|cff%s%s|r %d%%", RANK_COLORS[rank] or "ffffff", rank, bot:GetBotSkillProgress())
end

local function personaText(bot)
    local talk, courage, mood, quirk = bot:GetBotPersonality()
    if not talk then return "?" end
    return string.format("%s, %s, %s %s", talk, courage, mood, quirk)
end

local function duration(seconds)
    local h = math.floor(seconds / 3600)
    local m = math.floor((seconds % 3600) / 60)
    if h > 0 then return string.format("%dh %dm", h, m) end
    return string.format("%dm", m)
end

local function bondLines(bot)
    local b = bot:GetBotBond()
    if not b then return { "  Bond: none yet (bonds grow while a bot is hired)" } end
    local lines = {}
    lines[#lines + 1] = string.format("  Bond: |cff%s%s|r (score %d) - %s together, hired %s",
        BOND_COLORS[b.level] or "ffffff", b.levelName, math.floor(b.score), duration(b.seconds),
        b.hiredAt > 0 and os.date("%Y-%m-%d", b.hiredAt) or "?")
    lines[#lines + 1] = string.format("  %d kills, %d bosses, %d levels, %d quests, %d BG wins, %d arena wins",
        b.kills, b.bosses, b.levels, b.quests, b.bgWins, b.arenaWins)
    local deaths = string.format("  Died %d times (you: %d)", b.deaths, b.ownerDeaths)
    if b.firstBoss ~= "" then deaths = deaths .. string.format(" - first boss: %s, latest: %s", b.firstBoss, b.lastBoss) end
    lines[#lines + 1] = deaths
    return lines
end

local function ownsBot(player, bot)
    local owner = bot:GetBotOwner()
    return owner and owner:GetGUIDLow() == player:GetGUIDLow()
end

local function targetBot(player)
    local target = player:GetSelection()
    local bot = target and target:ToCreature()
    if bot and bot:IsNPCBot() then return bot end
end

local function showInfo(player, bot)
    player:SendBroadcastMessage(string.format("%s|cffffd200%s|r - %s - %s", PREFIX, bot:GetName(), skillText(bot), personaText(bot)))
    local owner = bot:GetBotOwner()
    if not owner and bot:IsWandererBot() then
        -- a roaming bot: regulars come back after every restart (NikoCraft roster)
        local firstSeen = bot:GetBotFirstSeen()
        local since = firstSeen > 0 and ("a regular since " .. os.date("%Y-%m-%d", firstSeen)) or "a newcomer"
        player:SendBroadcastMessage(string.format("  Roaming bot, %s - level %d, %d kills (%d PvP)",
            since, bot:GetLevel(), bot:GetBotKills(), bot:GetBotPvPKills()))
        local r = bot:GetBotRivalry(player)
        if r then
            player:SendBroadcastMessage(string.format("  Your |cffff4040%s|r: they killed you %d times, you killed them %d times",
                r.levelName, r.botKills, r.playerKills))
        end
        return
    end
    if owner and not bot:IsTempBot() then
        player:SendBroadcastMessage(string.format("  Skill experience: %d", math.floor(bot:GetBotExperience())))
    end
    for _, line in ipairs(bondLines(bot)) do player:SendBroadcastMessage(line) end
end

RegisterPlayerEvent(42, function(event, player, command) -- PLAYER_EVENT_ON_COMMAND
    if not player then return end
    local cmd, rest = command:match("^[%.!]?(%S+)%s*(.*)$")
    if not cmd then return end
    cmd = cmd:lower()

    if cmd == "botinfo" then
        local bot = targetBot(player)
        if bot then
            if not ownsBot(player, bot) and player:GetGMRank() < 1 then
                player:SendBroadcastMessage(PREFIX .. "That's not your bot.")
            else
                showInfo(player, bot)
            end
            return false
        end
        local bots = player:GetBots() or {}
        if #bots == 0 then
            player:SendBroadcastMessage(PREFIX .. "You have no bots. Target a bot, or hire one first.")
            return false
        end
        player:SendBroadcastMessage(PREFIX .. "Your bots (target one and type .botinfo for details):")
        for _, b in ipairs(bots) do
            local bond = b:GetBotBond()
            player:SendBroadcastMessage(string.format("  |cffffd200%s|r - %s - %s%s", b:GetName(), skillText(b), personaText(b),
                bond and (" - " .. bond.levelName) or ""))
        end
        return false
    end

    if cmd == "botpersona" then
        if player:GetGMRank() < 1 then return end
        local bot = targetBot(player)
        if not bot then
            player:SendBroadcastMessage(PREFIX .. "Target a bot first.")
            return false
        end
        local args = {}
        for word in rest:gmatch("%S+") do args[#args + 1] = word:lower() end
        local ok
        if args[1] == "random" or args[1] == "reset" then
            ok = bot:SetBotPersonality(args[1])
        elseif #args == 4 then
            ok = bot:SetBotPersonality(args[1], args[2], args[3], args[4])
        end
        if not ok then
            player:SendBroadcastMessage(PREFIX .. "Usage: .botpersona <quiet|normal|chatty> <cautious|steady|brave> " ..
                "<cheerful|easygoing|grumpy> <joker|foodie|loremaster|competitor|superstitious|explorer|penny-pincher|gear-lover|night_owl|poet>" ..
                "  or  .botpersona random | reset")
            return false
        end
        player:SendBroadcastMessage(PREFIX .. bot:GetName() .. " is now: " .. personaText(bot))
        return false
    end
end)
