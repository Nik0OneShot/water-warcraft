--[[
  NikoCraft addon panel - the window. Tabs: Bots, Tactics, Professions, World; command output at the bottom.
  /niko toggles it, /niko reset puts it back in the middle; the minimap button does the same.
]]

local NC = NikoCraft

local WIDTH, HEIGHT = 600, 480
local ROW_H = 22
local BOT_ROWS = 12
local RECIPE_ROWS = 7
local RECIPE_H = 18

local CLASS_FILES = {
    [1] = "WARRIOR", [2] = "PALADIN", [3] = "HUNTER", [4] = "ROGUE", [5] = "PRIEST",
    [6] = "DEATHKNIGHT", [7] = "SHAMAN", [8] = "MAGE", [9] = "WARLOCK", [11] = "DRUID",
}

-- main roles (bit, letter, name, colour) in the order the panel shows them
local ROLES = {
    { bit = 1,  key = "T", name = "Tank",     color = "|cff4fa3ff" },
    { bit = 2,  key = "O", name = "Off-tank", color = "|cff9fc8ff" },
    { bit = 8,  key = "H", name = "Heal",     color = "|cff40ff40" },
    { bit = 4,  key = "D", name = "DPS",      color = "|cffff6060" },
    { bit = 16, key = "R", name = "Ranged",   color = "|cffffd100" },
}

local STATES = { [0] = "Following", [1] = "Holding", [2] = "Stopped", [3] = "On orders" }

local SLOTS = {
    [0] = "Main hand", [1] = "Off hand", [2] = "Ranged", [3] = "Head", [4] = "Shoulders", [5] = "Chest",
    [6] = "Waist", [7] = "Legs", [8] = "Feet", [9] = "Wrist", [10] = "Hands", [11] = "Back", [12] = "Shirt",
    [13] = "Finger", [14] = "Finger", [15] = "Trinket", [16] = "Trinket", [17] = "Neck",
}
local SLOT_ORDER = { 3, 17, 4, 11, 5, 12, 9, 10, 6, 7, 8, 13, 14, 15, 16, 0, 1, 2 }

local FORMATIONS = {
    { key = "default", name = "Default", help = "NPCBots' own spacing around you" },
    { key = "line",    name = "Line",    help = "side by side behind you" },
    { key = "column",  name = "Column",  help = "single file behind you" },
    { key = "wedge",   name = "Wedge",   help = "an arrowhead with you at the point" },
    { key = "circle",  name = "Circle",  help = "a ring around you" },
    { key = "spread",  name = "Spread",  help = "spread out wide - for fights with area damage" },
}
local TACTICS = {
    { key = "balanced", name = "Balanced", help = "each bot picks its own targets" },
    { key = "focus",    name = "Focus",    help = "everyone hits your target" },
    { key = "protect",  name = "Protect",  help = "bots go for whatever attacks you or the healers" },
    { key = "passive",  name = "Passive",  help = "bots only fight back" },
}

local GATHERING = { "Mining", "Herbalism", "Skinning" }
local CRAFTING = { "Alchemy", "Blacksmithing", "Engineering", "Jewelcrafting", "Inscription",
                   "Leatherworking", "Tailoring", "Enchanting", "Cooking", "First Aid" }
local DIFFICULTY = { [0] = "|cffff8040", [1] = "|cffffff00", [2] = "|cff40c040", [3] = "|cff808080" }

local WORLD = {
    { text = "Arena ladder",  cmd = "ladder",          help = "bot arena teams, your rating, the season" },
    { text = "Bot guild",     cmd = "botguild",        help = "your guild's regulars or the bot guilds to join" },
    { text = "Guild meet-up", cmd = "botguild meetup", help = "an officer calls a meet-up in 2 minutes" },
    { text = "Auction house", cmd = "ahbots",          help = "what the regulars sell and buy" },
    { text = "Wintergrasp",   cmd = "wgbots",          help = "the bots fighting the next battle" },
    { text = "World PvP",     cmd = "worldpvp",        help = "town raids nearby" },
    { text = "Bounties",      cmd = "bounty",          help = "bounties on your head, and theirs" },
    { text = "BG roles",      cmd = "bgroles",         help = "your battleground bots' jobs" },
    { text = "Mechanics here", cmd = "botmech",        help = "which boss mechanics your bots handle where you are" },
    { text = "Raid jobs",     cmd = "botmech jobs",    help = "which bot does which raid job right now (orbs, eggs, portals, realms...)" },
    { text = "Record fights", cmd = "botmech log on",  help = "note what hits your group in dungeons, raids and at world bosses" },
    { text = "Stop recording", cmd = "botmech log off", help = "stop the fight recorder (what it noted is saved)" },
    { text = "Fight report",  cmd = "botmech report",  help = "the worst things no mechanic rule handles yet, here" },
}

-- ---- helpers ----------------------------------------------------------------------------------
local function Size(f, w, h)
    f:SetWidth(w)
    f:SetHeight(h)
end

local function Label(parent, template, text)
    local fs = parent:CreateFontString(nil, "OVERLAY", template or "GameFontHighlightSmall")
    fs:SetJustifyH("LEFT")
    if text then fs:SetText(text) end
    return fs
end

local function Button(parent, text, w, h, onClick)
    local b = CreateFrame("Button", nil, parent, "UIPanelButtonTemplate")
    Size(b, w, h or 22)
    b:SetText(text)
    b:SetScript("OnClick", onClick)
    return b
end

local function Tooltip(widget, title, text)
    widget:SetScript("OnEnter", function(self)
        GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
        GameTooltip:SetText(title, 1, 1, 1)
        if text then GameTooltip:AddLine(text, nil, nil, nil, true) end
        GameTooltip:Show()
    end)
    widget:SetScript("OnLeave", function() GameTooltip:Hide() end)
end

local function Check(parent, text, onClick)
    local c = CreateFrame("CheckButton", nil, parent, "UICheckButtonTemplate")
    Size(c, 22, 22)
    c.label = Label(parent, "GameFontHighlightSmall", text)
    c.label:SetPoint("LEFT", c, "RIGHT", 0, 1)
    c:SetScript("OnClick", onClick)
    return c
end

local function ClassRGB(class)
    local file = CLASS_FILES[class]
    local c = file and RAID_CLASS_COLORS and RAID_CLASS_COLORS[file]
    if c then return c.r, c.g, c.b end
    return 1, 1, 1
end

local function Hex(r, g, b)
    return string.format("|cff%02x%02x%02x", r * 255, g * 255, b * 255)
end

local function QualityHex(q)
    local r, g, b, hex = GetItemQualityColor(q or 1)
    if hex then return hex end
    return Hex(r or 1, g or 1, b or 1)
end

local function HasRole(roles, bit)
    return math.floor(roles / bit) % 2 == 1
end

local function RoleLetters(roles)
    local s = ""
    for _, r in ipairs(ROLES) do
        if HasRole(roles, r.bit) then s = s .. r.color .. r.key .. "|r" end
    end
    return s
end

local function SetClassIcon(tex, class)
    local file = CLASS_FILES[class]
    local coords = file and CLASS_ICON_TCOORDS and CLASS_ICON_TCOORDS[file]
    if coords then
        tex:SetTexture("Interface\\Glues\\CharacterCreate\\UI-CharacterCreate-Classes")
        tex:SetTexCoord(unpack(coords))
    else
        tex:SetTexture("Interface\\Icons\\INV_Misc_QuestionMark")
        tex:SetTexCoord(0, 1, 0, 1)
    end
end

local function Bar(parent, w, h)
    local bar = CreateFrame("StatusBar", nil, parent)
    Size(bar, w, h)
    bar:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar")
    bar:SetMinMaxValues(0, 100)
    local bg = bar:CreateTexture(nil, "BACKGROUND")
    bg:SetAllPoints()
    bg:SetTexture(0, 0, 0, 0.5)
    return bar
end

local function PowerRGB(powerType)
    local c = PowerBarColor and PowerBarColor[powerType]
    if c then return c.r, c.g, c.b end
    return 0, 0.4, 1
end

local function Highlight(button, on)
    if on then button:LockHighlight() else button:UnlockHighlight() end
end

-- ---- the window -------------------------------------------------------------------------------
local frame = CreateFrame("Frame", "NikoCraftPanel", UIParent)
Size(frame, WIDTH, HEIGHT)
frame:SetPoint("CENTER")
frame:SetFrameStrata("DIALOG")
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
frame:Hide()
table.insert(UISpecialFrames, "NikoCraftPanel")

frame:SetScript("OnDragStart", function(self) self:StartMoving() end)
frame:SetScript("OnDragStop", function(self)
    self:StopMovingOrSizing()
    if NC.db then
        local point, _, relPoint, x, y = self:GetPoint()
        NC.db.point = { point, relPoint, x, y }
    end
end)

local header = frame:CreateTexture(nil, "ARTWORK")
header:SetTexture("Interface\\DialogFrame\\UI-DialogBox-Header")
Size(header, 300, 64)
header:SetPoint("TOP", 0, 12)
local title = Label(frame, "GameFontNormal", "NikoCraft")
title:SetPoint("TOP", header, "TOP", 0, -14)

local close = CreateFrame("Button", nil, frame, "UIPanelCloseButton")
close:SetPoint("TOPRIGHT", -6, -6)

local status = Label(frame, "GameFontDisableSmall", "")
status:SetPoint("TOPLEFT", 20, -18)

local content = CreateFrame("Frame", nil, frame)
content:SetPoint("TOPLEFT", 18, -36)
content:SetPoint("BOTTOMRIGHT", -18, 112)

-- command output
local logBox = CreateFrame("Frame", nil, frame)
logBox:SetPoint("TOPLEFT", frame, "BOTTOMLEFT", 16, 108)
logBox:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", -16, 14)
logBox:SetBackdrop({
    bgFile = "Interface\\Tooltips\\UI-Tooltip-Background",
    edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
    tile = true, tileSize = 16, edgeSize = 12,
    insets = { left = 3, right = 3, top = 3, bottom = 3 },
})
logBox:SetBackdropColor(0, 0, 0, 0.6)
logBox:SetBackdropBorderColor(0.5, 0.5, 0.5, 1)

local log = CreateFrame("ScrollingMessageFrame", nil, logBox)
log:SetPoint("TOPLEFT", 7, -6)
log:SetPoint("BOTTOMRIGHT", -7, 6)
log:SetFontObject(GameFontHighlightSmall)
log:SetJustifyH("LEFT")
log:SetFading(false)
log:SetMaxLines(200)
log:EnableMouseWheel(true)
log:SetScript("OnMouseWheel", function(self, delta)
    if delta > 0 then self:ScrollUp() else self:ScrollDown() end
end)
log:SetHyperlinksEnabled(true)
log:SetScript("OnHyperlinkClick", function(self, link, text, button) SetItemRef(link, text, button) end)
log:SetScript("OnHyperlinkEnter", function(self, link)
    GameTooltip:SetOwner(self, "ANCHOR_CURSOR")
    GameTooltip:SetHyperlink(link)
    GameTooltip:Show()
end)
log:SetScript("OnHyperlinkLeave", function() GameTooltip:Hide() end)

NC:On("LOG", function(text)
    log:AddMessage(text)
    if not frame:IsShown() and not string.find(text, "^|cff808080>") then
        NC:Chat(text) -- a command answered while the window is closed
    end
end)

-- ---- tabs -------------------------------------------------------------------------------------
local pages, tabs = {}, {}
local TAB_NAMES = { "Bots", "Tactics", "Professions", "World" }
local currentTab = 1

for i, name in ipairs(TAB_NAMES) do
    local page = CreateFrame("Frame", nil, content)
    page:SetAllPoints()
    page:Hide()
    pages[i] = page

    local tab = CreateFrame("Button", "NikoCraftPanelTab" .. i, frame, "CharacterFrameTabButtonTemplate")
    tab:SetID(i)
    tab:SetText(name)
    PanelTemplates_TabResize(tab, 0)
    if i == 1 then
        tab:SetPoint("TOPLEFT", frame, "BOTTOMLEFT", 14, 10)
    else
        tab:SetPoint("LEFT", tabs[i - 1], "RIGHT", -14, 0)
    end
    tabs[i] = tab
end
PanelTemplates_SetNumTabs(frame, #TAB_NAMES)

local function ShowTab(id)
    currentTab = id
    PanelTemplates_SetTab(frame, id)
    for i, page in ipairs(pages) do
        if i == id then page:Show() else page:Hide() end
    end
    NC:Fire("TAB", id)
end

for i, tab in ipairs(tabs) do
    tab:SetScript("OnClick", function(self) ShowTab(self:GetID()) end)
end

-- =================================================================================================
-- Bots
-- =================================================================================================
local botsPage = pages[1]

local allLabel = Label(botsPage, "GameFontNormalSmall", "All bots:")
allLabel:SetPoint("TOPLEFT", 2, -6)
local allButtons = {
    { "Follow", "npcbot command follow", "All your bots follow you" },
    { "Hold", "npcbot command standstill", "All your bots stay where they are (they still fight)" },
    { "Stop", "npcbot command stopfully", "All your bots stop completely - no moving, no fighting" },
    { "Come here", "npcbot recall", "All your bots run to you" },
    { "Teleport", "npcbot recall teleport", "All your bots teleport to you" },
}
local prevAll
for _, def in ipairs(allButtons) do
    local b = Button(botsPage, def[1], 76, 20, function() NC:RunCommand(0, def[2]) end)
    if prevAll then b:SetPoint("LEFT", prevAll, "RIGHT", 4, 0) else b:SetPoint("LEFT", allLabel, "RIGHT", 8, 0) end
    Tooltip(b, def[1], def[3])
    prevAll = b
end

-- the list
local listBox = CreateFrame("Frame", nil, botsPage)
listBox:SetPoint("TOPLEFT", 0, -28)
Size(listBox, 276, BOT_ROWS * ROW_H + 8)
listBox:SetBackdrop({
    bgFile = "Interface\\Tooltips\\UI-Tooltip-Background",
    edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
    tile = true, tileSize = 16, edgeSize = 12,
    insets = { left = 3, right = 3, top = 3, bottom = 3 },
})
listBox:SetBackdropColor(0, 0, 0, 0.4)

local emptyText = Label(listBox, "GameFontDisable", "No bots with you.\nHire some from Lagretta.")
emptyText:SetPoint("CENTER")
emptyText:SetJustifyH("CENTER")

local botScroll = CreateFrame("ScrollFrame", "NikoCraftBotScroll", listBox, "FauxScrollFrameTemplate")
botScroll:SetPoint("TOPLEFT", 4, -4)
botScroll:SetPoint("BOTTOMRIGHT", -26, 4)

local botRows = {}
local UpdateBotList

for i = 1, BOT_ROWS do
    local row = CreateFrame("Button", nil, listBox)
    Size(row, 246, ROW_H)
    row:SetPoint("TOPLEFT", 4, -4 - (i - 1) * ROW_H)
    row:SetHighlightTexture("Interface\\QuestFrame\\UI-QuestTitleHighlight", "ADD")

    row.selected = row:CreateTexture(nil, "BACKGROUND")
    row.selected:SetAllPoints()
    row.selected:SetTexture("Interface\\QuestFrame\\UI-QuestTitleHighlight")
    row.selected:SetBlendMode("ADD")
    row.selected:SetVertexColor(1, 0.8, 0.2, 0.6)

    row.icon = row:CreateTexture(nil, "ARTWORK")
    Size(row.icon, 16, 16)
    row.icon:SetPoint("LEFT", 2, 0)

    row.name = Label(row, "GameFontHighlightSmall")
    row.name:SetPoint("LEFT", 22, 0)
    row.name:SetWidth(92)

    row.level = Label(row, "GameFontHighlightSmall")
    row.level:SetPoint("LEFT", 114, 0)
    row.level:SetWidth(20)

    row.roles = Label(row, "GameFontHighlightSmall")
    row.roles:SetPoint("LEFT", 136, 0)
    row.roles:SetWidth(40)

    row.hp = Bar(row, 64, 8)
    row.hp:SetPoint("TOPLEFT", 178, -4)
    row.hp:SetStatusBarColor(0.1, 0.9, 0.1)
    row.power = Bar(row, 64, 5)
    row.power:SetPoint("TOPLEFT", row.hp, "BOTTOMLEFT", 0, -1)

    row.note = Label(row, "GameFontRedSmall")
    row.note:SetPoint("CENTER", row.hp, "BOTTOM", 0, 0)

    row:SetScript("OnClick", function(self)
        if self.entry then NC:Select(self.entry) end
    end)
    row:SetScript("OnEnter", function(self)
        local bot = self.entry and NC.botsByEntry[self.entry]
        if not bot then return end
        GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
        GameTooltip:SetText(bot.name, ClassRGB(bot.class))
        GameTooltip:AddLine(string.format("Level %d %s %s", bot.level, bot.spec, bot.className), 1, 1, 1)
        GameTooltip:AddLine(STATES[bot.state] or "", 0.8, 0.8, 0.8)
        if bit.band(bot.flags, 1) ~= 0 then GameTooltip:AddLine("Dead", 1, 0.2, 0.2) end
        if bit.band(bot.flags, 2) ~= 0 then GameTooltip:AddLine("In combat", 1, 0.5, 0) end
        if bit.band(bot.flags, 4) ~= 0 then GameTooltip:AddLine("Not near you", 0.6, 0.6, 0.6) end
        GameTooltip:Show()
    end)
    row:SetScript("OnLeave", function() GameTooltip:Hide() end)
    botRows[i] = row
end

UpdateBotList = function()
    local bots = NC.bots
    FauxScrollFrame_Update(botScroll, #bots, BOT_ROWS, ROW_H)
    local offset = FauxScrollFrame_GetOffset(botScroll)
    for i = 1, BOT_ROWS do
        local row = botRows[i]
        local bot = bots[offset + i]
        if bot then
            row.entry = bot.entry
            SetClassIcon(row.icon, bot.class)
            local far = bit.band(bot.flags, 4) ~= 0
            local r, g, b = ClassRGB(bot.class)
            if far then r, g, b = r * 0.5, g * 0.5, b * 0.5 end
            row.name:SetText(bot.name)
            row.name:SetTextColor(r, g, b)
            row.level:SetText(bot.level)
            row.roles:SetText(RoleLetters(bot.roles))
            row.hp:SetValue(bot.hp)
            row.power:SetValue(bot.power)
            row.power:SetStatusBarColor(PowerRGB(bot.powerType))
            if bit.band(bot.flags, 1) ~= 0 then
                row.note:SetText("Dead")
            elseif bot.state ~= 0 then
                row.note:SetText("|cffffd100" .. (STATES[bot.state] or "") .. "|r")
            else
                row.note:SetText("")
            end
            if bot.entry == NC.selected then row.selected:Show() else row.selected:Hide() end
            row:Show()
        else
            row.entry = nil
            row:Hide()
        end
    end
    if #bots == 0 then emptyText:Show() else emptyText:Hide() end
end

botScroll:SetScript("OnVerticalScroll", function(self, offset)
    FauxScrollFrame_OnVerticalScroll(self, offset, ROW_H, UpdateBotList)
end)

-- the selected bot
local detail = CreateFrame("Frame", nil, botsPage)
detail:SetPoint("TOPLEFT", listBox, "TOPRIGHT", 10, 0)
detail:SetPoint("BOTTOMRIGHT", botsPage, "BOTTOMRIGHT", 0, 0)

local noSelection = Label(detail, "GameFontDisable", "Select a bot on the left.")
noSelection:SetPoint("CENTER")

local info = CreateFrame("Frame", nil, detail)
info:SetAllPoints()
info:Hide()

local dName = Label(info, "GameFontNormalLarge")
dName:SetPoint("TOPLEFT", 0, -2)
local dClass = Label(info, "GameFontHighlight")
dClass:SetPoint("TOPLEFT", dName, "BOTTOMLEFT", 0, -3)
local dLines = Label(info, "GameFontHighlightSmall")
dLines:SetPoint("TOPLEFT", dClass, "BOTTOMLEFT", 0, -5)
dLines:SetWidth(270)
dLines:SetSpacing(2)

local roleLabel = Label(info, "GameFontNormalSmall", "Roles:")
roleLabel:SetPoint("TOPLEFT", 0, -128)
local roleChecks = {}
for i, role in ipairs(ROLES) do
    local c = Check(info, role.color .. role.name .. "|r", function(self)
        NC:Action(NC.selected, "role", role.bit)
    end)
    local col, line = (i - 1) % 3, math.floor((i - 1) / 3)
    c:SetPoint("TOPLEFT", roleLabel, "BOTTOMLEFT", col * 92, -2 - line * 20)
    roleChecks[i] = c
end

local cmdLabel = Label(info, "GameFontNormalSmall", "Orders:")
cmdLabel:SetPoint("TOPLEFT", 0, -178)
local botCommands = {
    { "Follow", "npcbot command follow", "Follow you" },
    { "Hold", "npcbot command standstill", "Stay here (still fights)" },
    { "Stop", "npcbot command stopfully", "Stop completely" },
    { "Come", "npcbot recall", "Run to you" },
    { "Info", "npcbot info", "NPCBots' info about this bot" },
}
local prevCmd
for _, def in ipairs(botCommands) do
    local b = Button(info, def[1], 53, 20, function() NC:RunCommand(NC.selected, def[2]) end)
    if prevCmd then b:SetPoint("LEFT", prevCmd, "RIGHT", 2, 0) else b:SetPoint("TOPLEFT", cmdLabel, "BOTTOMLEFT", 0, -3) end
    Tooltip(b, def[1], def[3])
    prevCmd = b
end

local specLabel = Label(info, "GameFontNormalSmall", "Spec:")
specLabel:SetPoint("TOPLEFT", 0, -226)
local specButtons = {}
for i = 1, 3 do
    local b = Button(info, "", 88, 20, function(self)
        if self.spec then NC:Action(NC.selected, "spec", self.spec) end
    end)
    b:SetPoint("TOPLEFT", specLabel, "BOTTOMLEFT", (i - 1) * 90, -3)
    b:Hide()
    specButtons[i] = b
end

local gearButton = Button(info, "Gear", 70, 20, function() NC:Fire("GEAR", true) end)
gearButton:SetPoint("TOPLEFT", 0, -274)
local gsButton = Button(info, "GearScore", 80, 20, function() NC:RunCommand(NC.selected, "npcbot gs") end)
gsButton:SetPoint("LEFT", gearButton, "RIGHT", 4, 0)
local profButton = Button(info, "Professions", 90, 20, function() ShowTab(3) end)
profButton:SetPoint("LEFT", gsButton, "RIGHT", 4, 0)

-- gear view
local gear = CreateFrame("Frame", nil, detail)
gear:SetAllPoints()
gear:Hide()
local gearTitle = Label(gear, "GameFontNormal")
gearTitle:SetPoint("TOPLEFT", 0, -2)
local gearBack = Button(gear, "Back", 60, 20, function() NC:Fire("GEAR", false) end)
gearBack:SetPoint("TOPRIGHT", 0, 0)
local gearRows = {}
for i, slot in ipairs(SLOT_ORDER) do
    local row = CreateFrame("Button", nil, gear)
    Size(row, 280, 15)
    row:SetPoint("TOPLEFT", 0, -24 - (i - 1) * 15)
    row.slot = Label(row, "GameFontDisableSmall", SLOTS[slot])
    row.slot:SetPoint("LEFT", 0, 0)
    row.slot:SetWidth(62)
    row.item = Label(row, "GameFontHighlightSmall")
    row.item:SetPoint("LEFT", 64, 0)
    row.item:SetWidth(214)
    row.slotId = slot
    row:SetScript("OnEnter", function(self)
        if not self.itemId then return end
        GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
        GameTooltip:SetHyperlink("item:" .. self.itemId .. ":0:0:0:0:0:0:0")
        GameTooltip:Show()
    end)
    row:SetScript("OnLeave", function() GameTooltip:Hide() end)
    gearRows[i] = row
end

local showGear = false

local function UpdateDetail()
    local d = NC.detail
    if not NC.selected then
        noSelection:SetText("Select a bot on the left.")
        noSelection:Show()
        info:Hide()
        gear:Hide()
        return
    end
    if not d then
        noSelection:SetText("Loading...")
        noSelection:Show()
        info:Hide()
        gear:Hide()
        return
    end
    noSelection:Hide()
    if showGear then
        info:Hide()
        gear:Show()
        gearTitle:SetText(d.name .. " - gear")
        for _, row in ipairs(gearRows) do
            local item = d.gear[row.slotId]
            if item then
                row.itemId = item.id
                row.item:SetText(QualityHex(item.quality) .. item.name .. "|r")
            else
                row.itemId = nil
                row.item:SetText("|cff606060-|r")
            end
        end
        return
    end
    gear:Hide()
    info:Show()

    local r, g, b = ClassRGB(d.class)
    dName:SetText(d.name)
    dClass:SetText(string.format("Level %d %s%s|r", d.level, Hex(r, g, b), (d.spec ~= "" and (d.spec .. " ") or "") .. d.className))
    local lines = { string.format("Item level %d  -  GearScore %d", d.ilvl, d.gs) }
    if d.skill ~= "" then
        local xp = d.xpMax > 0 and string.format("  (%d / %d xp)", d.xp, d.xpMax) or ""
        table.insert(lines, string.format("Skill: |cffffffff%s|r %d%%%s", d.skill, d.skillPct, xp))
    end
    if d.bond ~= "" then table.insert(lines, "Bond: |cffffffff" .. d.bond .. "|r") end
    if d.personality ~= "" then table.insert(lines, "Personality: |cffffffff" .. d.personality .. "|r") end
    if d.professions ~= "" then table.insert(lines, "Professions: |cffffffff" .. d.professions .. "|r") end
    local bot = NC.botsByEntry[d.entry]
    if bot then table.insert(lines, "Now: |cffffffff" .. (STATES[bot.state] or "") .. "|r") end
    dLines:SetText(table.concat(lines, "\n"))

    for i, role in ipairs(ROLES) do
        roleChecks[i]:SetChecked(HasRole(d.roles, role.bit))
    end
    for i, b in ipairs(specButtons) do
        local spec = d.specs[i]
        if spec then
            b.spec = spec.id
            b:SetText(spec.name)
            Highlight(b, spec.id == d.specId)
            b:Show()
        else
            b.spec = nil
            b:Hide()
        end
    end
    if #d.specs == 0 then specLabel:Hide() else specLabel:Show() end
end

NC:On("GEAR", function(on)
    showGear = on
    UpdateDetail()
end)

-- =================================================================================================
-- Tactics
-- =================================================================================================
local tacPage = pages[2]

local formLabel = Label(tacPage, "GameFontNormal", "Formation")
formLabel:SetPoint("TOPLEFT", 2, -4)
local formButtons = {}
for i, f in ipairs(FORMATIONS) do
    local b = Button(tacPage, f.name, 88, 22, function() NC:RunCommand(0, "formation " .. f.key) end)
    b:SetPoint("TOPLEFT", formLabel, "BOTTOMLEFT", (i - 1) * 92, -4)
    Tooltip(b, f.name, f.help)
    formButtons[i] = b
end
local formHelp = Label(tacPage, "GameFontHighlightSmall")
formHelp:SetPoint("TOPLEFT", formLabel, "BOTTOMLEFT", 0, -32)

local tacLabel = Label(tacPage, "GameFontNormal", "Tactics")
tacLabel:SetPoint("TOPLEFT", 2, -76)
local tacButtons = {}
for i, t in ipairs(TACTICS) do
    local b = Button(tacPage, t.name, 88, 22, function() NC:RunCommand(0, "tactics " .. t.key) end)
    b:SetPoint("TOPLEFT", tacLabel, "BOTTOMLEFT", (i - 1) * 92, -4)
    Tooltip(b, t.name, t.help)
    tacButtons[i] = b
end
local tacHelp = Label(tacPage, "GameFontHighlightSmall")
tacHelp:SetPoint("TOPLEFT", tacLabel, "BOTTOMLEFT", 0, -32)

local spreadCheck = Check(tacPage, "Spread out (keep apart from each other)", function(self)
    NC:RunCommand(0, "tactics spread " .. (self:GetChecked() and "on" or "off"))
end)
spreadCheck:SetPoint("TOPLEFT", 0, -146)
local kiteCheck = Check(tacPage, "Kite (ranged bots step back from melee)", function(self)
    NC:RunCommand(0, "tactics kite " .. (self:GetChecked() and "on" or "off"))
end)
kiteCheck:SetPoint("TOPLEFT", 0, -168)

local distLabel = Label(tacPage, "GameFontNormal", "Follow distance")
distLabel:SetPoint("TOPLEFT", 2, -200)
local distances = { { "Close", 10 }, { "Normal", 30 }, { "Far", 60 } }
for i, d in ipairs(distances) do
    local b = Button(tacPage, d[1], 88, 22, function() NC:RunCommand(0, "npcbot distance " .. d[2]) end)
    b:SetPoint("TOPLEFT", distLabel, "BOTTOMLEFT", (i - 1) * 92, -4)
end

local attLabel = Label(tacPage, "GameFontNormal", "Attack distance")
attLabel:SetPoint("TOPLEFT", 300, -200)
local attShort = Button(tacPage, "Short", 88, 22, function() NC:RunCommand(0, "npcbot distance attack short") end)
attShort:SetPoint("TOPLEFT", attLabel, "BOTTOMLEFT", 0, -4)
local attLong = Button(tacPage, "Long", 88, 22, function() NC:RunCommand(0, "npcbot distance attack long") end)
attLong:SetPoint("LEFT", attShort, "RIGHT", 4, 0)

local walkButton = Button(tacPage, "Walk / run", 88, 22, function() NC:RunCommand(0, "npcbot command walk") end)
walkButton:SetPoint("TOPLEFT", 0, -262)
Tooltip(walkButton, "Walk / run", "Your bots walk instead of running (or back)")

local tacOff = Label(tacPage, "GameFontRedSmall", "")
tacOff:SetPoint("TOPLEFT", 100, -268)

local function UpdateTactics()
    local t = NC.tactics
    for i, b in ipairs(formButtons) do Highlight(b, t and t.formation == i - 1) end
    for i, b in ipairs(tacButtons) do Highlight(b, t and t.tactic == i - 1) end
    local f = t and FORMATIONS[t.formation + 1]
    local tc = t and TACTICS[t.tactic + 1]
    formHelp:SetText(f and ("|cffffffff" .. f.name .. ":|r " .. f.help) or "")
    tacHelp:SetText(tc and ("|cffffffff" .. tc.name .. ":|r " .. tc.help) or "")
    spreadCheck:SetChecked(t and bit.band(t.flags, 1) ~= 0)
    kiteCheck:SetChecked(t and bit.band(t.flags, 2) ~= 0)
    tacOff:SetText(t and not t.enabled and "Formations & tactics are turned off on the server." or "")
end

-- =================================================================================================
-- Professions
-- =================================================================================================
local profPage = pages[3]

local profNone = Label(profPage, "GameFontDisable", "Select one of your bots on the Bots tab.")
profNone:SetPoint("CENTER")

local profBody = CreateFrame("Frame", nil, profPage)
profBody:SetAllPoints()
profBody:Hide()

local profHead = Label(profBody, "GameFontNormal")
profHead:SetPoint("TOPLEFT", 2, -4)
profHead:SetWidth(560)

local gatherToggle = Button(profBody, "Gathering: on", 120, 20, function()
    local p = NC.prof
    if p then NC:RunCommand(NC.selected, "botprof gather " .. (p.gatherOn and "off" or "on")) end
end)
gatherToggle:SetPoint("TOPLEFT", 0, -24)
Tooltip(gatherToggle, "Gathering", "Out of combat the bot picks herbs and veins near you and skins your kills - the loot goes to you")
local learnButton = Button(profBody, "Learn recipes in my bags", 170, 20, function() NC:RunCommand(NC.selected, "botcraft learn") end)
learnButton:SetPoint("LEFT", gatherToggle, "RIGHT", 4, 0)
local profInfo = Button(profBody, "In chat", 70, 20, function() NC:RunCommand(NC.selected, "botprof") end)
profInfo:SetPoint("LEFT", learnButton, "RIGHT", 4, 0)

local function CommandName(name)
    return string.lower(string.gsub(name or "", " ", ""))
end

local gLabel = Label(profBody, "GameFontNormalSmall", "Gathering:")
gLabel:SetPoint("TOPLEFT", 2, -52)
local gatherButtons = {}
for i, name in ipairs(GATHERING) do
    local b = Button(profBody, name, 90, 18, function()
        local p = NC.prof
        if p then NC:RunCommand(NC.selected, "botprof set " .. CommandName(name) .. " " .. CommandName(p.craftName)) end
    end)
    b:SetPoint("LEFT", gLabel, "RIGHT", 6 + (i - 1) * 92, 0)
    gatherButtons[i] = b
end

local cLabel = Label(profBody, "GameFontNormalSmall", "Crafting:")
cLabel:SetPoint("TOPLEFT", 2, -74)
local craftButtons = {}
for i, name in ipairs(CRAFTING) do
    local b = Button(profBody, name, 104, 18, function()
        local p = NC.prof
        if p then NC:RunCommand(NC.selected, "botprof set " .. CommandName(p.gatherName) .. " " .. CommandName(name)) end
    end)
    local col, line = (i - 1) % 5, math.floor((i - 1) / 5)
    b:SetPoint("TOPLEFT", cLabel, "TOPLEFT", 64 + col * 98, 2 - line * 20)
    b:GetFontString():SetFontObject(GameFontNormalSmall)
    craftButtons[i] = b
end

local search = CreateFrame("EditBox", "NikoCraftRecipeSearch", profBody, "InputBoxTemplate")
Size(search, 160, 20)
search:SetPoint("TOPLEFT", 8, -122)
search:SetAutoFocus(false)
search:SetMaxLetters(40)
search:SetScript("OnEnterPressed", function(self)
    self:ClearFocus()
    NC:RequestProfessions(NC.selected, self:GetText())
end)
search:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
local searchButton = Button(profBody, "Search", 70, 20, function()
    search:ClearFocus()
    NC:RequestProfessions(NC.selected, search:GetText())
end)
searchButton:SetPoint("LEFT", search, "RIGHT", 6, 0)
local matchText = Label(profBody, "GameFontHighlightSmall")
matchText:SetPoint("LEFT", searchButton, "RIGHT", 8, 0)

local recipeBox = CreateFrame("Frame", nil, profBody)
recipeBox:SetPoint("TOPLEFT", 0, -146)
Size(recipeBox, 564, RECIPE_ROWS * RECIPE_H + 8)
recipeBox:SetBackdrop({
    bgFile = "Interface\\Tooltips\\UI-Tooltip-Background",
    edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
    tile = true, tileSize = 16, edgeSize = 12,
    insets = { left = 3, right = 3, top = 3, bottom = 3 },
})
recipeBox:SetBackdropColor(0, 0, 0, 0.4)

local recipeScroll = CreateFrame("ScrollFrame", "NikoCraftRecipeScroll", recipeBox, "FauxScrollFrameTemplate")
recipeScroll:SetPoint("TOPLEFT", 4, -4)
recipeScroll:SetPoint("BOTTOMRIGHT", -26, 4)

local selectedRecipe
local recipeRows = {}
local UpdateRecipes

for i = 1, RECIPE_ROWS do
    local row = CreateFrame("Button", nil, recipeBox)
    Size(row, 530, RECIPE_H)
    row:SetPoint("TOPLEFT", 4, -4 - (i - 1) * RECIPE_H)
    row:SetHighlightTexture("Interface\\QuestFrame\\UI-QuestTitleHighlight", "ADD")
    row.selected = row:CreateTexture(nil, "BACKGROUND")
    row.selected:SetAllPoints()
    row.selected:SetTexture("Interface\\QuestFrame\\UI-QuestTitleHighlight")
    row.selected:SetBlendMode("ADD")
    row.selected:SetVertexColor(1, 0.8, 0.2, 0.6)
    row.name = Label(row, "GameFontHighlightSmall")
    row.name:SetPoint("LEFT", 4, 0)
    row.name:SetWidth(330)
    row.diff = Label(row, "GameFontHighlightSmall")
    row.diff:SetPoint("LEFT", 340, 0)
    row.diff:SetWidth(70)
    row.make = Label(row, "GameFontHighlightSmall")
    row.make:SetPoint("LEFT", 414, 0)
    row.make:SetWidth(110)
    row:SetScript("OnClick", function(self)
        selectedRecipe = self.spell
        UpdateRecipes()
    end)
    row:SetScript("OnEnter", function(self)
        if not self.item then return end
        GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
        GameTooltip:SetHyperlink("item:" .. self.item .. ":0:0:0:0:0:0:0")
        GameTooltip:Show()
    end)
    row:SetScript("OnLeave", function() GameTooltip:Hide() end)
    recipeRows[i] = row
end

local DIFF_NAMES = { [0] = "orange", [1] = "yellow", [2] = "green", [3] = "grey" }

UpdateRecipes = function()
    local list = NC.prof and NC.prof.recipes or {}
    FauxScrollFrame_Update(recipeScroll, #list, RECIPE_ROWS, RECIPE_H)
    local offset = FauxScrollFrame_GetOffset(recipeScroll)
    for i = 1, RECIPE_ROWS do
        local row = recipeRows[i]
        local r = list[offset + i]
        if r then
            row.spell, row.item = r.spell, r.item
            row.name:SetText(QualityHex(r.quality) .. r.name .. "|r")
            row.diff:SetText((DIFFICULTY[r.difficulty] or "") .. (DIFF_NAMES[r.difficulty] or "") .. "|r")
            row.make:SetText(r.canMake > 0 and ("|cff40ff40can make " .. r.canMake .. "|r") or "|cff808080no materials|r")
            if r.spell == selectedRecipe then row.selected:Show() else row.selected:Hide() end
            row:Show()
        else
            row.spell, row.item = nil, nil
            row:Hide()
        end
    end
end

recipeScroll:SetScript("OnVerticalScroll", function(self, offset)
    FauxScrollFrame_OnVerticalScroll(self, offset, RECIPE_H, UpdateRecipes)
end)

local countBox = CreateFrame("EditBox", "NikoCraftCraftCount", profBody, "InputBoxTemplate")
Size(countBox, 36, 20)
countBox:SetPoint("TOPLEFT", recipeBox, "BOTTOMLEFT", 8, -6)
countBox:SetAutoFocus(false)
countBox:SetNumeric(true)
countBox:SetMaxLetters(3)
countBox:SetText("1")
countBox:SetScript("OnEnterPressed", function(self) self:ClearFocus() end)
countBox:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)

local function Craft(all)
    if not selectedRecipe then
        NC:Print("|cffff8040Pick a recipe in the list first.|r")
        return
    end
    local count = tonumber(countBox:GetText()) or 1
    if all then
        for _, r in ipairs(NC.prof and NC.prof.recipes or {}) do
            if r.spell == selectedRecipe then count = r.canMake end
        end
    end
    if count < 1 then
        NC:Print("|cffff8040You don't have the materials for that.|r")
        return
    end
    NC:RunCommand(NC.selected, "botcraft make " .. selectedRecipe .. " " .. count)
end

local craftButton = Button(profBody, "Craft", 70, 20, function() Craft(false) end)
craftButton:SetPoint("LEFT", countBox, "RIGHT", 6, 0)
local craftAll = Button(profBody, "Craft all", 80, 20, function() Craft(true) end)
craftAll:SetPoint("LEFT", craftButton, "RIGHT", 4, 0)
local craftNote = Label(profBody, "GameFontDisableSmall", "Uses the materials in your bags. The bot needs no forge or anvil.")
craftNote:SetPoint("LEFT", craftAll, "RIGHT", 10, 0)

local function UpdateProfessions()
    local bot = NC.selected and NC.botsByEntry[NC.selected]
    if not NC.selected then
        profNone:SetText("Select one of your bots on the Bots tab.")
        profNone:Show()
        profBody:Hide()
        return
    end
    local p = NC.prof
    if not p then
        profNone:SetText("Loading...")
        profNone:Show()
        profBody:Hide()
        return
    end
    profNone:Hide()
    profBody:Show()
    local name = bot and bot.name or (NC.detail and NC.detail.name) or "?"
    profHead:SetText(string.format("%s:  |cffffffff%s %d/%d|r (gathering %s)   |cffffffff%s %d/%d|r%s", name,
        p.gatherName, p.gatherValue, p.cap, p.gatherOn and "on" or "off", p.craftName, p.craftValue, p.cap,
        p.enabled and "" or "   |cffff4040(professions are turned off on the server)|r"))
    gatherToggle:SetText(p.gatherOn and "Gathering: on" or "Gathering: off")
    for i, b in ipairs(gatherButtons) do Highlight(b, GATHERING[i] == p.gatherName) end
    for i, b in ipairs(craftButtons) do Highlight(b, CRAFTING[i] == p.craftName) end
    local shown = #p.recipes
    matchText:SetText(p.matches > shown and string.format("%d recipes match (showing %d - search to narrow it down)", p.matches, shown)
        or string.format("%d recipes", p.matches))
    UpdateRecipes()
end

-- =================================================================================================
-- World
-- =================================================================================================
local worldPage = pages[4]

local worldLabel = Label(worldPage, "GameFontNormal", "NikoCraft info - the answers show below")
worldLabel:SetPoint("TOPLEFT", 2, -4)
for i, w in ipairs(WORLD) do
    local b = Button(worldPage, w.text, 180, 24, function() NC:RunCommand(NC.selected or 0, w.cmd) end)
    local col, line = (i - 1) % 3, math.floor((i - 1) / 3)
    b:SetPoint("TOPLEFT", worldLabel, "BOTTOMLEFT", col * 188, -8 - line * 30)
    Tooltip(b, w.text, w.help)
end

local runLabel = Label(worldPage, "GameFontNormal", "Run a bot command (with the selected bot)")
runLabel:SetPoint("TOPLEFT", 2, -192)
local runBox = CreateFrame("EditBox", "NikoCraftRunBox", worldPage, "InputBoxTemplate")
Size(runBox, 380, 20)
runBox:SetPoint("TOPLEFT", runLabel, "BOTTOMLEFT", 8, -6)
runBox:SetAutoFocus(false)
runBox:SetMaxLetters(200)
local function RunTyped()
    local text = runBox:GetText()
    runBox:ClearFocus()
    if text and text ~= "" then
        NC:RunCommand(NC.selected or 0, text)
        runBox:SetText("")
    end
end
runBox:SetScript("OnEnterPressed", RunTyped)
runBox:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)
local runButton = Button(worldPage, "Run", 70, 20, RunTyped)
runButton:SetPoint("LEFT", runBox, "RIGHT", 6, 0)
local runHelp = Label(worldPage, "GameFontDisableSmall",
    "For example: npcbot command walk, npcbot distance 20, botcraft potion, ladder. Only bot and NikoCraft commands work here.")
runHelp:SetPoint("TOPLEFT", runBox, "BOTTOMLEFT", -6, -6)
runHelp:SetWidth(560)

-- =================================================================================================
-- updates
-- =================================================================================================
local function UpdateStatus()
    if not NC.serverReady then
        status:SetText("|cffff4040Server not answering|r")
    elseif not NC.serverEnabled then
        status:SetText("|cffff4040Panel turned off on the server|r")
    else
        status:SetText(string.format("%d bot%s", #NC.bots, #NC.bots == 1 and "" or "s"))
    end
end

local function RefreshAll()
    NC:RequestList()
    if NC.selected then
        NC:RequestDetail()
        if currentTab == 3 then NC:RequestProfessions() end
    end
    if currentTab == 2 then NC:RequestTactics() end
end

NC:On("BOTS", function()
    UpdateBotList()
    UpdateStatus()
    if NC.detail then UpdateDetail() end
end)
NC:On("DETAIL", UpdateDetail)
NC:On("TACTICS", UpdateTactics)
NC:On("PROF", UpdateProfessions)
NC:On("HELLO", UpdateStatus)
NC:On("SELECT", function(entry)
    showGear = false
    selectedRecipe = nil
    UpdateBotList()
    UpdateDetail()
    UpdateProfessions()
    if entry and currentTab == 3 then NC:RequestProfessions(entry) end
end)
NC:On("TAB", function(id)
    if id == 1 then
        NC:RequestList()
    elseif id == 2 then
        NC:RequestTactics()
        UpdateTactics()
    elseif id == 3 then
        UpdateProfessions()
        if NC.selected then NC:RequestProfessions() end
    end
end)

-- after a command: look again shortly (the server has applied it by then)
local refreshIn = nil
NC:On("DONE", function()
    refreshIn = 0.3
end)

local sinceList, sinceDetail, sinceOpen = 0, 0, 0
frame:SetScript("OnUpdate", function(self, elapsed)
    sinceList = sinceList + elapsed
    sinceDetail = sinceDetail + elapsed
    sinceOpen = sinceOpen + elapsed
    if refreshIn then
        refreshIn = refreshIn - elapsed
        if refreshIn <= 0 then
            refreshIn = nil
            RefreshAll()
        end
    end
    if currentTab == 1 then
        if sinceList >= 2 then
            sinceList = 0
            NC:RequestList()
        end
        if NC.selected and not showGear and sinceDetail >= 6 then
            sinceDetail = 0
            NC:RequestDetail()
        end
    end
    if not NC.serverReady and sinceOpen >= 5 then
        sinceOpen = -25 -- ask again every 30 s
        NC:Hello()
        NC:Print("|cffff8040The server doesn't answer the panel. Is it the NikoCraft server with NpcBot.NikoCraft.Panel.Enable = 1?|r")
    end
end)

frame:SetScript("OnShow", function()
    PlaySound("igCharacterInfoOpen")
    sinceOpen = 0
    if not NC.serverReady then NC:Hello() end
    ShowTab(currentTab)
    RefreshAll()
    UpdateStatus()
end)
frame:SetScript("OnHide", function()
    PlaySound("igCharacterInfoClose")
end)

-- ---- open / close, position -------------------------------------------------------------------
NC:On("TOGGLE", function()
    if frame:IsShown() then frame:Hide() else frame:Show() end
end)

NC:On("RESET", function()
    frame:ClearAllPoints()
    frame:SetPoint("CENTER")
    if NC.db then NC.db.point = nil end
end)

-- ---- minimap button ---------------------------------------------------------------------------
local mini = CreateFrame("Button", "NikoCraftMinimapButton", Minimap)
Size(mini, 31, 31)
mini:SetFrameStrata("MEDIUM")
mini:SetFrameLevel(8)
mini:SetHighlightTexture("Interface\\Minimap\\UI-Minimap-ZoomButton-Highlight")
local miniIcon = mini:CreateTexture(nil, "BACKGROUND")
miniIcon:SetTexture("Interface\\Icons\\INV_Misc_Head_Human_01")
Size(miniIcon, 20, 20)
miniIcon:SetPoint("TOPLEFT", 7, -5)
local miniBorder = mini:CreateTexture(nil, "OVERLAY")
miniBorder:SetTexture("Interface\\Minimap\\MiniMap-TrackingBorder")
Size(miniBorder, 53, 53)
miniBorder:SetPoint("TOPLEFT")
mini:RegisterForClicks("LeftButtonUp", "RightButtonUp")
mini:RegisterForDrag("LeftButton")

local function PlaceMini(angle)
    mini:ClearAllPoints()
    mini:SetPoint("CENTER", Minimap, "CENTER", math.cos(math.rad(angle)) * 80, math.sin(math.rad(angle)) * 80)
end

mini:SetScript("OnClick", function() NC:Fire("TOGGLE") end)
mini:SetScript("OnEnter", function(self)
    GameTooltip:SetOwner(self, "ANCHOR_LEFT")
    GameTooltip:SetText("NikoCraft")
    GameTooltip:AddLine("Click: your bots panel (/niko)", 1, 1, 1)
    GameTooltip:AddLine("Drag: move this button", 0.7, 0.7, 0.7)
    GameTooltip:Show()
end)
mini:SetScript("OnLeave", function() GameTooltip:Hide() end)
mini:SetScript("OnDragStart", function(self)
    self:SetScript("OnUpdate", function()
        local mx, my = Minimap:GetCenter()
        local px, py = GetCursorPosition()
        local scale = Minimap:GetEffectiveScale()
        local angle = math.deg(math.atan2(py / scale - my, px / scale - mx))
        if NC.db then NC.db.minimapAngle = angle end
        PlaceMini(angle)
    end)
end)
mini:SetScript("OnDragStop", function(self) self:SetScript("OnUpdate", nil) end)

NC:On("LOGIN", function()
    PlaceMini(NC.db.minimapAngle or 200)
    local p = NC.db.point
    if p then
        frame:ClearAllPoints()
        frame:SetPoint(p[1], UIParent, p[2], p[3], p[4])
    end
end)
