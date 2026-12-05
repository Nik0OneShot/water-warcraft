--[[
  NikoCraft Challenge - the window at a dungeon or raid portal, the Mythic+ timer and the roguelike's panels
  (docs/SCALING.md, docs/CHALLENGE.md, docs/ROGUELIKE.md).

  The server (sylcore game/AI/NpcBots/nikocraft_portal.h - the protocol is described there) whispers us addon messages
  with the prefix NCChal, tab separated:
    O  the window at a portal: Normal, Heroic, Scaled to you, Mythic+, a roguelike run - and a raid's size
    M  the Mythic+ timer (R its results, H hide it)
    F  the roguelike run panel, B its boon cards, E the run is over
    L* the leaderboard: the season, the top scores, each place's best run, your keystones
  and we answer the same way: E (enter), C (cancel), P (take a boon), Q (end the run), S (send me what's showing),
  L (the leaderboard - also /mplus).
]]

local PREFIX = "NCChal"
local NCC = {}
NikoCraftChallenge = NCC

NCC.portal = nil        -- the window's last O message, parsed
NCC.mode = nil          -- the mode picked in it
NCC.size = 10
NCC.timer = nil         -- the Mythic+ timer: { name, key, affixes, limit, elapsed, deaths, down, total, penalty, at }
NCC.run = nil           -- the roguelike run: { floor, seed, marks, boons }
NCC.boons = nil         -- the boon cards on offer (spell ids; empty: none left)
NCC.board = nil         -- the leaderboard as it comes in

NCC.MODE = { NORMAL = 1, HEROIC = 2, SCALED = 3, MYTHIC = 4, ROGUE = 5 }

local function Send(text)
    SendAddonMessage(PREFIX, text, "WHISPER", UnitName("player"))
end
NCC.Send = Send

local function Split(text)
    local out, start = {}, 1
    while true do
        local i = string.find(text, "\t", start, true)
        if not i then
            table.insert(out, string.sub(text, start))
            return out
        end
        table.insert(out, string.sub(text, start, i - 1))
        start = i + 1
    end
end

local function Numbers(list)
    local out = {}
    for v in string.gmatch(list or "", "%d+") do
        local n = tonumber(v)
        if n and n > 0 then table.insert(out, n) end
    end
    return out
end

function NCC.Clock(seconds)
    seconds = math.max(0, math.floor(seconds or 0))
    return string.format("%d:%02d", math.floor(seconds / 60), seconds % 60)
end

local function Window(name, width, height, title)
    local f = CreateFrame("Frame", name, UIParent)
    f:SetWidth(width)
    f:SetHeight(height)
    f:SetPoint("CENTER", UIParent, "CENTER", 0, 80)
    f:SetFrameStrata("DIALOG")
    f:SetBackdrop({ bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background", edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Border",
        tile = true, tileSize = 32, edgeSize = 32, insets = { left = 11, right = 12, top = 12, bottom = 11 } })
    f:EnableMouse(true)
    f:SetMovable(true)
    f:RegisterForDrag("LeftButton")
    f:SetScript("OnDragStart", function(self) self:StartMoving() end)
    f:SetScript("OnDragStop", function(self) self:StopMovingOrSizing() end)
    f.title = f:CreateFontString(nil, "ARTWORK", "GameFontNormalLarge")
    f.title:SetPoint("TOP", f, "TOP", 0, -18)
    f.title:SetText(title or "")
    f:Hide()
    table.insert(UISpecialFrames, name)
    return f
end

local function Button(parent, text, width, onClick)
    local b = CreateFrame("Button", nil, parent, "UIPanelButtonTemplate")
    b:SetWidth(width or 100)
    b:SetHeight(22)
    b:SetText(text)
    b:SetScript("OnClick", onClick)
    return b
end

-- ---- the window at the portal ------------------------------------------------------------------
local portal = Window("NikoCraftChallengePortal", 360, 300, "")
NCC.portalFrame = portal
portal.subtitle = portal:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
portal.subtitle:SetPoint("TOP", portal.title, "BOTTOM", 0, -4)
portal.options = {}
portal.sizes = {}
portal.status = portal:CreateFontString(nil, "ARTWORK", "GameFontNormalSmall")
portal.status:SetPoint("BOTTOM", portal, "BOTTOM", 0, 44)

local function Pick(mode)
    NCC.mode = mode
    for _, o in ipairs(portal.options) do
        o:SetChecked(o.mode == mode)
    end
end

local function PickSize(size)
    NCC.size = size
    for _, s in ipairs(portal.sizes) do
        s:SetChecked(s.size == size)
    end
end

local function Option(i)
    local o = portal.options[i]
    if not o then
        o = CreateFrame("CheckButton", nil, portal, "UIRadioButtonTemplate")
        o:SetPoint("TOPLEFT", portal, "TOPLEFT", 24, -56 - (i - 1) * 34)
        o.label = o:CreateFontString(nil, "ARTWORK", "GameFontNormal")
        o.label:SetPoint("TOPLEFT", o, "TOPRIGHT", 4, 2)
        o.detail = o:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
        o.detail:SetPoint("TOPLEFT", o.label, "BOTTOMLEFT", 0, -2)
        o:SetScript("OnClick", function(self) Pick(self.mode) end)
        portal.options[i] = o
    end
    return o
end

for i, size in ipairs({ 10, 25 }) do
    local s = CreateFrame("CheckButton", nil, portal, "UIRadioButtonTemplate")
    s.size = size
    s:SetPoint("BOTTOMLEFT", portal, "BOTTOMLEFT", 24 + (i - 1) * 110, 64)
    s.label = s:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
    s.label:SetPoint("LEFT", s, "RIGHT", 2, 0)
    s.label:SetText(size .. " players")
    s:SetScript("OnClick", function(self) PickSize(self.size) end)
    portal.sizes[i] = s
end

portal.enter = Button(portal, "Enter", 110, function()
    local p = NCC.portal
    if not p or not NCC.mode then return end
    Send(string.format("E\t%d\t%d\t%d", p.trigger, NCC.mode, NCC.size or 10))
    portal:Hide()
end)
portal.enter:SetPoint("BOTTOMRIGHT", portal, "BOTTOM", -6, 16)
portal.cancel = Button(portal, "Cancel", 110, function() portal:Hide() end)
portal.cancel:SetPoint("BOTTOMLEFT", portal, "BOTTOM", 6, 16)
portal.board = Button(portal, "Leaderboard", 90, function() Send("L") end)
portal.board:SetPoint("TOPRIGHT", portal, "TOPRIGHT", -14, -14)
portal:SetScript("OnHide", function()
    if NCC.portal and not NCC.portal.sent then
        NCC.portal.sent = true
        Send("C\t" .. NCC.portal.trigger)
    end
end)
-- Enter shouldn't also send Cancel
local enterClick = portal.enter:GetScript("OnClick")
portal.enter:SetScript("OnClick", function(self)
    if NCC.portal then NCC.portal.sent = true end
    enterClick(self)
end)

function NCC.OpenPortal(f)
    local p = {
        trigger = tonumber(f[2]) or 0, map = tonumber(f[3]) or 0, name = f[4] or "", raid = f[5] == "1", levels = f[6] or "",
        heroic = f[7] == "1", heroicLevel = tonumber(f[8]) or 0, sizes = f[9] or "", scaledLevel = tonumber(f[10]) or 0,
        scaledDefault = f[11] == "1", key = tonumber(f[12]) or 0, affixes = f[13] or "", best = tonumber(f[14]) or 0, rogue = f[15] == "1",
    }
    NCC.portal = p
    portal.title:SetText(p.name)
    portal.subtitle:SetText((p.raid and "Raid" or "Dungeon") .. (p.levels ~= "" and p.levels ~= "0-0" and (" - made for levels " .. p.levels) or ""))
    portal.status:SetText("")
    local list = {}
    table.insert(list, { NCC.MODE.NORMAL, "Normal", "As it was made" .. (p.levels ~= "0-0" and (": levels " .. p.levels) or "") })
    if p.heroic then
        table.insert(list, { NCC.MODE.HEROIC, "Heroic", "Its heroic mode" .. (p.heroicLevel > 0 and (": level " .. p.heroicLevel) or "") })
    end
    table.insert(list, { NCC.MODE.SCALED, "Scaled to you", "Every creature below your level comes up to it (" .. p.scaledLevel .. "); those above keep theirs. A little more loot from each boss" })
    if p.key > 0 then
        local best = p.best > 0 and (" - your best " .. NCC.Clock(p.best / 1000)) or ""
        table.insert(list, { NCC.MODE.MYTHIC, "Mythic+ +" .. p.key, (p.affixes ~= "" and p.affixes or "no affixes") .. best })
    end
    if p.rogue then
        table.insert(list, { NCC.MODE.ROGUE, "Roguelike run", "Alone, floor after floor - your bots wait" })
    end
    for i, entry in ipairs(list) do
        local o = Option(i)
        o.mode = entry[1]
        o.label:SetText(entry[2])
        o.detail:SetText(entry[3])
        o:Show()
    end
    for i = #list + 1, #portal.options do
        portal.options[i]:Hide()
    end
    local hasSizes = p.raid and p.sizes == "10,25"
    for _, s in ipairs(portal.sizes) do
        if hasSizes then s:Show() else s:Hide() end
    end
    PickSize(NCC.size == 25 and hasSizes and 25 or 10)
    Pick((p.key > 0 and NCC.lastMode == NCC.MODE.MYTHIC and NCC.MODE.MYTHIC) or (p.scaledDefault and NCC.MODE.SCALED) or NCC.MODE.NORMAL)
    portal:SetHeight(110 + #list * 34 + (hasSizes and 26 or 0))
    portal:Show()
end

-- ---- the Mythic+ timer -------------------------------------------------------------------------
local timer = CreateFrame("Frame", "NikoCraftChallengeTimer", UIParent)
NCC.timerFrame = timer
timer:SetWidth(220)
timer:SetHeight(92)
timer:SetPoint("TOPRIGHT", UIParent, "TOPRIGHT", -200, -180)
timer:SetBackdrop({ bgFile = "Interface\\Tooltips\\UI-Tooltip-Background", edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
    tile = true, tileSize = 16, edgeSize = 16, insets = { left = 4, right = 4, top = 4, bottom = 4 } })
timer:SetBackdropColor(0, 0, 0, 0.7)
timer:EnableMouse(true)
timer:SetMovable(true)
timer:RegisterForDrag("LeftButton")
timer:SetScript("OnDragStart", function(self) self:StartMoving() end)
timer:SetScript("OnDragStop", function(self) self:StopMovingOrSizing() end)
timer.title = timer:CreateFontString(nil, "ARTWORK", "GameFontNormal")
timer.title:SetPoint("TOPLEFT", timer, "TOPLEFT", 10, -8)
timer.clock = timer:CreateFontString(nil, "ARTWORK", "GameFontNormalLarge")
timer.clock:SetPoint("TOPLEFT", timer.title, "BOTTOMLEFT", 0, -4)
timer.line = timer:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
timer.line:SetPoint("TOPLEFT", timer.clock, "BOTTOMLEFT", 0, -4)
timer.affixes = timer:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
timer.affixes:SetPoint("TOPLEFT", timer.line, "BOTTOMLEFT", 0, -3)
timer:Hide()
local since = 0

function NCC.TimeLeft()
    local t = NCC.timer
    if not t then return 0 end
    local elapsed = t.elapsed + (GetTime() - t.at)
    return t.limit - elapsed
end

function NCC.UpdateTimer()
    local t = NCC.timer
    if not t then return end
    local left = NCC.TimeLeft()
    if left >= 0 then
        timer.clock:SetText(NCC.Clock(left) .. " left")
        timer.clock:SetTextColor(1, left < 60 and 0.3 or 1, left < 60 and 0.3 or 1)
    else
        timer.clock:SetText("Over by " .. NCC.Clock(-left))
        timer.clock:SetTextColor(0.6, 0.6, 0.6)
    end
end

timer:SetScript("OnUpdate", function(self, elapsed)
    since = since + elapsed
    if since < 0.2 then return end
    since = 0
    NCC.UpdateTimer()
end)

function NCC.ShowTimer(f)
    NCC.timer = {
        name = f[2] or "", key = tonumber(f[3]) or 0, affixes = f[4] or "", limit = tonumber(f[5]) or 0, elapsed = tonumber(f[6]) or 0,
        deaths = tonumber(f[7]) or 0, down = tonumber(f[8]) or 0, total = tonumber(f[9]) or 0, penalty = tonumber(f[10]) or 0, at = GetTime(),
    }
    local t = NCC.timer
    timer.title:SetText(t.name .. " +" .. t.key)
    timer.line:SetText(string.format("Bosses %d/%d   Deaths %d (-%ds each)", t.down, t.total, t.deaths, t.penalty))
    timer.affixes:SetText(t.affixes)
    NCC.UpdateTimer()
    timer:Show()
end

function NCC.HideTimer()
    NCC.timer = nil
    timer:Hide()
end

-- ---- the Mythic+ results -----------------------------------------------------------------------
local results = Window("NikoCraftChallengeResults", 320, 170, "Mythic+ complete")
NCC.resultsFrame = results
results.text = results:CreateFontString(nil, "ARTWORK", "GameFontHighlight")
results.text:SetPoint("TOP", results.title, "BOTTOM", 0, -12)
results.text:SetWidth(280)
results.ok = Button(results, "Okay", 100, function() results:Hide() end)
results.ok:SetPoint("BOTTOMRIGHT", results, "BOTTOM", -4, 16)
results.board = Button(results, "Leaderboard", 100, function() Send("L") end)
results.board:SetPoint("BOTTOMLEFT", results, "BOTTOM", 4, 16)

function NCC.ShowResults(f)
    local name, key, time, limit = f[2] or "", tonumber(f[3]) or 0, tonumber(f[4]) or 0, tonumber(f[5]) or 0
    local deaths, change, newName, newLevel = tonumber(f[6]) or 0, tonumber(f[7]) or 0, f[8] or "", tonumber(f[9]) or 0
    local inTime = change > 0
    results.title:SetText(name .. " +" .. key)
    local lines = {
        string.format("%s of %s, %d death%s", NCC.Clock(time), NCC.Clock(limit), deaths, deaths == 1 and "" or "s"),
        inTime and string.format("|cff40ff40In time! The keystone goes up %d.|r", change) or "|cffff6060Too late - the keystone goes down a level.|r",
    }
    if newName ~= "" and newLevel > 0 then
        table.insert(lines, string.format("Your keystone: %s +%d", newName, newLevel))
    end
    results.text:SetText(table.concat(lines, "\n"))
    NCC.HideTimer()
    results:Show()
end

-- ---- the roguelike: the run panel, the boon cards, the run's end ------------------------------
local runFrame = CreateFrame("Frame", "NikoCraftChallengeRun", UIParent)
NCC.runFrame = runFrame
runFrame:SetWidth(220)
runFrame:SetHeight(84)
runFrame:SetPoint("TOPRIGHT", UIParent, "TOPRIGHT", -200, -280)
runFrame:SetBackdrop({ bgFile = "Interface\\Tooltips\\UI-Tooltip-Background", edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
    tile = true, tileSize = 16, edgeSize = 16, insets = { left = 4, right = 4, top = 4, bottom = 4 } })
runFrame:SetBackdropColor(0, 0, 0, 0.7)
runFrame:EnableMouse(true)
runFrame:SetMovable(true)
runFrame:RegisterForDrag("LeftButton")
runFrame:SetScript("OnDragStart", function(self) self:StartMoving() end)
runFrame:SetScript("OnDragStop", function(self) self:StopMovingOrSizing() end)
runFrame.title = runFrame:CreateFontString(nil, "ARTWORK", "GameFontNormal")
runFrame.title:SetPoint("TOPLEFT", runFrame, "TOPLEFT", 10, -8)
runFrame.line = runFrame:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
runFrame.line:SetPoint("TOPLEFT", runFrame.title, "BOTTOMLEFT", 0, -4)
runFrame.icons = {}
runFrame.quit = Button(runFrame, "End run", 80, function() StaticPopup_Show("NIKOCRAFT_END_RUN") end)
runFrame.quit:SetPoint("BOTTOMRIGHT", runFrame, "BOTTOMRIGHT", -8, 8)
runFrame:Hide()

StaticPopupDialogs = StaticPopupDialogs or {}
StaticPopupDialogs["NIKOCRAFT_END_RUN"] = {
    text = "End your roguelike run here? The floors you cleared count as marks.",
    button1 = "End run", button2 = "Keep going",
    OnAccept = function() Send("Q") end,
    timeout = 0, whileDead = true, hideOnEscape = true,
}

local function Icon(parent, i, spell)
    local icon = parent.icons[i]
    if not icon then
        icon = CreateFrame("Button", nil, parent)
        icon:SetWidth(20)
        icon:SetHeight(20)
        icon:SetPoint("BOTTOMLEFT", parent, "BOTTOMLEFT", 10 + (i - 1) * 22, 10)
        icon.tex = icon:CreateTexture(nil, "ARTWORK")
        icon.tex:SetAllPoints(icon)
        icon:SetScript("OnEnter", function(self)
            GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
            GameTooltip:SetHyperlink("spell:" .. self.spell)
            GameTooltip:Show()
        end)
        icon:SetScript("OnLeave", function() GameTooltip:Hide() end)
        parent.icons[i] = icon
    end
    icon.spell = spell
    local _, _, texture = GetSpellInfo(spell)
    icon.tex:SetTexture(texture or "Interface\\Icons\\INV_Misc_QuestionMark")
    icon:Show()
    return icon
end

function NCC.ShowRun(f)
    NCC.run = { floor = tonumber(f[2]) or 1, seed = tonumber(f[3]) or 0, marks = tonumber(f[4]) or 0, boons = Numbers(f[5]) }
    local r = NCC.run
    runFrame.title:SetText("Roguelike - floor " .. r.floor)
    runFrame.line:SetText(string.format("Seed %d   Marks %d   Boons %d", r.seed, r.marks, #r.boons))
    for i, spell in ipairs(r.boons) do
        if i <= 7 then Icon(runFrame, i, spell) end
    end
    for i = #r.boons + 1, #runFrame.icons do
        runFrame.icons[i]:Hide()
    end
    runFrame:Show()
end

local cards = Window("NikoCraftChallengeBoons", 560, 250, "Choose a boon")
NCC.cardsFrame = cards
cards.list = {}
cards.none = cards:CreateFontString(nil, "ARTWORK", "GameFontHighlight")
cards.none:SetPoint("CENTER", cards, "CENTER", 0, 10)
cards.none:SetText("There is no boon left to give you.")
cards.next = Button(cards, "Next floor", 120, function() Send("P\t0"); cards:Hide() end)
cards.next:SetPoint("BOTTOM", cards, "BOTTOM", 0, 16)

-- a spell's description: its tooltip's last line
local scanner = CreateFrame("GameTooltip", "NikoCraftChallengeScanner", UIParent, "GameTooltipTemplate")
function NCC.Describe(spell)
    scanner:SetOwner(UIParent, "ANCHOR_NONE")
    scanner:SetHyperlink("spell:" .. spell)
    local n = scanner:NumLines() or 0
    local line = n > 0 and _G["NikoCraftChallengeScannerTextLeft" .. n]
    local text = line and line:GetText() or ""
    scanner:Hide()
    return text
end

local function Card(i)
    local c = cards.list[i]
    if not c then
        c = CreateFrame("Frame", nil, cards)
        c:SetWidth(124)
        c:SetHeight(170)
        c:SetPoint("TOPLEFT", cards, "TOPLEFT", 18 + (i - 1) * 132, -46)
        c:SetBackdrop({ bgFile = "Interface\\Tooltips\\UI-Tooltip-Background", edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
            tile = true, tileSize = 16, edgeSize = 16, insets = { left = 4, right = 4, top = 4, bottom = 4 } })
        c:SetBackdropColor(0.1, 0.1, 0.2, 0.9)
        c.icon = c:CreateTexture(nil, "ARTWORK")
        c.icon:SetWidth(36)
        c.icon:SetHeight(36)
        c.icon:SetPoint("TOP", c, "TOP", 0, -10)
        c.name = c:CreateFontString(nil, "ARTWORK", "GameFontNormal")
        c.name:SetPoint("TOP", c.icon, "BOTTOM", 0, -4)
        c.name:SetWidth(116)
        c.text = c:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
        c.text:SetPoint("TOP", c.name, "BOTTOM", 0, -4)
        c.text:SetWidth(112)
        c.text:SetHeight(70)
        c.take = Button(c, "Take", 90, function(self) Send("P\t" .. self:GetParent().spell); cards:Hide() end)
        c.take:SetPoint("BOTTOM", c, "BOTTOM", 0, 10)
        c:EnableMouse(true)
        c:SetScript("OnEnter", function(self)
            GameTooltip:SetOwner(self, "ANCHOR_RIGHT")
            GameTooltip:SetHyperlink("spell:" .. self.spell)
            GameTooltip:Show()
        end)
        c:SetScript("OnLeave", function() GameTooltip:Hide() end)
        cards.list[i] = c
    end
    return c
end

function NCC.ShowBoons(f)
    NCC.boons = Numbers(f[2])
    if #NCC.boons == 0 and f[2] ~= "0" then
        NCC.boons = nil
        cards:Hide()                                    -- the offer is gone (taken)
        return
    end
    for i, spell in ipairs(NCC.boons) do
        local c = Card(i)
        c.spell = spell
        local name, _, texture = GetSpellInfo(spell)
        c.icon:SetTexture(texture or "Interface\\Icons\\INV_Misc_QuestionMark")
        c.name:SetText(name or ("Spell " .. spell))
        c.text:SetText(NCC.Describe(spell))
        c:Show()
    end
    for i = #NCC.boons + 1, #cards.list do
        cards.list[i]:Hide()
    end
    if #NCC.boons == 0 then cards.none:Show(); cards.next:Show() else cards.none:Hide(); cards.next:Hide() end
    cards:SetWidth(math.max(300, 36 + math.max(#NCC.boons, 1) * 132))
    cards:Show()
end

local over = Window("NikoCraftChallengeRunOver", 300, 150, "Run over")
NCC.overFrame = over
over.text = over:CreateFontString(nil, "ARTWORK", "GameFontHighlight")
over.text:SetPoint("TOP", over.title, "BOTTOM", 0, -12)
over.text:SetWidth(260)
over.ok = Button(over, "Okay", 100, function() over:Hide() end)
over.ok:SetPoint("BOTTOM", over, "BOTTOM", 0, 16)

function NCC.RunOver(f)
    local cleared, seed, marks, best = tonumber(f[2]) or 0, tonumber(f[3]) or 0, tonumber(f[4]) or 0, tonumber(f[5]) or 0
    NCC.run, NCC.boons = nil, nil
    runFrame:Hide()
    cards:Hide()
    over.text:SetText(string.format("%d floor%s cleared (seed %d)\nMarks: %d   Best: %d floors", cleared, cleared == 1 and "" or "s", seed, marks, best))
    over:Show()
end

-- ---- the leaderboard --------------------------------------------------------------------------
local board = Window("NikoCraftChallengeBoard", 380, 420, "Mythic+")
NCC.boardFrame = board
board.text = board:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
board.text:SetPoint("TOPLEFT", board, "TOPLEFT", 24, -48)
board.text:SetWidth(332)
board.text:SetJustifyH("LEFT")
board.close = Button(board, "Close", 100, function() board:Hide() end)
board.close:SetPoint("BOTTOM", board, "BOTTOM", 0, 16)

function NCC.ShowBoard()
    local b = NCC.board
    if not b then return end
    board.title:SetText("Mythic+ - " .. b.season)
    local lines = {}
    table.insert(lines, b.score > 0 and string.format("|cffffd100Your season score: %d (rank %d)|r", b.score, b.rank)
        or "|cffffd100No keystone finished in time this season yet.|r")
    table.insert(lines, "Titles at 300 (Challenger), 600 (Rival), 1000 (Duelist), 1600 (Vanquisher).")
    table.insert(lines, "")
    if #b.scores > 0 then
        table.insert(lines, "|cffffd100Top scores|r")
        for _, s in ipairs(b.scores) do
            table.insert(lines, string.format("%d. %s - %d", s.rank, s.name, s.score))
        end
        table.insert(lines, "")
    end
    if #b.places > 0 then
        table.insert(lines, "|cffffd100Best runs|r")
        for _, p in ipairs(b.places) do
            table.insert(lines, string.format("%s +%d - %s (%s)", p.place, p.level, NCC.Clock(p.time), p.name))
        end
        table.insert(lines, "")
    end
    table.insert(lines, "|cffffd100Your keystones|r")
    table.insert(lines, b.key ~= "" and string.format("Dungeon: %s +%d", b.key, b.keyLevel) or "Dungeon: none - finish a Heroic or scaled dungeon")
    table.insert(lines, b.raid ~= "" and string.format("Raid: %s +%d", b.raid, b.raidLevel) or "Raid: none - finish a Heroic or scaled raid")
    board.text:SetText(table.concat(lines, "\n"))
    board:Show()
end

function NCC.OnBoard(f)
    local kind = f[1]
    if kind == "Lh" then
        NCC.board = { season = f[2] or "", score = tonumber(f[3]) or 0, rank = tonumber(f[4]) or 0, scores = {}, places = {} }
    elseif not NCC.board then
        return
    elseif kind == "Ls" then
        table.insert(NCC.board.scores, { rank = tonumber(f[2]) or 0, name = f[3] or "?", score = tonumber(f[4]) or 0 })
    elseif kind == "Ld" then
        table.insert(NCC.board.places, { place = f[2] or "", level = tonumber(f[3]) or 0, time = tonumber(f[4]) or 0, name = f[5] or "?" })
    elseif kind == "Le" then
        NCC.board.key, NCC.board.keyLevel = f[2] or "", tonumber(f[3]) or 0
        NCC.board.raid, NCC.board.raidLevel = f[4] or "", tonumber(f[5]) or 0
        NCC.ShowBoard()
    end
end

SLASH_NIKOCRAFTMPLUS1 = "/mplus"
SlashCmdList["NIKOCRAFTMPLUS"] = function() Send("L") end

-- ---- the messages ------------------------------------------------------------------------------
function NCC.OnMessage(text)
    local f = Split(text)
    local kind = f[1]
    if kind == "O" then
        NCC.OpenPortal(f)
    elseif kind == "X" then
        if NCC.portal then NCC.portal.sent = true end
        portal:Hide()
    elseif kind == "M" then
        NCC.ShowTimer(f)
    elseif kind == "R" then
        NCC.ShowResults(f)
    elseif kind == "H" then
        NCC.HideTimer()
    elseif kind == "F" then
        NCC.ShowRun(f)
    elseif kind == "B" then
        NCC.ShowBoons(f)
    elseif kind == "E" then
        NCC.RunOver(f)
    elseif kind == "T" then
        portal.status:SetText(f[2] or "")
    elseif kind == "Lh" or kind == "Ls" or kind == "Ld" or kind == "Le" then
        NCC.OnBoard(f)
    end
end

local events = CreateFrame("Frame")
events:RegisterEvent("CHAT_MSG_ADDON")
events:RegisterEvent("PLAYER_ENTERING_WORLD")
events:SetScript("OnEvent", function(self, event, prefix, message, channel, sender)
    if event == "CHAT_MSG_ADDON" then
        if prefix == PREFIX and sender == UnitName("player") then
            NCC.OnMessage(message)
        end
    elseif event == "PLAYER_ENTERING_WORLD" then
        Send("S")
    end
end)
