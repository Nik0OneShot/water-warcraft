--[[
  NikoCraft Talents - the wide talent window.

  Every talent tree of your class side by side in one window, each drawn from its own layout (tier, column) - the
  grid grows with the data instead of being a fixed 4 x 11, so wider trees fit later. Dual spec, preview mode,
  hunter pet talents and the glyph page are all here; N and the talent button open it instead of the standard
  window. A classless character picks a class in a row of buttons and sees its three trees (points in any of them
  open the rows of all three), and has a Perks tab (Perks.lua) for its perk points - drawn as talent trees too.

    left-click      a point (a preview point in preview mode)     right-click   take a preview point back
    shift-click     link the talent in chat                       ctrl + wheel  make the window bigger / smaller
    mouse wheel     scroll, when the trees don't fit the screen  shift + wheel scroll sideways

    /nct             open / close                    /nct classic | wide   which window N opens
    /nct reset       position and size back to normal
]]

local NCT = NikoCraftTalents
local Source = NCT.Source

-- ---- layout ------------------------------------------------------------------------------------
local CELL = 46           -- grid step
local BUTTON = 37         -- a talent button (the game's own talent button template)
local SLOT = 52           -- the round slot drawn behind it
local TREE_PAD = 12       -- inside a tree, around the grid
local TREE_HEADER = 30    -- tree icon, name and points above the grid
local TREE_GAP = 8        -- between trees
local MARGIN = 14         -- window border to the trees
local TOP = 60            -- title and the spec bar
local CLASS_ROW = 26      -- a classless character's row of class buttons under the spec bar
local CLASSLESS_MIN_WIDTH = 720
local BOTTOM = 56         -- points, preview, buttons and the hint line
local MIN_COLUMNS = 4
local MIN_WIDTH = 660     -- room for the spec bar and the footer
local LINE = 4            -- prerequisite line thickness
local GOLD = { 1, 0.82, 0 }
local GRAY = { 0.4, 0.4, 0.4 }

local db = {}             -- NCTalentsDB once loaded: classic (bool), scale, point
local state = { pet = false, group = nil, mode = "talents" }
local view                -- what is drawn now (Source:Read)
local topH = TOP          -- the header's height for the view drawn now

local SPEC_NAMES = { TALENT_SPEC_PRIMARY or "Primary", TALENT_SPEC_SECONDARY or "Secondary" }

-- ---- small helpers -----------------------------------------------------------------------------
local function Size(f, w, h)
    f:SetWidth(w)
    f:SetHeight(h)
end

local function Tip(owner, text)
    owner:SetScript("OnEnter", function(self)
        GameTooltip:SetOwner(self, "ANCHOR_TOP")
        GameTooltip:SetText(text, nil, nil, nil, nil, true)
        GameTooltip:Show()
    end)
    owner:SetScript("OnLeave", GameTooltip_Hide)
end

local function MakeButton(parent, text, width, onClick, tip)
    local b = CreateFrame("Button", nil, parent, "UIPanelButtonTemplate")
    Size(b, width, 20)
    b:SetText(text)
    b:SetScript("OnClick", onClick)
    if tip then
        Tip(b, tip)
    end
    return b
end

-- ---- the window --------------------------------------------------------------------------------
local frame = CreateFrame("Frame", "NCTalentsFrame", UIParent)
frame:Hide()
frame:SetFrameStrata("HIGH")
frame:SetToplevel(true)
frame:EnableMouse(true)
frame:SetMovable(true)
frame:SetClampedToScreen(true)
frame:RegisterForDrag("LeftButton")
frame:SetBackdrop({
    bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background",
    edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Border",
    tile = true, tileSize = 32, edgeSize = 32,
    insets = { left = 11, right = 12, top = 12, bottom = 11 },
})
tinsert(UISpecialFrames, "NCTalentsFrame")
NCT.frame = frame

local function SavePosition()
    local point, _, relativePoint, x, y = frame:GetPoint()
    db.point = { point, relativePoint, x, y }
end

local function RestorePosition()
    frame:ClearAllPoints()
    if db.point then
        frame:SetPoint(db.point[1], UIParent, db.point[2], db.point[3], db.point[4])
    else
        frame:SetPoint("CENTER", UIParent, "CENTER", 0, 20)
    end
end

frame:SetScript("OnDragStart", frame.StartMoving)
frame:SetScript("OnDragStop", function(self)
    self:StopMovingOrSizing()
    SavePosition()
end)

local title = frame:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
title:SetPoint("TOP", 0, -15)

local close = CreateFrame("Button", nil, frame, "UIPanelCloseButton")
close:SetPoint("TOPRIGHT", -6, -6)

-- spec bar: Primary / Secondary, Pet, Activate, Glyphs
local specButtons = {}
for g = 1, 2 do
    specButtons[g] = MakeButton(frame, SPEC_NAMES[g], 130, function()
        state.pet = false
        state.group = g
        NCT.Refresh()
    end)
end
local petButton = MakeButton(frame, PET or "Pet", 70, function()
    state.pet = true
    state.group = select(2, Source:Groups(true))
    NCT.Refresh()
end, "Your pet's talents")
local activateButton = MakeButton(frame, TALENT_SPEC_ACTIVATE or "Activate", 160, function()
    if view and not view.pet then
        Source:Activate(view.group)
    end
end, "Switch to this talent spec")
local glyphButton = MakeButton(frame, GLYPHS or "Glyphs", 80, function()
    frame:Hide()
    TalentFrame_LoadUI()
    ToggleGlyphFrame()
end, "The glyph page (in the standard talent window)")

NCT.MakeButton = MakeButton -- Perks.lua's buttons look the same

-- a classless character's Perks tab and back
local perksButton = MakeButton(frame, "Perks", 80, function()
    state.mode = (state.mode == "perks") and "talents" or "perks"
    if state.mode == "perks" and NCT.Perks then
        NCT.Perks.Request()
    end
    NCT.Refresh()
end, "Perk points: attributes, Willpower, weapons, defense, resources, professions")
perksButton:Hide()

-- a classless character's class buttons (made as needed)
local classButtons = {}
local function ClassButton(n)
    if classButtons[n] then
        return classButtons[n]
    end
    local b = MakeButton(frame, "", 70, function(self)
        Source:SelectClass(self.classIndex)
        NCT.Refresh()
    end)
    b:GetFontString():SetFontObject(GameFontNormalSmall)
    b:SetScript("OnEnter", function(self)
        GameTooltip:SetOwner(self, "ANCHOR_TOP")
        GameTooltip:SetText(self.tip or "", nil, nil, nil, nil, true)
        GameTooltip:Show()
    end)
    b:SetScript("OnLeave", GameTooltip_Hide)
    classButtons[n] = b
    return b
end

-- the trees: a scroll frame, in case they are wider or taller than the screen
local scroll = CreateFrame("ScrollFrame", "NCTalentsScroll", frame)
scroll:SetPoint("TOP", frame, "TOP", 0, -TOP)
local content = CreateFrame("Frame", nil, scroll)
Size(content, 1, 1)
scroll:SetScrollChild(content)

local function ClampScroll()
    local maxH = math.max(0, content:GetWidth() - scroll:GetWidth())
    local maxV = math.max(0, content:GetHeight() - scroll:GetHeight())
    scroll:SetHorizontalScroll(math.min(maxH, math.max(0, scroll:GetHorizontalScroll())))
    scroll:SetVerticalScroll(math.min(maxV, math.max(0, scroll:GetVerticalScroll())))
end

local function ScaleBy(delta)
    db.scale = math.min(1.5, math.max(0.6, (db.scale or 1) + delta * 0.05))
    NCT.Refresh()
end

local function OnWheel(self, delta)
    if IsControlKeyDown() then
        ScaleBy(delta)
    elseif IsShiftKeyDown() then
        scroll:SetHorizontalScroll(scroll:GetHorizontalScroll() - delta * CELL)
        ClampScroll()
    else
        scroll:SetVerticalScroll(scroll:GetVerticalScroll() - delta * CELL)
        ClampScroll()
    end
end
scroll:EnableMouseWheel(true)
scroll:SetScript("OnMouseWheel", OnWheel)
frame:EnableMouseWheel(true)
frame:SetScript("OnMouseWheel", OnWheel)

-- footer: points, preview, Reset / Learn
local pointsText = frame:CreateFontString(nil, "OVERLAY", "GameFontNormal")
pointsText:SetPoint("BOTTOMLEFT", MARGIN + 6, 31)
local summaryText = frame:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
summaryText:SetPoint("LEFT", pointsText, "RIGHT", 12, 0)

local previewCheck = CreateFrame("CheckButton", "NCTalentsPreviewCheck", frame, "UICheckButtonTemplate")
Size(previewCheck, 24, 24)
_G["NCTalentsPreviewCheckText"]:SetText("Preview")
previewCheck:SetScript("OnClick", function(self)
    Source:SetPreview(self:GetChecked() and true or false)
    NCT.Refresh()
end)
Tip(previewCheck, "Plan your points first and learn them all at once with Learn - right-click takes a planned point back")

local learnButton = MakeButton(frame, LEARN or "Learn", 80, function()
    StaticPopup_Show("NCT_CONFIRM_LEARN")
end, "Learn the talents you planned")
local resetButton = MakeButton(frame, RESET or "Reset", 80, function()
    if view then
        Source:ResetPreview(view)
    end
end, "Forget the talents you planned")
learnButton:SetPoint("BOTTOMRIGHT", -MARGIN - 4, 27)
resetButton:SetPoint("RIGHT", learnButton, "LEFT", -6, 0)
previewCheck:SetPoint("RIGHT", resetButton, "LEFT", -60, 0)

local hintText = frame:CreateFontString(nil, "OVERLAY", "GameFontDisableSmall")
hintText:SetPoint("BOTTOM", 0, 13)
local HINT = "Right-click: refund a point (free)   -   Shift-click: link in chat   -   Ctrl + mouse wheel: window size"
local CLASSLESS_HINT = "Click: learn   -   Right-click: refund (free)   -   Shift-click: link in chat   -   Ctrl + mouse wheel: window size"
hintText:SetText(HINT)

StaticPopupDialogs["NCT_CONFIRM_LEARN"] = {
    text = CONFIRM_LEARN_PREVIEW_TALENTS or "Learn the talents you planned?",
    button1 = YES, button2 = NO,
    OnAccept = function()
        if view then
            Source:LearnPreview(view)
        end
    end,
    hideOnEscape = 1, timeout = 0, exclusive = 1, whileDead = 1,
}

-- ---- one tree ----------------------------------------------------------------------------------
local trees = {}
local buttonSerial = 0
local BACKGROUND_PIECES = { "TopLeft", "TopRight", "BottomLeft", "BottomRight" }

local function GetTree(i)
    if trees[i] then
        return trees[i]
    end
    local t = CreateFrame("Frame", nil, content)
    t:SetBackdrop({
        edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border", edgeSize = 14,
        insets = { left = 3, right = 3, top = 3, bottom = 3 },
    })
    t:SetBackdropBorderColor(0.65, 0.65, 0.65, 1)
    t.bg = {}
    for _, piece in ipairs(BACKGROUND_PIECES) do
        t.bg[piece] = t:CreateTexture(nil, "BACKGROUND")
    end
    t.band = t:CreateTexture(nil, "BORDER")         -- darker strip behind the tree's name
    t.band:SetTexture(0, 0, 0, 0.55)
    t.band:SetPoint("TOPLEFT", 3, -3)
    t.band:SetPoint("TOPRIGHT", -3, -3)
    t.band:SetHeight(TREE_HEADER - 6)
    t.icon = t:CreateTexture(nil, "ARTWORK")
    Size(t.icon, 22, 22)
    t.icon:SetPoint("TOPLEFT", TREE_PAD - 4, -7)
    t.label = t:CreateFontString(nil, "OVERLAY", "GameFontNormal")
    t.label:SetPoint("LEFT", t.icon, "RIGHT", 6, 0)
    t.points = t:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
    t.points:SetPoint("TOPRIGHT", -TREE_PAD, -11)
    t.arrowFrame = CreateFrame("Frame", nil, t)     -- arrows sit on top of the buttons they point into
    t.arrowFrame:SetAllPoints()
    t.arrowFrame:SetFrameLevel(t:GetFrameLevel() + 3) -- above the buttons (+1)
    t.buttons, t.lines, t.arrows = {}, {}, {}
    t.lineCount, t.arrowCount = 0, 0
    trees[i] = t
    return t
end

local function LayoutBackground(t, w, h, file, desaturate)
    -- the game's tree art: a 256 x 256 piece, a strip on the right (44 of its 64 pixels) and one below (75 of its
    -- 128) - the standard window only shows that much, the rest of those textures is empty. Stretched to the tree
    local base = "Interface\\TalentFrame\\" .. (file or "MageFire") .. "-"
    local iw, ih = w - 6, h - 6
    local lw, th = iw * 256 / 300, ih * 256 / 331
    local pieces = t.bg
    pieces.TopLeft:SetTexture(base .. "TopLeft")
    pieces.TopLeft:SetTexCoord(0, 1, 0, 1)
    pieces.TopLeft:SetPoint("TOPLEFT", 3, -3)
    Size(pieces.TopLeft, lw, th)
    pieces.TopRight:SetTexture(base .. "TopRight")
    pieces.TopRight:SetTexCoord(0, 0.6875, 0, 1)
    pieces.TopRight:SetPoint("TOPLEFT", 3 + lw, -3)
    Size(pieces.TopRight, iw - lw, th)
    pieces.BottomLeft:SetTexture(base .. "BottomLeft")
    pieces.BottomLeft:SetTexCoord(0, 1, 0, 0.5859375)
    pieces.BottomLeft:SetPoint("TOPLEFT", 3, -3 - th)
    Size(pieces.BottomLeft, lw, ih - th)
    pieces.BottomRight:SetTexture(base .. "BottomRight")
    pieces.BottomRight:SetTexCoord(0, 0.6875, 0, 0.5859375)
    pieces.BottomRight:SetPoint("TOPLEFT", 3 + lw, -3 - th)
    Size(pieces.BottomRight, iw - lw, ih - th)
    for _, piece in ipairs(BACKGROUND_PIECES) do
        SetDesaturation(pieces[piece], desaturate)  -- an inactive spec is drawn grey, like the standard window
    end
end

local function GetButton(t, i)
    if t.buttons[i] then
        return t.buttons[i]
    end
    buttonSerial = buttonSerial + 1
    local name = "NCTalentsButton" .. buttonSerial
    local b = CreateFrame("Button", name, t, "TalentButtonTemplate")
    b:SetFrameLevel(t:GetFrameLevel() + 1)
    b:RegisterForClicks("LeftButtonUp", "RightButtonUp")
    b.slot = _G[name .. "Slot"]
    b.rankBorder = _G[name .. "RankBorder"]
    b.rank = _G[name .. "Rank"]
    Size(b.slot, SLOT, SLOT)
    b:SetScript("OnClick", function(self, mouse)
        if self.talent and view then
            if view.perks then
                NCT.Perks.Click(self.talent, mouse)
            else
                Source:Click(view, self.talent, mouse)
            end
        end
    end)
    local function Tooltip(self)
        if view.perks then
            NCT.Perks.Tooltip(self.talent)
        else
            Source:Tooltip(view, self.talent)
        end
    end
    b:SetScript("OnEnter", function(self)
        if self.talent and view then
            GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
            Tooltip(self)
        end
    end)
    b:SetScript("OnEvent", function(self)
        if self.talent and view and GameTooltip:IsOwned(self) then
            GameTooltip:ClearLines()
            Tooltip(self)
        end
    end)
    t.buttons[i] = b
    return b
end

-- where a talent's button goes (its top-left corner), in tree coordinates
local function CellXY(column, tier)
    return TREE_PAD + (column - 1) * CELL + (CELL - BUTTON) / 2,
        -(TREE_HEADER + (tier - 1) * CELL + (CELL - BUTTON) / 2)
end

-- an axis-aligned prerequisite line from (x1, y1) to (x2, y2), with a dark edge so it reads on any art
local function Segment(t, x1, y1, x2, y2, thickness, r, g, b, a)
    t.lineCount = t.lineCount + 1
    local tex = t.lines[t.lineCount]
    if not tex then
        tex = t:CreateTexture(nil, "ARTWORK")
        tex:SetTexture("Interface\\Buttons\\WHITE8X8")
        t.lines[t.lineCount] = tex
    end
    local left, top = math.min(x1, x2), math.max(y1, y2)
    local w, h = math.abs(x2 - x1), math.abs(y2 - y1)
    if w < thickness then
        left = left - thickness / 2
        w = thickness
    end
    if h < thickness then
        top = top + thickness / 2
        h = thickness
    end
    tex:ClearAllPoints()
    tex:SetPoint("TOPLEFT", t, "TOPLEFT", left, top)
    Size(tex, w, h)
    tex:SetVertexColor(r, g, b, a)
    tex:Show()
end

local function Line(t, x1, y1, x2, y2, met)
    local c = met and GOLD or GRAY
    Segment(t, x1, y1, x2, y2, LINE + 2, 0, 0, 0, 0.7)
    Segment(t, x1, y1, x2, y2, LINE, c[1], c[2], c[3], 1)
end

local function Arrow(t, kind, button, met)
    t.arrowCount = t.arrowCount + 1
    local a = t.arrows[t.arrowCount]
    if not a then
        a = t.arrowFrame:CreateTexture(nil, "OVERLAY")
        a:SetTexture("Interface\\TalentFrame\\UI-TalentArrows")
        Size(a, 32, 32)
        t.arrows[t.arrowCount] = a
    end
    local coords = TALENT_ARROW_TEXTURECOORDS and TALENT_ARROW_TEXTURECOORDS[kind] and TALENT_ARROW_TEXTURECOORDS[kind][met and 1 or -1]
    if coords then
        a:SetTexCoord(coords[1], coords[2], coords[3], coords[4])
    end
    a:ClearAllPoints()
    if kind == "top" then
        a:SetPoint("CENTER", button, "TOP", 0, 5)
    elseif kind == "left" then
        a:SetPoint("CENTER", button, "LEFT", -3, 2)
    else
        a:SetPoint("CENTER", button, "RIGHT", 3, 2)
    end
    a:Show()
end

-- a line from a prerequisite to the talent that needs it: straight down, straight across, or across then down
local function DrawPrereq(t, talent, button, p, met)
    local bx, by = CellXY(talent.column, talent.tier)
    local px, py = CellXY(p.column, p.tier)
    local half = BUTTON / 2
    if p.column == talent.column then
        Line(t, px + half, py - BUTTON, bx + half, by, met)
        Arrow(t, "top", button, met)
    elseif p.tier == talent.tier then
        if p.column < talent.column then
            Line(t, px + BUTTON, py - half, bx, by - half, met)
            Arrow(t, "left", button, met)
        else
            Line(t, bx + BUTTON, by - half, px, py - half, met)
            Arrow(t, "right", button, met)
        end
    else
        local cx = bx + half
        if p.column < talent.column then
            Line(t, px + BUTTON, py - half, cx + LINE / 2, py - half, met)
        else
            Line(t, cx - LINE / 2, py - half, px, py - half, met)
        end
        Line(t, cx, py - half, cx, by, met)
        Arrow(t, "top", button, met)
    end
end

local function RenderTree(t, tree, v, x, w, h)
    t:ClearAllPoints()
    t:SetPoint("TOPLEFT", content, "TOPLEFT", x, 0)
    Size(t, w, h)
    t:Show()
    LayoutBackground(t, w, h, tree.background, not v.active)
    t.icon:SetTexture(tree.icon)
    t.label:SetText(tree.name)
    if v.preview and tree.previewSpent > 0 then
        t.points:SetText(tree.spent .. "|cff20ff20 +" .. tree.previewSpent .. FONT_COLOR_CODE_CLOSE)
    else
        t.points:SetText(tree.spent)
    end

    t.lineCount, t.arrowCount = 0, 0
    for k, talent in ipairs(tree.talents) do
        local b = GetButton(t, k)
        b.talent = talent
        b:ClearAllPoints()
        b:SetPoint("TOPLEFT", t, "TOPLEFT", CellXY(talent.column, talent.tier))
        SetItemButtonTexture(b, talent.icon)
        b.rank:SetText(talent.shownRank)

        -- the same rules as the standard window: no points left (or another spec) shows only what you have
        local forceDesaturate = (v.unspent <= 0 or not v.active) and talent.shownRank == 0
        -- a classless character's points anywhere in the class open the rows (classSpent)
        local tierUnlocked = (talent.tier - 1) * v.pointsPerTier <= (v.classSpent or tree.shown)
        local prereqsMet = tierUnlocked and not forceDesaturate
        for _, p in ipairs(talent.prereqs) do
            if not p.met then
                prereqsMet = false
            end
        end

        if prereqsMet and talent.meets then
            SetItemButtonDesaturated(b, nil)
            if talent.shownRank < talent.maxRank then
                b.slot:SetVertexColor(0.1, 1.0, 0.1)
                b.rank:SetTextColor(GREEN_FONT_COLOR.r, GREEN_FONT_COLOR.g, GREEN_FONT_COLOR.b)
            else
                b.slot:SetVertexColor(1.0, 0.82, 0)
                b.rank:SetTextColor(NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b)
            end
            b.rankBorder:SetVertexColor(1, 1, 1)
            b.rankBorder:Show()
            b.rank:Show()
        else
            SetItemButtonDesaturated(b, 1, 0.65, 0.65, 0.65)
            b.slot:SetVertexColor(0.5, 0.5, 0.5)
            if talent.shownRank == 0 then
                b.rankBorder:Hide()
                b.rank:Hide()
            else
                b.rankBorder:SetVertexColor(0.5, 0.5, 0.5)
                b.rankBorder:Show()
                b.rank:SetTextColor(GRAY_FONT_COLOR.r, GRAY_FONT_COLOR.g, GRAY_FONT_COLOR.b)
                b.rank:Show()
            end
        end
        b:Show()

        for _, p in ipairs(talent.prereqs) do
            DrawPrereq(t, talent, b, p, prereqsMet)
        end
    end
    for k = #tree.talents + 1, #t.buttons do
        t.buttons[k].talent = nil
        t.buttons[k]:Hide()
    end
    for k = t.lineCount + 1, #t.lines do
        t.lines[k]:Hide()
    end
    for k = t.arrowCount + 1, #t.arrows do
        t.arrows[k]:Hide()
    end
end

-- ---- the whole window --------------------------------------------------------------------------
-- the bars along the bottom of the screen the window keeps clear of (stances, presences, pet and vehicle bars too)
local BOTTOM_BARS = { "MainMenuBar", "MultiBarBottomLeft", "MultiBarBottomRight", "ShapeshiftBarFrame",
    "PetActionBarFrame", "PossessBarFrame", "VehicleMenuBar" }

-- the space the window may use: from just above your action bars to just below the top of the screen
local function FreeSpace()
    local uiScale = UIParent:GetEffectiveScale()
    local barsTop = 0
    for _, name in ipairs(BOTTOM_BARS) do
        local bar = _G[name]
        local top = bar and bar:IsShown() and bar:GetTop()
        if top then
            barsTop = math.max(barsTop, top * bar:GetEffectiveScale() / uiScale)
        end
    end
    barsTop = math.min(barsTop, UIParent:GetHeight() * 0.4) -- bars an addon put high up the screen don't count
    return UIParent:GetWidth() * 0.96, UIParent:GetHeight() - barsTop - 36, barsTop
end

local function FitWindow(contentW, contentH, minWidth)
    local winW = math.max(contentW + 2 * MARGIN, minWidth)
    local winH = topH + contentH + BOTTOM
    local availW, availH, barsTop = FreeSpace()
    -- shrink to fit above your action bars (not below 60 %), then the size you picked with ctrl + wheel
    local fit = math.max(0.6, math.min(1, availW / winW, availH / winH))
    local scale = fit * (db.scale or 1)
    frame:SetScale(scale)
    -- whatever still doesn't fit at that size scrolls
    local viewW = math.min(contentW, availW / scale - 2 * MARGIN)
    local viewH = math.min(contentH, availH / scale - topH - BOTTOM)
    Size(scroll, math.max(1, viewW), math.max(1, viewH))
    Size(frame, math.max(viewW + 2 * MARGIN, minWidth), viewH + topH + BOTTOM)
    ClampScroll()
    if not db.point then
        -- never moved (or /nct reset): the middle of the free space above the bars
        frame:ClearAllPoints()
        frame:SetPoint("CENTER", UIParent, "BOTTOM", 0, (barsTop + (UIParent:GetHeight() - barsTop) / 2) / scale)
    end
end

local function RenderHeader(v)
    local className = UnitClass("player") or ""
    local numGroups, activeGroup = Source:Groups(false)
    if v.pet then
        title:SetText((UnitName("pet") or PET or "Pet") .. " - " .. (TALENTS or "Talents"))
    elseif numGroups > 1 then
        title:SetText(className .. " " .. (TALENTS or "Talents") .. " - " .. SPEC_NAMES[v.group] ..
            (v.group == activeGroup and "" or " (inactive)"))
    else
        title:SetText(className .. " " .. (TALENTS or "Talents"))
    end

    local x = MARGIN + 4
    local function Place(b, shown)
        if shown then
            b:ClearAllPoints()
            b:SetPoint("TOPLEFT", frame, "TOPLEFT", x, -34)
            b:Show()
            x = x + b:GetWidth() + 6
        else
            b:Hide()
        end
    end
    for g = 1, 2 do
        local b = specButtons[g]
        b:SetText(SPEC_NAMES[g] .. (g == activeGroup and " *" or ""))
        if not v.pet and v.group == g then
            b:LockHighlight()
        else
            b:UnlockHighlight()
        end
        Place(b, numGroups > 1 and g <= numGroups)
    end
    if v.pet then
        petButton:LockHighlight()
    else
        petButton:UnlockHighlight()
    end
    Place(petButton, Source:HasPetTalents())
    Place(activateButton, not v.pet and not v.active)

    -- classless: one button per class, its points on it; the trees below are the picked class's
    local shown = 0
    if v.classless then
        local list = Source:ClassList()
        local gap = 4
        local width = math.floor((frame:GetWidth() - 2 * (MARGIN + 4) - gap * (#list - 1)) / math.max(1, #list))
        width = math.max(56, math.min(96, width))
        local cx = MARGIN + 4
        for n, ci in ipairs(list) do
            local class = NCT.ClassTrees[ci]
            local points = Source:ClassPoints(ci)
            local b = ClassButton(n)
            b.classIndex = ci
            b.tip = class.name .. ": " .. points .. " point" .. (points == 1 and "" or "s")
            b:SetText(points > 0 and (class.name .. " " .. points) or class.name)
            local color = RAID_CLASS_COLORS and RAID_CLASS_COLORS[class.token]
            if color then
                b:GetFontString():SetTextColor(color.r, color.g, color.b)
            end
            Size(b, width, 20)
            b:ClearAllPoints()
            b:SetPoint("TOPLEFT", frame, "TOPLEFT", cx, -34 - CLASS_ROW)
            if ci == v.classIndex then
                b:LockHighlight()
            else
                b:UnlockHighlight()
            end
            b:Show()
            cx = cx + width + gap
            shown = n
        end
    end
    for n = shown + 1, #classButtons do
        classButtons[n]:Hide()
    end

    glyphButton:ClearAllPoints()
    glyphButton:SetPoint("TOPRIGHT", frame, "TOPRIGHT", -MARGIN - 4, -34)
    perksButton:ClearAllPoints()
    perksButton:SetPoint("RIGHT", glyphButton, "LEFT", -6, 0)
    perksButton:SetText("Perks")
    if v.classless and NCT.Perks then
        perksButton:Show()
    else
        perksButton:Hide()
    end
    if UnitLevel("player") >= (SHOW_INSCRIPTION_LEVEL or 15) then
        glyphButton:Show()
    else
        glyphButton:Hide()
    end
end

local function RenderFooter(v)
    pointsText:SetFormattedText(UNSPENT_TALENT_POINTS or "Unspent talent points: %s",
        HIGHLIGHT_FONT_COLOR_CODE .. v.unspent .. FONT_COLOR_CODE_CLOSE)
    local parts = {}
    for i, tree in ipairs(v.trees) do
        parts[i] = tostring(tree.shown)
    end
    summaryText:SetText("(" .. table.concat(parts, " / ") .. ")")
    if v.classless then
        -- no preview mode here: each click asks the server
        summaryText:SetText(v.className .. ": " .. table.concat(parts, " / ") .. "   -   " .. v.totalSpent .. " spent in all")
        previewCheck:Hide()
        learnButton:Hide()
        resetButton:Hide()
        hintText:SetText(CLASSLESS_HINT)
        return
    end
    previewCheck:Show()
    hintText:SetText(HINT)
    previewCheck:SetChecked(v.preview)
    if v.preview then
        learnButton:Show()
        resetButton:Show()
        if v.pending and v.active then
            learnButton:Enable()
            resetButton:Enable()
        else
            learnButton:Disable()
            resetButton:Disable()
        end
    else
        learnButton:Hide()
        resetButton:Hide()
    end
end

local PERKS_HINT = "Click: a rank   -   right-click: a rank back (free)   -   higher ranks need a level; past a perk's ranks " ..
    "each costs 400   -   Ctrl + mouse wheel: window size"

-- the Perks tab: the perks' own trees (Perks.lua), drawn like the talent trees; the spec and class rows give way
local function RenderPerks()
    view = NCT.Perks.View()
    local v = view
    topH = TOP
    scroll:Show()
    scroll:ClearAllPoints()
    scroll:SetPoint("TOP", frame, "TOP", 0, -topH)
    local n = #v.trees
    local treeW = math.max(MIN_COLUMNS, v.maxColumn) * CELL + 2 * TREE_PAD
    local treeH = TREE_HEADER + math.max(1, v.maxTier) * CELL + TREE_PAD
    local contentW = math.max(1, n * treeW + math.max(0, n - 1) * TREE_GAP)
    Size(content, contentW, treeH)
    for i = 1, n do
        RenderTree(GetTree(i), v.trees[i], v, (i - 1) * (treeW + TREE_GAP), treeW, treeH)
    end
    for i = n + 1, #trees do
        trees[i]:Hide()
    end
    FitWindow(contentW, treeH, MIN_WIDTH)
    NCT.Perks.ShowReset(frame, MARGIN)
    title:SetText((UnitName("player") or "") .. " - Perks")
    for _, b in ipairs(specButtons) do b:Hide() end
    for _, b in ipairs(classButtons) do b:Hide() end
    petButton:Hide()
    activateButton:Hide()
    glyphButton:Hide()
    perksButton:ClearAllPoints()
    perksButton:SetPoint("TOPRIGHT", frame, "TOPRIGHT", -MARGIN - 4, -34)
    perksButton:SetText(TALENTS or "Talents")
    perksButton:Show()
    local d = NCT.Perks.data
    pointsText:SetText(string.format("Perk points: %s%d|r free of %d", HIGHLIGHT_FONT_COLOR_CODE, d.free, d.total))
    summaryText:SetText(d.loaded and "" or "asking the server...")
    previewCheck:Hide()
    learnButton:Hide()
    resetButton:Hide()
    hintText:SetText(PERKS_HINT)
end

local function Render()
    local v = view
    if state.mode == "perks" and v.classless and NCT.Perks then
        return RenderPerks()
    end
    state.mode = "talents"
    if NCT.Perks then
        NCT.Perks.Hide()
    end
    scroll:Show()
    topH = v.classless and (TOP + CLASS_ROW) or TOP
    scroll:ClearAllPoints()
    scroll:SetPoint("TOP", frame, "TOP", 0, -topH)
    local n = #v.trees
    local columns = math.max(MIN_COLUMNS, v.maxColumn)
    local tiers = math.max(1, v.maxTier)
    local treeW = columns * CELL + 2 * TREE_PAD
    local treeH = TREE_HEADER + tiers * CELL + TREE_PAD
    local contentW = math.max(1, n * treeW + math.max(0, n - 1) * TREE_GAP)
    Size(content, contentW, treeH)
    for i = 1, n do
        RenderTree(GetTree(i), v.trees[i], v, (i - 1) * (treeW + TREE_GAP), treeW, treeH)
    end
    for i = n + 1, #trees do
        trees[i]:Hide()
    end
    FitWindow(contentW, treeH, v.classless and CLASSLESS_MIN_WIDTH or MIN_WIDTH)
    RenderHeader(v)
    RenderFooter(v)
end

function NCT.Refresh()
    if not frame:IsShown() then
        return
    end
    if state.pet and not Source:HasPetTalents() then
        state.pet = false
        state.group = nil
    end
    local numGroups, activeGroup = Source:Groups(state.pet)
    if not state.group or state.group > numGroups then
        state.group = activeGroup
    end
    view = Source:Read(state.pet, state.group)
    Render()
end

function NCT.Toggle()
    if frame:IsShown() then
        frame:Hide()
        return
    end
    if UnitLevel("player") < (SHOW_TALENT_LEVEL or 10) then
        return
    end
    state.pet = false
    state.group = select(2, Source:Groups(false))
    NCT.Query() -- a classless character's ranks come from the server
    frame:Show()
end

frame:SetScript("OnShow", function()
    PlaySound("TalentScreenOpen")
    NCT.Refresh()
    if TalentMicroButton then
        TalentMicroButton:SetButtonState("PUSHED", 1)
    end
end)
frame:SetScript("OnHide", function()
    PlaySound("TalentScreenClose")
    if UpdateMicroButtons then
        UpdateMicroButtons()
    end
end)

-- ---- events ------------------------------------------------------------------------------------
local events = CreateFrame("Frame")
events:RegisterEvent("ADDON_LOADED")
for _, e in ipairs({ "PLAYER_TALENT_UPDATE", "PET_TALENT_UPDATE", "PREVIEW_TALENT_POINTS_CHANGED",
    "PREVIEW_PET_TALENT_POINTS_CHANGED", "ACTIVE_TALENT_GROUP_CHANGED", "CHARACTER_POINTS_CHANGED",
    "PLAYER_LEVEL_UP", "UNIT_PET", "CVAR_UPDATE", "CHAT_MSG_ADDON", "PLAYER_ENTERING_WORLD" }) do
    events:RegisterEvent(e)
end
-- talents changed on the server's side: a classless window asks for the ranks again
local REQUERY = { PLAYER_TALENT_UPDATE = true, ACTIVE_TALENT_GROUP_CHANGED = true, CHARACTER_POINTS_CHANGED = true,
    PLAYER_LEVEL_UP = true, PLAYER_ENTERING_WORLD = true }
events:SetScript("OnEvent", function(self, event, arg1, arg2)
    if event == "CHAT_MSG_ADDON" then
        -- the server (nikocraft_talents.cpp): R, 1 or 0, what happened or why not / S, the state in parts
        if arg1 == "NCTalents" and arg2 then
            local op, a, b, c, d, e = strsplit("\t", arg2)
            if op == "R" and b then
                NCT.Say(b, a ~= "1")
                NCT.Refresh()
            elseif op == "S" and NCT.OnState(a, b, c, d, e) then
                NCT.Refresh()
            end
        end
        return
    end
    if REQUERY[event] then
        NCT.Query()
        if event == "PLAYER_ENTERING_WORLD" then
            return
        end
    end
    if event == "ADDON_LOADED" then
        if arg1 == "NikoCraftTalents" then
            NCTalentsDB = NCTalentsDB or {}
            db = NCTalentsDB
            db.scale = db.scale or 1
            if (db.layout or 1) < 2 then
                db.point = nil -- the first window was too big and got moved out of the way: start over above the bars
                db.layout = 2
            end
            RestorePosition()
        end
        return
    end
    if event == "UNIT_PET" and arg1 ~= "player" then
        return
    end
    NCT.Refresh()
end)

-- ---- N and the talent button open this window --------------------------------------------------
local standardToggle = ToggleTalentFrame
ToggleTalentFrame = function(...)
    if db.classic then
        if frame:IsShown() then
            frame:Hide()
        end
        return standardToggle(...)
    end
    NCT.Toggle()
end
-- the talent button on the menu bar was bound to the standard function when the game's UI loaded
-- (OnClick function="ToggleTalentFrame"), so it never saw the line above: it calls the current one now
if TalentMicroButton then
    TalentMicroButton:SetScript("OnClick", function()
        ToggleTalentFrame()
    end)
end

SLASH_NCTALENTS1 = "/nct"
SLASH_NCTALENTS2 = "/talents"
SlashCmdList["NCTALENTS"] = function(msg)
    msg = strlower(strtrim(msg or ""))
    if msg == "classic" then
        db.classic = true
        print("|cffffd200NikoCraft Talents:|r N opens the standard talent window now (/nct wide for this one).")
    elseif msg == "wide" or msg == "new" then
        db.classic = false
        print("|cffffd200NikoCraft Talents:|r N opens the wide talent window now.")
    elseif msg == "reset" then
        db.scale = 1
        db.point = nil
        RestorePosition()
        NCT.Refresh()
        print("|cffffd200NikoCraft Talents:|r position and size reset.")
    else
        NCT.Toggle()
    end
end
