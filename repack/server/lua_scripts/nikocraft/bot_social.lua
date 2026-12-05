--[[
    NikoCraft example: small social touches using the NPCBots Lua API.
    Edit freely and apply with `.reload eluna` in-game. Delete the file to turn it off.

    - /hello, /bow, /cheer, /thank or /dance at any bot and it reacts
      (wave, salute, bonk, stand and tickle are NPCBots' own commands, so they are left alone)
    - hired bots whisper you when hired and say goodbye when dismissed (handled by companions/ when it is loaded)
]]

local TEXT_EMOTE = { BOW = 17, CHEER = 21, DANCE = 34, HELLO = 55, THANK = 97 }
local EMOTE      = { BOW = 2, WAVE = 3, CHEER = 4 }
local EMOTE_STATE_DANCE = 10

local greetings = { "Hello, %s!", "Well met, %s.", "Hey there, %s!", "Greetings, %s." }

local function pick(list)
    return list[math.random(#list)]
end

RegisterBotEvent(BotEvents.ON_RECEIVE_EMOTE, function(event, bot, player, textEmote)
    local name = player:GetName()
    if textEmote == TEXT_EMOTE.HELLO then
        bot:PerformEmote(EMOTE.WAVE)
        bot:BotSay(string.format(pick(greetings), name), player)
    elseif textEmote == TEXT_EMOTE.BOW then
        bot:PerformEmote(EMOTE.BOW)
    elseif textEmote == TEXT_EMOTE.CHEER then
        bot:PerformEmote(EMOTE.CHEER)
    elseif textEmote == TEXT_EMOTE.THANK then
        bot:BotSay("Anytime, " .. name .. ".", player)
    elseif textEmote == TEXT_EMOTE.DANCE then
        bot:EmoteState(EMOTE_STATE_DANCE)
        -- stop dancing after 10 seconds
        bot:RegisterEvent(function(eventId, delay, repeats, self) self:EmoteState(0) end, 10000, 1)
    end
end)

RegisterBotEvent(BotEvents.ON_HIRE, function(event, player, bot)
    if NikoCompanions and NikoCompanions.Enabled then return end -- companions/ greets with personality
    bot:BotWhisper("Ready when you are, " .. player:GetName() .. ".", player)
end)

RegisterBotEvent(BotEvents.ON_DISMISS, function(event, player, bot, removeType)
    if NikoCompanions and NikoCompanions.Enabled then return end -- companions/ says goodbye with personality
    if removeType == BotRemoveType.DISMISS then
        bot:BotSay("Farewell, " .. player:GetName() .. ". Call on me again sometime.", player)
    end
end)
