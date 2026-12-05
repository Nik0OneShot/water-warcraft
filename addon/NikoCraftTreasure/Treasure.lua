--[[
  NikoCraft Treasure (docs/TREASURE.md).

  Minichests hide across the world; each gives experience, gold, gear and Glimmershards - the currency spent here.
  One window, three tabs:
    Shop            what Glimmershards buy: talent points past the 100, skill points, the Bottomless Bag, the
                    Glimmerweave Bag, Treasure Compass ranks, a mount, a tabard, a title
    Bottomless Bag  everything in it (loot that didn't fit goes in by itself) - Take puts one back in your bags;
                    Alt+click an item in your bags (with this tab open) to put it in
    Minichests      how many you found, zone by zone

  Opens with /treasure, the minimap button, or a right-click on the Bottomless Bag in your bags.

  The treasure sense: near a minichest you can open, a marker under the minimap shows how near - within 200, 100, 50,
  25, 10 yards (as far as your Treasure Compass hears), cool blue far off, gold close, pulsing within 10. The server
  says when it changes (with the coin sound and a line in the chat when you get warmer).

  The server decides (sylcore game/AI/NpcBots/nikocraft_treasure.cpp); this window asks. "NCTR" addon whispers:
    to the server:   "?"                    the shop's state
                     "B<offer>"             buy an offer
                     "L"                    the Bottomless Bag's contents
                     "W<item>"              take an item out (its id from an E line)
                     "D<bag>\t<slot>"       put a bag item in (bag 0 the backpack, 1-4 the bags; slot from 1)
    from the server: "S<shards>\t<talents bought>\t<skill points bought>\t<compass rank>\t<has the bag 0/1>\t<found>\t<total>"
                     "I<offer>\t<price>\t<can buy 0/1>\t<name>\t<what>"   one per offer
                     "Z<zone>\t<name>\t<found>\t<total>" ... "z"           the minichests by zone, then the end
                     "E<item>\t<entry>\t<count>" ... "e"                    the Bottomless Bag's items, then the end
                     "R1\t<text>" / "R0\t<text>"                            done / not done, and why
                     "H<yards>\t<U|D|->"                                    the treasure sense: within this many yards (0: none),
                                                                            above you, below you, or neither
]]

local PREFIX = "NCTR"
NikoCraftTreasure = NikoCraftTreasure or {}
local T = NikoCraftTreasure

T.SHARD = 930300
T.BOTTOMLESS_BAG = 930301
T.COMPASS_YARDS = { [0] = 25, 50, 100, 200 }
T.ICONS = {
    [1] = "Interface\\Icons\\INV_Misc_Book_09",
    [2] = "Interface\\Icons\\INV_Misc_Book_11",
    [3] = "Interface\\Icons\\INV_Misc_Bag_EnchantedMageweave",
    [4] = "Interface\\Icons\\INV_Misc_Bag_EnchantedRunecloth",
    [5] = "Interface\\Icons\\INV_Misc_Spyglass_02",
    [6] = "Interface\\Icons\\Ability_Mount_JungleTiger",
    [7] = "Interface\\Icons\\INV_Shirt_GuildTabard_01",
    [8] = "Interface\\Icons\\INV_Scroll_11",
}
T.SHARD_ICON = "Interface\\Icons\\INV_Misc_Gem_Pearl_04"

T.state = { shards = 0, talents = 0, perks = 0, compass = 0, bottomless = false, found = 0, total = 0 }
T.offers = {}           -- in the server's order: { id, price, can, name, what }
T.zones = {}            -- { id, name, found, total }, by name
T.items = {}            -- the Bottomless Bag: { guid, entry, count }
T.tab = 1
T.status = ""

local incomingOffers, incomingZones, incomingItems = nil, nil, nil

local function Send(body)
    SendAddonMessage(PREFIX, body, "WHISPER", UnitName("player"))
end
T.Send = Send

local function Chat(text)
    DEFAULT_CHAT_FRAME:AddMessage("|cffffd200Treasure:|r " .. text)
end

local function Split(s)
    local out = {}
    for part in string.gmatch(s .. "\t", "([^\t]*)\t") do
        table.insert(out, part)
    end
    return out
end

-- ---- the window ----
local frame = CreateFrame("Frame", "NikoCraftTreasureFrame", UIParent)
frame:SetWidth(560)
frame:SetHeight(470)
frame:SetPoint("CENTER", UIParent, "CENTER", 0, 40)
frame:SetFrameStrata("DIALOG")
frame:SetBackdrop({ bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background", edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Border",
    tile = true, tileSize = 32, edgeSize = 32, insets = { left = 11, right = 12, top = 12, bottom = 11 } })
frame:EnableMouse(true)
frame:SetMovable(true)
frame:SetClampedToScreen(true)
frame:RegisterForDrag("LeftButton")
frame:SetScript("OnDragStart", function(self) self:StartMoving() end)
frame:SetScript("OnDragStop", function(self) self:StopMovingOrSizing() end)
frame:Hide()
table.insert(UISpecialFrames, "NikoCraftTreasureFrame")     -- Escape closes it
T.frame = frame

local title = frame:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
title:SetPoint("TOP", frame, "TOP", 0, -18)
title:SetText("Treasure")

local close = CreateFrame("Button", "NikoCraftTreasureClose", frame, "UIPanelCloseButton")
close:SetPoint("TOPRIGHT", frame, "TOPRIGHT", -6, -6)

-- the Glimmershards you have
local shardIcon = frame:CreateTexture(nil, "ARTWORK")
shardIcon:SetWidth(20)
shardIcon:SetHeight(20)
shardIcon:SetPoint("TOPLEFT", frame, "TOPLEFT", 24, -20)
shardIcon:SetTexture(T.SHARD_ICON)
T.shardIcon = shardIcon
local shardText = frame:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
shardText:SetPoint("LEFT", shardIcon, "RIGHT", 6, 0)
T.shardText = shardText

-- the tabs
T.tabButtons = {}
local TAB_NAMES = { "Shop", "Bottomless Bag", "Minichests" }
for i, name in ipairs(TAB_NAMES) do
    local b = CreateFrame("Button", "NikoCraftTreasureTab" .. i, frame, "UIPanelButtonTemplate")
    b:SetWidth(150)
    b:SetHeight(24)
    b:SetPoint("TOP", frame, "TOP", (i - 2) * 160, -46)
    b:SetText(name)
    b:SetScript("OnClick", function() T.SelectTab(i) end)
    T.tabButtons[i] = b
end

local pages = {}
for i = 1, 3 do
    local p = CreateFrame("Frame", "NikoCraftTreasurePage" .. i, frame)
    p:SetPoint("TOPLEFT", frame, "TOPLEFT", 16, -76)
    p:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", -16, 40)
    p:Hide()
    pages[i] = p
end
T.pages = pages

-- the line at the bottom: what the server said
local statusText = frame:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
statusText:SetPoint("BOTTOM", frame, "BOTTOM", 0, 20)
statusText:SetWidth(520)
T.statusText = statusText

-- ---- Shop ----
T.offerRows = {}
for i = 1, 8 do
    local row = CreateFrame("Frame", nil, pages[1])
    row:SetHeight(42)
    row:SetPoint("TOPLEFT", pages[1], "TOPLEFT", 4, -(i - 1) * 43)
    row:SetPoint("RIGHT", pages[1], "RIGHT", -4, 0)
    local icon = row:CreateTexture(nil, "ARTWORK")
    icon:SetWidth(34)
    icon:SetHeight(34)
    icon:SetPoint("LEFT", row, "LEFT", 4, 0)
    row.icon = icon
    local name = row:CreateFontString(nil, "OVERLAY", "GameFontNormal")
    name:SetPoint("TOPLEFT", icon, "TOPRIGHT", 8, 0)
    name:SetWidth(320)
    name:SetJustifyH("LEFT")
    row.name = name
    local what = row:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    what:SetPoint("TOPLEFT", name, "BOTTOMLEFT", 0, -2)
    what:SetWidth(320)
    what:SetJustifyH("LEFT")
    row.what = what
    local price = row:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
    price:SetPoint("RIGHT", row, "RIGHT", -96, 0)
    price:SetJustifyH("RIGHT")
    row.price = price
    local buy = CreateFrame("Button", "NikoCraftTreasureBuy" .. i, row, "UIPanelButtonTemplate")
    buy:SetWidth(80)
    buy:SetHeight(22)
    buy:SetPoint("RIGHT", row, "RIGHT", -6, 0)
    buy:SetText("Buy")
    buy:SetScript("OnClick", function() T.Buy(i) end)
    row.buy = buy
    row:Hide()
    T.offerRows[i] = row
end

function T.Buy(i)
    local o = T.offers[i]
    if not o or not o.can or T.state.shards < o.price then
        return
    end
    T.status = "Buying " .. o.name .. "..."
    T.Refresh()
    Send("B" .. o.id)
end

-- ---- the Bottomless Bag ----
local BAG_ROWS = 8
local bagScroll = CreateFrame("ScrollFrame", "NikoCraftTreasureBagScroll", pages[2], "FauxScrollFrameTemplate")
bagScroll:SetPoint("TOPLEFT", pages[2], "TOPLEFT", 0, -4)
bagScroll:SetPoint("BOTTOMRIGHT", pages[2], "BOTTOMRIGHT", -26, 40)
bagScroll:SetScript("OnVerticalScroll", function(self, offset)
    FauxScrollFrame_OnVerticalScroll(self, offset, 38, T.Refresh)
end)
T.bagScroll = bagScroll
T.itemRows = {}
for i = 1, BAG_ROWS do
    local row = CreateFrame("Button", "NikoCraftTreasureItem" .. i, pages[2])
    row:SetHeight(36)
    row:SetPoint("TOPLEFT", pages[2], "TOPLEFT", 4, -4 - (i - 1) * 38)
    row:SetPoint("RIGHT", pages[2], "RIGHT", -30, 0)
    local icon = row:CreateTexture(nil, "ARTWORK")
    icon:SetWidth(32)
    icon:SetHeight(32)
    icon:SetPoint("LEFT", row, "LEFT", 2, 0)
    row.icon = icon
    local name = row:CreateFontString(nil, "OVERLAY", "GameFontNormal")
    name:SetPoint("LEFT", icon, "RIGHT", 8, 0)
    name:SetWidth(300)
    name:SetJustifyH("LEFT")
    row.name = name
    local take = CreateFrame("Button", "NikoCraftTreasureTake" .. i, row, "UIPanelButtonTemplate")
    take:SetWidth(70)
    take:SetHeight(22)
    take:SetPoint("RIGHT", row, "RIGHT", -2, 0)
    take:SetText("Take")
    take:SetScript("OnClick", function() T.Take(i) end)
    row.take = take
    row:SetScript("OnEnter", function(self)
        if self.entry then
            GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
            GameTooltip:SetHyperlink("item:" .. self.entry)
            GameTooltip:Show()
        end
    end)
    row:SetScript("OnLeave", function() GameTooltip:Hide() end)
    row:Hide()
    T.itemRows[i] = row
end
local bagHint = pages[2]:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
bagHint:SetPoint("BOTTOMLEFT", pages[2], "BOTTOMLEFT", 4, 6)
bagHint:SetWidth(520)
bagHint:SetJustifyH("LEFT")
T.bagHint = bagHint

function T.Take(i)
    local item = T.items[FauxScrollFrame_GetOffset(bagScroll) + i]
    if not item then
        return
    end
    T.status = "Taking it out..."
    T.Refresh()
    Send("W" .. item.guid)
end

-- ---- Minichests ----
local ZONE_ROWS = 14
local chestSummary = pages[3]:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
chestSummary:SetPoint("TOPLEFT", pages[3], "TOPLEFT", 4, -4)
chestSummary:SetWidth(520)
chestSummary:SetJustifyH("LEFT")
T.chestSummary = chestSummary
local zoneScroll = CreateFrame("ScrollFrame", "NikoCraftTreasureZoneScroll", pages[3], "FauxScrollFrameTemplate")
zoneScroll:SetPoint("TOPLEFT", pages[3], "TOPLEFT", 0, -58)
zoneScroll:SetPoint("BOTTOMRIGHT", pages[3], "BOTTOMRIGHT", -26, 0)
zoneScroll:SetScript("OnVerticalScroll", function(self, offset)
    FauxScrollFrame_OnVerticalScroll(self, offset, 18, T.Refresh)
end)
T.zoneScroll = zoneScroll
T.zoneRows = {}
for i = 1, ZONE_ROWS do
    local name = pages[3]:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    name:SetPoint("TOPLEFT", pages[3], "TOPLEFT", 8, -58 - (i - 1) * 18)
    name:SetWidth(340)
    name:SetJustifyH("LEFT")
    local count = pages[3]:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    count:SetPoint("TOPLEFT", pages[3], "TOPLEFT", 360, -58 - (i - 1) * 18)
    count:SetWidth(120)
    count:SetJustifyH("RIGHT")
    T.zoneRows[i] = { name = name, count = count }
end

-- ---- showing it ----
local function ItemName(entry)
    local name, _, quality = GetItemInfo(entry)
    if not name then
        return "Item #" .. entry, nil
    end
    local _, _, _, hex = GetItemQualityColor(quality or 1)
    return name, hex
end

function T.Refresh()
    local s = T.state
    T.shardText:SetText(s.shards .. " Glimmershards")
    T.statusText:SetText(T.status)
    for i, b in ipairs(T.tabButtons) do
        if i == T.tab then b:LockHighlight() else b:UnlockHighlight() end
    end
    for i, p in ipairs(T.pages) do
        if i == T.tab then p:Show() else p:Hide() end
    end
    -- the shop
    for i, row in ipairs(T.offerRows) do
        local o = T.offers[i]
        if o then
            row.icon:SetTexture(T.ICONS[o.id] or T.SHARD_ICON)
            row.name:SetText(o.name)
            row.what:SetText(o.what)
            if o.can then
                row.price:SetText(o.price .. " shards")
            else
                row.price:SetText(o.id == 5 and "Best rank" or "Owned")
            end
            if o.can and s.shards >= o.price then row.buy:Enable() else row.buy:Disable() end
            row:Show()
        else
            row:Hide()
        end
    end
    -- the Bottomless Bag
    FauxScrollFrame_Update(bagScroll, #T.items, BAG_ROWS, 38)
    local offset = FauxScrollFrame_GetOffset(bagScroll)
    for i, row in ipairs(T.itemRows) do
        local item = T.items[offset + i]
        if item and s.bottomless then
            local name, hex = ItemName(item.entry)
            row.entry = item.entry
            row.icon:SetTexture(GetItemIcon(item.entry) or "Interface\\Icons\\INV_Misc_QuestionMark")
            row.name:SetText((hex or "") .. name .. (hex and "|r" or "") .. (item.count > 1 and (" x" .. item.count) or ""))
            row:Show()
        else
            row.entry = nil
            row:Hide()
        end
    end
    if not s.bottomless then
        T.bagHint:SetText("You have no Bottomless Bag yet - it's in the Shop. With it, loot that doesn't fit in your bags goes in by itself, and stays.")
    elseif #T.items == 0 then
        T.bagHint:SetText("Empty. Loot that doesn't fit in your bags goes in by itself; Alt+click an item in your bags (this tab open) to put it in.")
    else
        T.bagHint:SetText(#T.items .. " item(s). Take puts one back in your bags; Alt+click an item in your bags (this tab open) to put it in.")
    end
    -- the minichests
    T.chestSummary:SetText(string.format("Minichests found: %d of %d. Each refills a week after you open it.\n" ..
        "Treasure Compass rank %d: you hear a minichest from %d yards away.", s.found, s.total, s.compass, T.COMPASS_YARDS[s.compass] or 25))
    FauxScrollFrame_Update(zoneScroll, #T.zones, ZONE_ROWS, 18)
    local zoneOffset = FauxScrollFrame_GetOffset(zoneScroll)
    local here = GetRealZoneText and GetRealZoneText() or nil
    for i, row in ipairs(T.zoneRows) do
        local z = T.zones[zoneOffset + i]
        if z then
            local color = z.found >= z.total and "|cff40ff40" or (z.name == here and "|cffffd200" or "")
            row.name:SetText(color .. z.name .. (z.name == here and " (you are here)" or "") .. (color ~= "" and "|r" or ""))
            row.count:SetText(z.found .. " / " .. z.total)
            row.name:Show()
            row.count:Show()
        else
            row.name:Hide()
            row.count:Hide()
        end
    end
end

function T.SelectTab(i)
    T.tab = i
    if i == 2 then
        Send("L")
    end
    T.Refresh()
end

function T.Open(tab)
    T.status = ""
    T.tab = tab or T.tab
    Send("?")
    if T.tab == 2 then
        Send("L")
    end
    T.Refresh()
    frame:Show()
end

function T.Toggle()
    if frame:IsShown() then
        frame:Hide()
    else
        T.Open()
    end
end

-- ---- the treasure sense: how near a minichest is ----
T.SENSE_COLORS = {
    [200] = { 0.45, 0.55, 1.0 }, [100] = { 0.55, 0.75, 1.0 }, [50] = { 1.0, 0.85, 0.45 }, [25] = { 1.0, 0.65, 0.15 }, [10] = { 1.0, 0.85, 0.0 },
}
T.SENSE_STEPS = { 200, 100, 50, 25, 10 }
T.sense = 0

local sense = CreateFrame("Frame", "NikoCraftTreasureSense", UIParent)
sense:SetWidth(230)
sense:SetHeight(40)
sense:SetPoint("TOP", UIParent, "TOP", 0, -96)        -- the top middle: clear of the minimap and the quest list
sense:SetClampedToScreen(true)
sense:SetMovable(true)
sense:RegisterForDrag("LeftButton")
sense:SetScript("OnDragStart", function(self) self:StartMoving() end)
sense:SetScript("OnDragStop", function(self)
    self:StopMovingOrSizing()
    local db = rawget(_G, "NCTreasureDB")
    if type(db) == "table" then
        local point, _, rel, x, y = self:GetPoint()
        db.sensePoint = { point, rel, x, y }
    end
end)
sense:SetFrameStrata("MEDIUM")
sense:SetBackdrop({ bgFile = "Interface\\Tooltips\\UI-Tooltip-Background", edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
    tile = true, tileSize = 16, edgeSize = 12, insets = { left = 3, right = 3, top = 3, bottom = 3 } })
sense:SetBackdropColor(0, 0, 0, 0.7)
sense:Hide()
T.senseFrame = sense
local senseIcon = sense:CreateTexture(nil, "ARTWORK")
senseIcon:SetWidth(26)
senseIcon:SetHeight(26)
senseIcon:SetPoint("LEFT", sense, "LEFT", 7, 0)
senseIcon:SetTexture("Interface\\Icons\\INV_Box_02")
T.senseIcon = senseIcon
local senseText = sense:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
senseText:SetPoint("TOPLEFT", senseIcon, "TOPRIGHT", 6, 0)
senseText:SetWidth(190)
senseText:SetJustifyH("LEFT")
senseText:SetNonSpaceWrap(false)
T.senseText = senseText
-- five pips: one more lit each band nearer
T.sensePips = {}
for i = 1, 5 do
    local pip = sense:CreateTexture(nil, "ARTWORK")
    pip:SetWidth(16)
    pip:SetHeight(5)
    pip:SetPoint("BOTTOMLEFT", senseIcon, "BOTTOMRIGHT", 6 + (i - 1) * 20, 1)
    pip:SetTexture("Interface\\Buttons\\WHITE8X8")
    T.sensePips[i] = pip
end
local pulse = 0
sense:SetScript("OnUpdate", function(self, elapsed)
    if T.sense ~= 10 then
        return
    end
    pulse = pulse + (elapsed or 0)
    local a = 0.55 + 0.45 * math.abs(math.sin(pulse * 4))
    T.senseIcon:SetAlpha(a)
end)
sense:SetScript("OnEnter", function(self)
    GameTooltip:SetOwner(self, "ANCHOR_LEFT")
    GameTooltip:SetText("Treasure sense")
    GameTooltip:AddLine("A minichest you haven't opened is near. The nearer you get, the more pips light up; the Treasure Compass (the shop) hears from further away.", 1, 1, 1, true)
    GameTooltip:AddLine("Drag: move this marker", 0.7, 0.7, 0.7)
    GameTooltip:Show()
end)
sense:SetScript("OnLeave", function() GameTooltip:Hide() end)
sense:EnableMouse(true)

function T.SetSense(yards, vertical)
    T.sense = yards or 0
    T.senseVertical = vertical
    if T.sense <= 0 then
        sense:Hide()
        return
    end
    local c = T.SENSE_COLORS[T.sense] or T.SENSE_COLORS[200]
    local where = vertical == "U" and " - above you" or vertical == "D" and " - below you" or ""
    T.senseText:SetText((T.sense <= 10 and "Treasure: right here!" or ("Treasure: within " .. T.sense .. " yd")) .. where)
    T.senseText:SetTextColor(c[1], c[2], c[3])
    sense:SetBackdropBorderColor(c[1], c[2], c[3])
    local lit = 0
    for i, step in ipairs(T.SENSE_STEPS) do
        if T.sense <= step then
            lit = i
        end
    end
    T.senseLit = lit
    for i, pip in ipairs(T.sensePips) do
        if i <= lit then pip:SetVertexColor(c[1], c[2], c[3], 1) else pip:SetVertexColor(0.25, 0.25, 0.25, 0.8) end
    end
    T.senseIcon:SetAlpha(1)
    sense:Show()
end

-- ---- the server's messages ----
function T.Read(msg)
    local kind, rest = string.sub(msg, 1, 1), string.sub(msg, 2)
    local f = Split(rest)
    if kind == "S" then
        local s = T.state
        s.shards, s.talents, s.perks = tonumber(f[1]) or 0, tonumber(f[2]) or 0, tonumber(f[3]) or 0
        s.compass, s.bottomless = tonumber(f[4]) or 0, f[5] == "1"
        s.found, s.total = tonumber(f[6]) or 0, tonumber(f[7]) or 0
        incomingOffers, incomingZones = {}, {}
    elseif kind == "I" then
        incomingOffers = incomingOffers or {}
        table.insert(incomingOffers, { id = tonumber(f[1]) or 0, price = tonumber(f[2]) or 0, can = f[3] == "1", name = f[4] or "?", what = f[5] or "" })
        T.offers = incomingOffers
    elseif kind == "Z" then
        incomingZones = incomingZones or {}
        table.insert(incomingZones, { id = tonumber(f[1]) or 0, name = f[2] or "?", found = tonumber(f[3]) or 0, total = tonumber(f[4]) or 0 })
    elseif kind == "z" then
        local zones = incomingZones or {}
        table.sort(zones, function(a, b) return a.name < b.name end)
        T.zones = zones
        incomingZones = nil
    elseif kind == "E" then
        incomingItems = incomingItems or {}
        table.insert(incomingItems, { guid = f[1], entry = tonumber(f[2]) or 0, count = tonumber(f[3]) or 1 })
    elseif kind == "e" then
        T.items = incomingItems or {}
        incomingItems = nil
    elseif kind == "H" then
        T.SetSense(tonumber(f[1]) or 0, f[2])
        return
    elseif kind == "R" then
        local ok, text = string.match(rest, "^([01])\t(.*)$")
        if not ok then
            return
        end
        T.status = (ok == "1" and "|cff40ff40" or "|cffff4040") .. text .. "|r"
        if ok == "0" and not frame:IsShown() then
            Chat(text)
        end
    else
        return
    end
    if frame:IsShown() then
        T.Refresh()
    end
end

-- ---- the minimap button ----
local mini = CreateFrame("Button", "NikoCraftTreasureMinimapButton", Minimap)
mini:SetWidth(31)
mini:SetHeight(31)
mini:SetFrameStrata("MEDIUM")
mini:SetFrameLevel(8)
mini:SetHighlightTexture("Interface\\Minimap\\UI-Minimap-ZoomButton-Highlight")
local miniIcon = mini:CreateTexture(nil, "BACKGROUND")
miniIcon:SetTexture("Interface\\Icons\\INV_Box_02")
miniIcon:SetWidth(20)
miniIcon:SetHeight(20)
miniIcon:SetPoint("TOPLEFT", mini, "TOPLEFT", 7, -5)
local miniBorder = mini:CreateTexture(nil, "OVERLAY")
miniBorder:SetTexture("Interface\\Minimap\\MiniMap-TrackingBorder")
miniBorder:SetWidth(53)
miniBorder:SetHeight(53)
miniBorder:SetPoint("TOPLEFT", mini, "TOPLEFT", 0, 0)
mini:RegisterForClicks("LeftButtonUp")
mini:RegisterForDrag("LeftButton")
T.minimapButton = mini

local function PlaceMini(angle)
    mini:ClearAllPoints()
    mini:SetPoint("CENTER", Minimap, "CENTER", math.cos(math.rad(angle)) * 80, math.sin(math.rad(angle)) * 80)
end
PlaceMini(240)

mini:SetScript("OnClick", function() T.Toggle() end)
mini:SetScript("OnEnter", function(self)
    GameTooltip:SetOwner(self, "ANCHOR_LEFT")
    GameTooltip:SetText("Treasure")
    GameTooltip:AddLine("Click: the Glimmershard shop, your Bottomless Bag, the minichests you found (/treasure)", 1, 1, 1, true)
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
        local db = rawget(_G, "NCTreasureDB")
        if db then db.minimapAngle = angle end
        PlaceMini(angle)
    end)
end)
mini:SetScript("OnDragStop", function(self) self:SetScript("OnUpdate", nil) end)

-- ---- the bags: a right-click on the Bottomless Bag opens it; Alt+click puts an item in ----
function T.OnUseContainerItem(bag, slot)
    if GetContainerItemID(bag, slot) == T.BOTTOMLESS_BAG then
        T.Open(2)
    end
end

function T.OnModifiedClick(button, bag, slot)
    if button ~= "LeftButton" or not IsAltKeyDown() or not frame:IsShown() or T.tab ~= 2 or not T.state.bottomless then
        return false
    end
    local id = GetContainerItemID(bag, slot)
    if not id or id == T.BOTTOMLESS_BAG then
        return false
    end
    T.status = "Putting it in..."
    T.Refresh()
    Send("D" .. bag .. "\t" .. slot)
    return true
end

hooksecurefunc("UseContainerItem", function(bag, slot) T.OnUseContainerItem(bag, slot) end)
hooksecurefunc("ContainerFrameItemButton_OnModifiedClick", function(self, button)
    local parent = self and self:GetParent()
    if parent then
        T.OnModifiedClick(button, parent:GetID(), self:GetID())
    end
end)

-- ---- events ----
local events = CreateFrame("Frame")
events:RegisterEvent("CHAT_MSG_ADDON")
events:RegisterEvent("PLAYER_LOGIN")
events:SetScript("OnEvent", function(_, event, prefix, msg)
    if event == "CHAT_MSG_ADDON" then
        if prefix == PREFIX and msg then
            T.Read(msg)
        end
    elseif event == "PLAYER_LOGIN" then
        local db = rawget(_G, "NCTreasureDB")
        if type(db) ~= "table" then
            db = {}
            rawset(_G, "NCTreasureDB", db)
        end
        PlaceMini(db.minimapAngle or 240)
        local sp = db.sensePoint
        if type(sp) == "table" and sp[1] then
            sense:ClearAllPoints()
            sense:SetPoint(sp[1], UIParent, sp[2] or sp[1], sp[3] or 0, sp[4] or 0)
        end
    end
end)

SLASH_NCTREASURE1 = "/treasure"
SlashCmdList["NCTREASURE"] = function() T.Toggle() end
