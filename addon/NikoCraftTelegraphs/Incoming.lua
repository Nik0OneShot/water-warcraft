--[[
  NikoCraft Telegraphs - your fight on the screen (docs/TELEGRAPHS.md).

  An enemy's attack counts down on the game's own cast bars (each attack is a real cast with its name and icon): the
  one on your target's portrait, and the one on its nameplate. Both are the game's options (Interface > Combat > "Show
  Enemy Cast Bar"); this turns them on once - turn them off there if you'd rather (the game
  shows cast times already - no bar of our own).

  A heavy hit on you flashes the screen's edges red; a dodge, an attack tumbled through (a white flash), a guard and a
  perfect guard each get their word in the middle of the screen.

  The server's "NCTI" addon messages (sylcore nikocraft_telegraph.cpp):
    H <kind h or c>                                       a heavy hit (a Heavy Blow, a Crushing Blow) landed on you
    F <d dodged, t tumbled through, b guarded, p perfect guard>   your answer to an attack

  /ntg flash - the flashes and words on / off.
]]

local PREFIX = "NCTI"
local WORDS = {
    d = { "Dodged", 0.85, 0.85, 0.85 }, t = { "Perfect dodge!", 1, 0.85, 0.3 },
    b = { "Guarded", 0.55, 0.75, 1 }, p = { "Perfect guard!", 1, 0.85, 0.3 },
}

NCTelegraphsDB = NCTelegraphsDB or {}
local NCTG = NikoCraftTelegraphs or {}
NikoCraftTelegraphs = NCTG

local function On(key)
    return NCTelegraphsDB[key] ~= false     -- on unless turned off
end

-- ---- the game's own cast bars: on once ----------------------------------------------------------------------------
local function CastBarsOn()
    if NCTelegraphsDB.castBarsSet then
        return
    end
    NCTelegraphsDB.castBarsSet = true
    for _, cvar in ipairs({ "showTargetCastbar", "showVKeyCastbar" }) do
        pcall(SetCVar, cvar, "1")
    end
end

-- ---- the flashes and words -----------------------------------------------------------------------------------------
local edges = {}
local function Edge(point, w, h, orient, a1, a2)
    local t = UIParent:CreateTexture(nil, "BACKGROUND")
    t:SetTexture(1, 0.05, 0.05)
    t:SetPoint(point, UIParent, point, 0, 0)
    if w then t:SetWidth(w) else t:SetPoint("LEFT", UIParent, "LEFT") t:SetPoint("RIGHT", UIParent, "RIGHT") end
    if h then t:SetHeight(h) else t:SetPoint("TOP", UIParent, "TOP") t:SetPoint("BOTTOM", UIParent, "BOTTOM") end
    t:SetGradientAlpha(orient, 1, 0.05, 0.05, a1, 1, 0.05, 0.05, a2)
    t:SetAlpha(0)
    table.insert(edges, t)
end
Edge("TOP", nil, 140, "VERTICAL", 0, 0.75)
Edge("BOTTOM", nil, 140, "VERTICAL", 0.75, 0)
Edge("LEFT", 180, nil, "HORIZONTAL", 0.75, 0)
Edge("RIGHT", 180, nil, "HORIZONTAL", 0, 0.75)

local white = UIParent:CreateTexture(nil, "BACKGROUND")
white:SetAllPoints(UIParent)
white:SetTexture(1, 1, 1)
white:SetAlpha(0)

local word = UIParent:CreateFontString(nil, "OVERLAY", "GameFontNormalHuge")
word:SetPoint("CENTER", UIParent, "CENTER", 0, 110)
word:SetAlpha(0)

local edgeUntil, edgeLength, edgeStrength = 0, 1, 1
local whiteUntil, whiteLength = 0, 0.3
local wordUntil, wordLength = 0, 0.9

local function FlashEdges(kind)
    if not On("flash") then
        return
    end
    edgeLength = kind == "c" and 1.1 or 0.6
    edgeStrength = kind == "c" and 1 or 0.7
    edgeUntil = GetTime() + edgeLength
end

local function Say(code)
    local w = WORDS[code]
    if not w or not On("flash") then
        return
    end
    word:SetText(w[1])
    word:SetTextColor(w[2], w[3], w[4])
    wordUntil = GetTime() + wordLength
    if code == "t" then
        whiteUntil = GetTime() + whiteLength
    end
end

-- ---- the messages --------------------------------------------------------------------------------------------------
local function Read(msg)
    local what, rest = string.match(msg, "^(%a)\t?(.*)$")
    if what == "H" then
        FlashEdges(rest)
    elseif what == "F" then
        Say(rest)
    end
end
NCTG.ReadIncoming = Read

local events = CreateFrame("Frame")
events:RegisterEvent("CHAT_MSG_ADDON")
events:RegisterEvent("PLAYER_LOGIN")
events:SetScript("OnEvent", function(_, event, prefix, msg)
    if event == "PLAYER_LOGIN" then
        CastBarsOn()
    elseif prefix == PREFIX and msg then
        Read(msg)
    end
end)

events:SetScript("OnUpdate", function()
    local now = GetTime()
    local e = edgeUntil > now and (edgeUntil - now) / edgeLength * edgeStrength or 0
    for _, t in ipairs(edges) do
        t:SetAlpha(e)
    end
    white:SetAlpha(whiteUntil > now and (whiteUntil - now) / whiteLength * 0.35 or 0)
    if wordUntil > now then
        local f = (wordUntil - now) / wordLength
        word:SetAlpha(math.min(1, f * 2))
        word:SetPoint("CENTER", UIParent, "CENTER", 0, 110 + (1 - f) * 20)
    else
        word:SetAlpha(0)
    end
end)

-- /ntg flash (Telegraphs.lua's /ntg hands it over)
function NCTG.Toggle(arg)
    if arg ~= "flash" then
        return false
    end
    NCTelegraphsDB.flash = not On("flash")
    DEFAULT_CHAT_FRAME:AddMessage("|cffffd200NikoCraft Telegraphs:|r the flashes and words " .. (On("flash") and "on" or "off") .. ".")
    return true
end
