--[[
  NikoCraft Guard - the tank's guard (docs/TANKING.md).

  Hold the Guard key (Key Bindings > NikoCraft Guard; mouse button 4 unless you bound it elsewhere) and you guard: with
  a shield or in Bear Form you block, as a Death Knight, with Blade Wall or in Evasive Guard you parry - any telegraphed
  attack from an enemy in front of you, which then does nothing. The guard bar holds the damage you can block; let go
  and it refills; emptied, the hit gets through and the guard is broken for a few seconds. Raised just before a hit
  lands (a quarter second): a perfect block - it costs nothing.

  The key goes to the server as "NCGD" addon messages ("1" down, "0" up, "?" tell me all) - the server reads the key
  the moment its packet arrives, and the bar shows you guarding the moment you press; the server answers while the
  guard changes: "fill%\tbroken ms\tguarding\tguard\tperfect blocks\tbreaks" - guard 0 none, 1 block, 2 parry.

  /ncguard - where the key is and what your guard is.
]]

local PREFIX = "NCGD"
local KINDS = { [0] = "No guard", [1] = "Block", [2] = "Parry" }
local NO_GUARD = "No guard: hold a shield, take Bear Form, or parry as a Death Knight, with Blade Wall or in Evasive Guard"
local FLASH = 0.45              -- seconds a perfect block's gold (or a break's red) shows

NCGuardDB = NCGuardDB or {}
NikoCraftGuard = NikoCraftGuard or {}
local G = NikoCraftGuard
G.held = false
G.state = { pct = 100, broken = 0, guarding = false, kind = 0, perfects = 0, breaks = 0 }
G.flash = 0                     -- seconds of flash left
G.flashGold = true
G.brokenAt = 0                  -- when the broken time was told (GetTime)
G.noGuardUntil = 0

BINDING_HEADER_NIKOCRAFTGUARD = "NikoCraft Guard"
BINDING_NAME_NIKOCRAFT_GUARD = "Guard (hold)"

local function Send(body)
    SendAddonMessage(PREFIX, body, "WHISPER", UnitName("player"))
end

-- the bar: over the action bar, in the middle
local frame = CreateFrame("Frame", "NikoCraftGuardFrame", UIParent)
frame:SetWidth(180)
frame:SetHeight(14)
frame:SetPoint("BOTTOM", UIParent, "BOTTOM", 0, 150)
frame:SetBackdrop({ bgFile = "Interface\\Tooltips\\UI-Tooltip-Background", edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
    tile = true, tileSize = 8, edgeSize = 10, insets = { left = 2, right = 2, top = 2, bottom = 2 } })
frame:SetBackdropColor(0, 0, 0, 0.6)
local bar = CreateFrame("StatusBar", nil, frame)
bar:SetPoint("TOPLEFT", frame, "TOPLEFT", 3, -3)
bar:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", -3, 3)
bar:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar")
bar:SetMinMaxValues(0, 100)
bar:SetValue(100)
local label = frame:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
label:SetPoint("CENTER", frame, "CENTER", 0, 0)
local note = frame:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
note:SetPoint("BOTTOM", frame, "TOP", 0, 3)
frame:Hide()
G.frame, G.bar, G.label, G.note = frame, bar, label, note

function G.BrokenLeft()
    local s = G.state
    if s.broken <= 0 then
        return 0
    end
    return math.max(0, s.broken / 1000 - (GetTime() - G.brokenAt))
end

function G.Draw()
    local s = G.state
    local now = GetTime()
    if now < G.noGuardUntil then
        note:SetText(NO_GUARD)
    else
        note:SetText("")
    end
    local brokenLeft = G.BrokenLeft()
    -- guarding as you press, not when the server's answer comes back: the key held, a guard to have, not broken, no
    -- cast bar (the server lowers it for one too)
    local guarding = G.held and s.kind ~= 0 and brokenLeft <= 0 and not (UnitCastingInfo("player") or UnitChannelInfo("player"))
    local show = s.kind ~= 0 and (G.held or guarding or s.pct < 100 or brokenLeft > 0 or G.flash > 0 or UnitAffectingCombat("player"))
    if not show and now >= G.noGuardUntil then
        frame:Hide()
        return
    end
    frame:Show()
    bar:SetValue(s.pct)
    if G.flash > 0 then
        if G.flashGold then bar:SetStatusBarColor(1, 0.82, 0.1) else bar:SetStatusBarColor(1, 0.1, 0.1) end
    elseif brokenLeft > 0 then
        bar:SetStatusBarColor(0.5, 0.15, 0.15)
    elseif guarding then
        bar:SetStatusBarColor(0.55, 0.8, 1)
    else
        bar:SetStatusBarColor(0.35, 0.5, 0.7)
    end
    if s.kind == 0 then
        label:SetText("")
    elseif brokenLeft > 0 then
        label:SetText(string.format("Guard broken %.1f", brokenLeft))
    else
        label:SetText(KINDS[s.kind] .. (guarding and " - guarding" or ""))
    end
end

-- the key (Bindings.xml): down and up
function NikoCraftGuard_Key(keystate)
    local down = keystate == "down"
    if down == G.held then
        return
    end
    G.held = down
    Send(down and "1" or "0")
    if down and G.state.kind == 0 then
        G.noGuardUntil = GetTime() + 2.5
    end
    G.Draw()
end

-- a message from the server
function G.Read(msg)
    local pct, broken, guarding, kind, perfects, breaks = string.match(msg, "^(%d+)\t(%d+)\t(%d)\t(%d)\t(%d+)\t(%d+)$")
    if not pct then
        return
    end
    local s = G.state
    perfects, breaks = tonumber(perfects), tonumber(breaks)
    if perfects > s.perfects then
        G.flash, G.flashGold = FLASH, true
    elseif breaks > s.breaks then
        G.flash, G.flashGold = FLASH, false
    end
    s.pct, s.broken, s.guarding, s.kind = tonumber(pct), tonumber(broken), guarding == "1", tonumber(kind)
    s.perfects, s.breaks = perfects, breaks
    G.brokenAt = GetTime()
    G.Draw()
end

-- mouse button 4 unless you've bound the guard (or that button) to something yourself - once
function G.DefaultBinding()
    if NCGuardDB.bound or GetBindingKey("NIKOCRAFT_GUARD") then
        NCGuardDB.bound = true
        return
    end
    local action = GetBindingAction("BUTTON4")
    if action == nil or action == "" then
        SetBinding("BUTTON4", "NIKOCRAFT_GUARD")
        SaveBindings(GetCurrentBindingSet())
    end
    NCGuardDB.bound = true
end

local events = CreateFrame("Frame")
events:RegisterEvent("CHAT_MSG_ADDON")
events:RegisterEvent("PLAYER_ENTERING_WORLD")
events:RegisterEvent("PLAYER_REGEN_DISABLED")
events:RegisterEvent("PLAYER_REGEN_ENABLED")
events:SetScript("OnEvent", function(_, event, prefix, msg)
    if event == "CHAT_MSG_ADDON" then
        if prefix == PREFIX and msg then
            G.Read(msg)
        end
    elseif event == "PLAYER_ENTERING_WORLD" then
        G.DefaultBinding()
        -- the key let go, always: after a /reload this side forgets it was held, and a guard the server still thinks
        -- held stops every auto-attack swing
        G.held = false
        Send("0")
        Send("?")
        G.Draw()
    else
        G.Draw()
    end
end)

-- between messages: the flash fades, the broken count runs down, and a guard on mouse button 4 let go while the game
-- missed it (the window lost the mouse) comes down
events:SetScript("OnUpdate", function(_, elapsed)
    local drawn = false
    if G.flash > 0 then
        G.flash = math.max(0, G.flash - elapsed)
        drawn = true
    end
    if G.state.broken > 0 then
        drawn = true
    end
    if G.noGuardUntil > 0 then
        drawn = true                -- the "no guard" note, until its time is up (then once more, to clear it)
        if GetTime() >= G.noGuardUntil then
            G.noGuardUntil = 0
        end
    end
    if G.held and GetBindingKey("NIKOCRAFT_GUARD") == "BUTTON4" and not IsMouseButtonDown("Button4") then
        NikoCraftGuard_Key("up")
        return
    end
    if drawn then
        G.Draw()
    end
end)

SLASH_NCGUARD1 = "/ncguard"
SlashCmdList["NCGUARD"] = function()
    local key = GetBindingKey("NIKOCRAFT_GUARD")
    DEFAULT_CHAT_FRAME:AddMessage("|cffffd200NikoCraft Guard:|r " .. (key and ("hold " .. key) or "not bound (Key Bindings > NikoCraft Guard)") ..
        " to guard. Your guard: " .. (G.state.kind == 0 and NO_GUARD or KINDS[G.state.kind]) .. ".")
end
