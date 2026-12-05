--[[
  NikoCraft Vigor - hold Shift to sprint (docs/VIGOR.md).

  Hold Shift while you run and you sprint: faster, on your Vigor - the bar under your player frame (NikoCraftBars).
  Run it dry and you are Winded for a moment. Sprinting at an enemy and attacking it from out of reach lunges you in
  (your first hit lands harder); a Tumble while sprinting dives further. Both cost Vigor.

  The game can't bind Shift on its own, so this addon watches it and tells the server ("NCVG" addon messages to
  yourself: "1" down, "0" up). Typing in a chat box doesn't count.

  Shift+1 ... Shift+= normally switch action bar pages; while you sprint you want your abilities, so they fire the
  action bar's buttons 1-12 instead (only where you haven't bound those keys to something of your own). The other
  ways to switch pages - Shift+mouse wheel, the arrows beside the bar - still work. And with Shift held your movement
  keys and jump do what they do without it (to the game Shift+Space is a key of its own - the battleground scoreboard by
  default: no jump while sprinting. It jumps now while this addon runs; nothing of yours is changed).

  An ability that says "Out of range" while you hold Shift asks the server for a lunge at your target (it checks you
  are really sprinting, close enough and have the Vigor). Tumble pressed while it is cooling down ("not ready yet")
  asks for a second Tumble for Vigor ("T"; once a cooldown).

  /ncvigor - what it does, and your Vigor.
]]

local PREFIX = "NCVG"
local KEYS = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-", "=" }
local VIGOR = 2               -- the Focus power: a player's Vigor
local TUMBLE = 111014         -- Tumble (pressed while it cools down: a second one for Vigor)
local TRY_WINDOW = 0.4        -- seconds from pressing Tumble to its "not ready yet"

NikoCraftVigor = NikoCraftVigor or {}
local V = NikoCraftVigor
V.held = false
V.bound = false

local function Send(body)
    SendAddonMessage(PREFIX, body, "WHISPER", UnitName("player"))
end

local frame = CreateFrame("Frame", "NikoCraftVigorFrame", UIParent)
V.tumbleTry = 0

-- Tumble pressed (an action button, a macro, the spell book): remembered, so its "not ready yet" asks for a second one
local function TumbleName()
    return GetSpellInfo and GetSpellInfo(TUMBLE) or "Tumble"
end
function V.IsTumbleAction(slot)
    local kind, id, _, spellID = GetActionInfo(slot)
    if kind ~= "spell" then
        return false
    end
    if spellID == TUMBLE or id == TUMBLE then
        return true
    end
    return id and GetSpellName and GetSpellName(id, BOOKTYPE_SPELL or "spell") == TumbleName()
end
hooksecurefunc("UseAction", function(slot)
    if V.IsTumbleAction(slot) then
        V.tumbleTry = GetTime()
    end
end)
hooksecurefunc("CastSpellByName", function(name)
    if type(name) == "string" and name:lower():find(TumbleName():lower(), 1, true) then
        V.tumbleTry = GetTime()
    end
end)

-- what a key does on its own, it does with Shift held too (Shift is the sprint): moving, turning, strafing, jumping
-- (Shift+Space was "Shift+Space" to the game - not bound, so no jump while sprinting)
local MOVES = { MOVEFORWARD = true, MOVEBACKWARD = true, TURNLEFT = true, TURNRIGHT = true, STRAFELEFT = true,
    STRAFERIGHT = true, JUMP = true, TOGGLEAUTORUN = true, SITORSTAND = true, TOGGLERUN = true, MOVEANDSTEER = true }

-- the game's own default for a Shift combination a move needs (not one you bound): it gives way. Shift+Space is the
-- battleground scoreboard by default - so Shift+Space opened that instead of jumping (found 2026-11-30)
local GAME_DEFAULTS = { ["SHIFT-SPACE"] = "TOGGLEWORLDSTATESCORES" }

local function Modified(key)
    return key:match("^SHIFT%-") or key:match("^CTRL%-") or key:match("^ALT%-")
end

-- the Shift combinations this addon would like: Shift+number your action bar's buttons, Shift+a movement key its move
function V.Candidates()
    local wanted = {}
    for i, key in ipairs(KEYS) do
        wanted["SHIFT-" .. key] = "ACTIONBUTTON" .. i
    end
    for i = 1, (GetNumBindings and GetNumBindings() or 0) do
        local command, key1, key2 = GetBinding(i)
        if command and MOVES[command] then
            for _, key in ipairs({ key1 or "", key2 or "" }) do
                if key ~= "" and not Modified(key) and not wanted["SHIFT-" .. key] then
                    wanted["SHIFT-" .. key] = command
                end
            end
        end
    end
    return wanted
end

-- set where the combination is free (or still switches action bar pages) - never over one you bound yourself
-- (setting them fires UPDATE_BINDINGS again: nothing changed - nothing done, or it would go round forever)
function V.Bind()
    if InCombatLockdown() then
        V.pending = true
        return
    end
    V.pending = false
    local wanted, same = {}, V.bound
    for combo, command in pairs(V.Candidates()) do
        local action = GetBindingAction(combo) or ""
        local ours = V.current and V.current[combo]
        if action == "" or (command:match("^ACTIONBUTTON") and action:match("^ACTIONPAGE")) or (ours and action == command) or
            (GAME_DEFAULTS[combo] and action == GAME_DEFAULTS[combo]) then
            wanted[combo] = command
        end
    end
    for combo, command in pairs(wanted) do
        if not V.current or V.current[combo] ~= command then
            same = false
        end
    end
    for combo in pairs(V.current or {}) do
        if not wanted[combo] then
            same = false
        end
    end
    if same then
        return
    end
    ClearOverrideBindings(frame)
    for combo, command in pairs(wanted) do
        SetOverrideBinding(frame, false, combo, command)
    end
    V.current = wanted
    V.bound = true
end

-- Shift, watched every frame (not while typing)
frame:SetScript("OnUpdate", function()
    local down = IsShiftKeyDown() and not GetCurrentKeyBoardFocus()
    if down and not V.held then
        V.held = true
        Send("1")
    elseif not down and V.held then
        V.held = false
        Send("0")
    end
end)

frame:RegisterEvent("PLAYER_ENTERING_WORLD")
frame:RegisterEvent("PLAYER_REGEN_ENABLED")
frame:RegisterEvent("UPDATE_BINDINGS")
frame:RegisterEvent("UI_ERROR_MESSAGE")
frame:SetScript("OnEvent", function(_, event, msg)
    if event == "PLAYER_ENTERING_WORLD" then
        V.held = false
        Send("0")
        V.Bind()
    elseif event == "PLAYER_REGEN_ENABLED" then
        if V.pending then
            V.Bind()
        end
    elseif event == "UPDATE_BINDINGS" then
        if V.bound then
            V.Bind()
        end
    elseif event == "UI_ERROR_MESSAGE" and (msg == ERR_SPELL_COOLDOWN or msg == ERR_ABILITY_COOLDOWN) then
        -- Tumble pressed while it cools down: a second Tumble for Vigor (the server decides)
        if GetTime() - V.tumbleTry < TRY_WINDOW then
            V.tumbleTry = 0
            Send("T")
        end
    elseif event == "UI_ERROR_MESSAGE" then
        -- an attack out of reach while you sprint: a lunge (the server decides)
        if V.held and (msg == SPELL_FAILED_OUT_OF_RANGE or msg == ERR_OUT_OF_RANGE) and UnitExists("target") and
            UnitCanAttack("player", "target") and not UnitIsDead("target") then
            Send("L")
        end
    end
end)

SLASH_NCVIGOR1 = "/ncvigor"
SlashCmdList["NCVIGOR"] = function()
    DEFAULT_CHAT_FRAME:AddMessage(string.format("|cffffd200NikoCraft Vigor:|r hold Shift while you run to sprint. " ..
        "Vigor %d / %d. Sprint at an enemy and attack from out of reach to lunge in; Tumble while sprinting to dive. " ..
        "Shift+1 to Shift+= fire your action bar's buttons.", UnitPower("player", VIGOR) or 0, UnitPowerMax("player", VIGOR) or 0))
end
