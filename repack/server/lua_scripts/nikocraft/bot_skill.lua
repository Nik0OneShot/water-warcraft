--[[
    NikoCraft: .botskill - check or change bot skill in-game (GM accounts only).

      .botskill            show the targeted bot's skill (rank, %, and experience for hired bots)
      .botskill 1|2|3      make it casual / veteran / gladiator until it despawns
      .botskill 0          back to its normal skill
      .botskill xp <n>     set a hired bot's saved experience (15000 = gladiator by default)
      .botskill all        list every bot within 60 yards

    Hired bots start casual and grow with you (skill progression); roaming, battleground and
    Dungeon Finder bots roll casual / veteran / gladiator. See README.md (Skill & progression) and
    npcbots.conf (NpcBot.NikoCraft.Skill.*). Delete this file if you don't want the command.
]]

local PREFIX = "|cffff8000[botskill]|r "
local RANK_COLORS = { Casual = "9d9d9d", Seasoned = "ffffff", Veteran = "1eff00", Elite = "0070dd", Gladiator = "a335ee" }

local function describe(bot)
    if bot:GetBotSkill() == 0 then
        return "|cffffffffskill tiers are off|r"
    end
    local rank = bot:GetBotSkillRank()
    return string.format("|cff%s%s|r (%d%%)", RANK_COLORS[rank] or "ffffff", rank, bot:GetBotSkillProgress())
end

local function details(bot)
    local owner = bot:GetBotOwner()
    if owner and not bot:IsTempBot() and not bot:IsWandererBot() then
        return string.format(" - hired, %d experience", math.floor(bot:GetBotExperience()))
    elseif bot:IsWandererBot() then
        return " - generated"
    end
    return ""
end

local function listNearby(player)
    local counts, lines, total = {}, {}, 0
    for _, creature in ipairs(player:GetCreaturesInRange(60) or {}) do
        if creature:IsNPCBot() then
            total = total + 1
            local rank = creature:GetBotSkillRank()
            counts[rank] = (counts[rank] or 0) + 1
            if #lines < 15 then
                lines[#lines + 1] = "  " .. creature:GetName() .. ": " .. describe(creature)
            end
        end
    end
    if total == 0 then
        player:SendBroadcastMessage(PREFIX .. "No bots within 60 yards.")
        return
    end
    player:SendBroadcastMessage(string.format("%s%d bots nearby: %d casual, %d seasoned, %d veteran, %d elite, %d gladiator",
        PREFIX, total, counts.Casual or 0, counts.Seasoned or 0, counts.Veteran or 0, counts.Elite or 0, counts.Gladiator or 0))
    for _, line in ipairs(lines) do
        player:SendBroadcastMessage(line)
    end
end

RegisterPlayerEvent(42, function(event, player, command) -- PLAYER_EVENT_ON_COMMAND
    if not player then
        return
    end
    local cmd, arg, arg2 = command:match("^[%.!]?(%S+)%s*(%S*)%s*(%S*)")
    if not cmd or cmd:lower() ~= "botskill" or player:GetGMRank() < 1 then
        return -- not ours (non-GMs get the normal "no such command")
    end

    if arg:lower() == "all" then
        listNearby(player)
        return false
    end

    local target = player:GetSelection()
    local bot = target and target:ToCreature()
    if not bot or not bot:IsNPCBot() then
        player:SendBroadcastMessage(PREFIX .. "Target a bot first, or use .botskill all")
        return false
    end

    if arg:lower() == "xp" then
        local xp = tonumber(arg2)
        if not xp or not bot:SetBotExperience(xp) then
            player:SendBroadcastMessage(PREFIX .. "Usage: .botskill xp <experience>  (hired bots only)")
            return false
        end
    elseif arg ~= "" then
        local tier = tonumber(arg)
        if not tier or not bot:SetBotSkill(tier) then
            player:SendBroadcastMessage(PREFIX .. "Usage: .botskill [0-3 | xp <n> | all]")
            return false
        end
    end
    player:SendBroadcastMessage(PREFIX .. bot:GetName() .. ": " .. describe(bot) .. details(bot))
    return false
end)
