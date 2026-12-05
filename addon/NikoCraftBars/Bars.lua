--[[
  NikoCraft Bars - a classless character's other resources, as part of the player frame.

  A classless character (docs/CLASSLESS.md) has mana, rage and energy at once - a Death Knight runic power too - but
  the player frame's bar shows one of them (mana, rage in a warrior stance or bear form, energy in cat form or
  stealth). The game already has a small tab under the player frame for the mana a druid in a form doesn't see
  (PlayerFrameAlternateManaBar, AlternatePowerBar.xml); the other resources get the same tab, made from the same
  template - same size, border (without the little feet at its ends, which stick out like hinges in a column),
  numbers (Interface options > Status Text) and click-to-target - and hang in a column from where the mana tab
  hangs, the main bar's resource left out. Below the Death Knight's runes and below
  totems while those show.

  Only for a classless character (the talent window's addon hears that from the server); a character with a class
  keeps the game's own tab as it was.

  A resource a classless character hasn't unlocked yet - no spell of a class that uses it (docs/CLASSLESS.md) - has
  no maximum on the server: its tab stays hidden, and so does the player frame's own bar while it would show one.
]]

local TAB_TOP = 35        -- the game's mana tab: BOTTOMLEFT (114, 23) of the player frame, 12 high
local TAB_X = 114
local TAB_STEP = 15       -- one tab under the next (the border hangs 4 below the bar)
local THROTTLE = 0.2

-- the extra tabs, in the order they hang (mana is the game's own, first). Vigor (the Focus power, docs/VIGOR.md:
-- sprinting with Shift spends it) is every character's - a Death Knight's and a character with a class's too - last
local EXTRAS = {
    { name = "ENERGY", index = 3 },
    { name = "RAGE", index = 1 },
    { name = "RUNIC_POWER", index = 6, deathKnight = true },
    { name = "FOCUS", index = 2, vigor = true },
}

local tabs = {}
local stockMana = PlayerFrameAlternateManaBar
local moved = false       -- the game's mana tab was put in the column (and must go back for a character with a class)

-- The tab's border (UI-CharacterFrame-GroupIndicator, 128 x 16, drawn upside down) has little feet at both ends
-- where it meets the frame above it. In a column of tabs they stick out as hinges: draw only texels 8 - 83, its
-- sides and edge, at the game's scale (97 pixels for its 85 texels), the sides still around the 78 pixel bar.
local TEXEL = 97 / 85
local STOCK = { left = 0.0234375, right = 0.6875, width = 97, x = -10 }
local TRIMMED = { left = 8 / 128, right = 84 / 128, width = 76 * TEXEL, x = (8 - (3 + 10 / TEXEL)) * TEXEL }

local function Border(bar, look)
    local border = bar and bar:GetName() and _G[bar:GetName() .. "Border"]
    if not border then
        return
    end
    border:SetTexCoord(look.left, look.right, 1.0, 0.0)
    border:SetWidth(look.width)
    border:ClearAllPoints()
    border:SetPoint("TOPLEFT", bar, "TOPLEFT", look.x, 0)
end

local function MakeTab(p)
    local bar = CreateFrame("StatusBar", "NCBars" .. p.name .. "Bar", PlayerFrame, "AlternatePowerBarTemplate")
    -- the template set itself up for mana: make it this resource's tab
    bar.powerName = p.name
    bar.powerIndex = p.index
    bar.deathKnight = p.deathKnight
    local color = PowerBarColor and PowerBarColor[p.name]
    if color then
        bar:SetStatusBarColor(color.r, color.g, color.b)
    end
    bar:UnregisterAllEvents()
    bar:RegisterEvent("CVAR_UPDATE")         -- Status Text on / off, like every bar of the player frame
    bar:SetScript("OnEvent", function(self, event, ...)
        if TextStatusBar_OnEvent then
            TextStatusBar_OnEvent(self, event, ...)
        end
    end)
    Border(bar, TRIMMED)
    if p.vigor then
        bar.vigor = true
        bar:EnableMouse(true)
        bar:SetScript("OnEnter", function(self)
            GameTooltip_SetDefaultAnchor(GameTooltip, self)
            GameTooltip:SetText("Vigor")
            GameTooltip:AddLine(string.format("%d / %d", UnitPower("player", self.powerIndex) or 0, UnitPowerMax("player", self.powerIndex) or 0), 1, 1, 1)
            GameTooltip:AddLine("Hold Shift while you run to sprint. Sprinting, a lunge (sprint at an enemy and attack from out of reach) and a dive (Tumble while sprinting) spend it; it comes back when you ease off - faster eating, drinking or Well Fed. Run dry and you are Winded.", nil, nil, nil, true)
            GameTooltip:Show()
        end)
        bar:SetScript("OnLeave", function() GameTooltip:Hide() end)
    end
    bar:Hide()
    return bar
end

for i, p in ipairs(EXTRAS) do
    tabs[i] = MakeTab(p)
end

local function Classless()
    local nct = NikoCraftTalents
    return nct and nct.CL and nct.CL.on
end

-- where the column starts, in the player frame's units above its bottom edge: under the runes and the totems
local function ColumnTop()
    local top = TAB_TOP
    local bottom = PlayerFrame:GetBottom()
    local scale = PlayerFrame:GetEffectiveScale()
    if not bottom or not scale or scale == 0 then
        return top
    end
    for _, f in ipairs({ RuneFrame, TotemFrame }) do
        if f and f:IsShown() and f:GetBottom() then
            local below = (f:GetBottom() * f:GetEffectiveScale() - bottom * scale) / scale - 2
            if below < top then
                top = below
            end
        end
    end
    return top
end

local function Place(bar, slot, top)
    bar:ClearAllPoints()
    bar:SetPoint("TOPLEFT", PlayerFrame, "BOTTOMLEFT", TAB_X, top - (slot - 1) * TAB_STEP)
end

-- the pet frame hangs where the column does (TOPLEFT 80, -60 of the player frame): below the column while tabs show.
-- It is a protected frame - moved out of combat only (the first update after a fight puts it right)
local PET_X, PET_Y = 80, -60
local function PlacePet(slots, top)
    if not PetFrame or InCombatLockdown() then
        return
    end
    local y = PET_Y
    if slots > 0 then
        local height = PlayerFrame:GetHeight() or 100
        local columnBottom = -(height - top) - (slots - 1) * TAB_STEP - 12 - 4    -- the last tab and its border
        y = math.min(PET_Y, columnBottom - 2)
    end
    if PetFrame.nikoCraftY ~= y then
        PetFrame:ClearAllPoints()
        PetFrame:SetPoint("TOPLEFT", PlayerFrame, "TOPLEFT", PET_X, y)
        PetFrame.nikoCraftY = y
    end
end

-- the player frame's own bar: hidden while its resource has no maximum (not unlocked yet)
local function MainBar(shown)
    local alpha = shown and 1 or 0
    if PlayerFrameManaBar and PlayerFrameManaBar:GetAlpha() ~= alpha then
        PlayerFrameManaBar:SetAlpha(alpha)
        if PlayerFrameManaBarText then
            PlayerFrameManaBarText:SetAlpha(alpha)
        end
    end
end

local function Update()
    local active = Classless() and PlayerFrame.unit == "player"
    if not active then
        MainBar(true)
        if moved and stockMana then
            stockMana:ClearAllPoints()
            stockMana:SetPoint("BOTTOMLEFT", PlayerFrame, "BOTTOMLEFT", TAB_X, 23)
            Border(stockMana, STOCK)
            moved = false
        end
        -- a character with a class (a Death Knight): only the Vigor tab, under the game's own mana tab if that shows
        local slots, top = 0, ColumnTop()
        for _, bar in ipairs(tabs) do
            local max = bar.vigor and PlayerFrame.unit == "player" and (UnitPowerMax("player", bar.powerIndex) or 0) or 0
            if max > 0 then
                slots = (stockMana and stockMana:IsShown()) and 2 or 1
                bar:SetMinMaxValues(0, max)
                bar:SetValue(UnitPower("player", bar.powerIndex) or 0)
                Place(bar, slots, top)
                bar:Show()
            else
                bar:Hide()
            end
        end
        if slots > 0 or (PetFrame and PetFrame.nikoCraftY) then
            PlacePet(slots, top)
        end
        return
    end

    local display = UnitPowerType("player")
    local _, class = UnitClass("player")
    MainBar((UnitPowerMax("player", display) or 0) > 0)
    local top = ColumnTop()
    local slot = 0

    -- mana: the game's own tab (it shows itself when the main bar shows something else)
    if stockMana then
        if display ~= 0 and (UnitPowerMax("player", 0) or 0) > 0 then
            slot = slot + 1
            Place(stockMana, slot, top)
            if not moved then
                Border(stockMana, TRIMMED)
                moved = true
            end
            stockMana:Show()
        else
            stockMana:Hide()
        end
    end

    for _, bar in ipairs(tabs) do
        local max = UnitPowerMax("player", bar.powerIndex) or 0
        local wanted = bar.powerIndex ~= display and max > 0 and (not bar.deathKnight or class == "DEATHKNIGHT")
        if wanted then
            slot = slot + 1
            bar:SetMinMaxValues(0, max)
            bar:SetValue(UnitPower("player", bar.powerIndex) or 0)
            Place(bar, slot, top)
            bar:Show()
        else
            bar:Hide()
        end
    end
    PlacePet(slot, top)
end

-- the template's own OnUpdate keeps each tab's value current; this places and shows them
local ticker = CreateFrame("Frame")
local elapsed = 0
ticker:SetScript("OnUpdate", function(_, dt)
    elapsed = elapsed + dt
    if elapsed >= THROTTLE then
        elapsed = 0
        Update()
    end
end)

ticker:RegisterEvent("ADDON_LOADED")
ticker:SetScript("OnEvent", function(_, event, name)
    if event == "ADDON_LOADED" and name == "NikoCraftBars" then
        NCBarsDB = NCBarsDB or {}
        NCBarsDB.point = nil -- version 1 could be dragged; the tabs belong to the player frame now
    end
end)

SLASH_NCBARS1 = "/ncbars"
SlashCmdList["NCBARS"] = function()
    print("|cffffd200NikoCraft Bars:|r a classless character's mana, rage and energy hang under the player frame like the game's own mana tab - the one the main bar shows is left out. Interface options > Status Text shows their numbers.")
end
