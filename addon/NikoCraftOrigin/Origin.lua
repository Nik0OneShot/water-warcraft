--[[
  NikoCraft Origin - Choose your path (docs/FACTIONLESS.md).

  A new character's first login: the Alliance, the Horde or factionless, with any race. A human can join the Horde
  outright (and an orc the Alliance): a full member of that side from the first day. Factionless: you have no faction
  - pick the people you come from (or none), and you arrive at Booty Bay by ship.

  The path is picked on the character creation screen now (its banners), and a factionless character's people and
  start too (the Your People and Start rows - they reach the server with the creation packet); this window opens only
  for a game master's ".origin choose".

  The server decides (sylcore game/AI/NpcBots/nikocraft_factionless.h); this window asks. "NCOrigin" addon whispers:
    to the server:   "?"                    is there a choice waiting? (on entering the world)
                     "C\t<path>\t<people>"  the choice: path 1 Alliance, 2 Horde, 3 factionless; people a Faction.dbc id, 0 none
    from the server: "O\t<A|H>\t<race>"     a choice waits: your race and its side - the window opens
                     "N"                    nothing to choose
                     "D\t<path>\t<people>"  done - the window closes
                     "E\t<text>"            not done, and why

  The window comes back at every login until you choose ("Later" puts it away for now); /origin opens it too.
]]

local PREFIX = "NCOrigin"
NikoCraftOrigin = NikoCraftOrigin or {}
local O = NikoCraftOrigin

local ALLIANCE, HORDE, FACTIONLESS = 1, 2, 3

-- the peoples, as the server lists them (nikocraft_factionless.cpp s_peoples): Faction.dbc id, name, home, a word about them
O.PEOPLES = {
    { id = 169,  name = "The Steamwheedle Cartel", home = "Booty Bay", text = "Goblin traders who own the neutral ports - Booty Bay, Gadgetzan, Ratchet, Everlook. Gold has no banner." },
    { id = 609,  name = "The Cenarion Circle", home = "Nighthaven, Moonglade", text = "Druids of every race, keepers of the balance of nature. No king commands them." },
    { id = 576,  name = "Timbermaw Hold", home = "Timbermaw Hold", text = "The one furbolg tribe the fel never touched. They guard their tunnels and trust few." },
    { id = 59,   name = "The Thorium Brotherhood", home = "Thorium Point", text = "Dark Iron smiths who broke from the Firelord and answer to no throne." },
    { id = 87,   name = "The Bloodsail Buccaneers", home = "Fleet Master Firallon's flagship", text = "Pirates of the southern seas. Booty Bay hates them - and that's half the fun." },
    { id = 529,  name = "The Argent Dawn", home = "Light's Hope Chapel", text = "Sworn against the Scourge, whatever banner you once flew. The dead don't ask." },
    { id = 270,  name = "The Zandalar Tribe", home = "Yojamba Isle", text = "The eldest troll tribe - priests and keepers, watching Hakkar stir in Zul'Gurub." },
    { id = 349,  name = "Ravenholdt", home = "Ravenholdt Manor", text = "The assassins' league in the hills of Alterac. Contracts, and their own." },
    { id = 909,  name = "The Darkmoon Faire", home = "The faire grounds by Goldshire", text = "The travelling faire goes everywhere and belongs nowhere. Talent is all it asks." },
    { id = 809,  name = "The Shen'dralar", home = "Dire Maul, Feralas", text = "The last highborne of Eldre'Thalas, keepers of a forgotten city's lore." },
    { id = 933,  name = "The Consortium", home = "The Stormspire, Netherstorm", text = "Ethereal traders across worlds. Everything has a price - even you." },
    { id = 970,  name = "Sporeggar", home = "Sporeggar, Zangarmarsh", text = "The small, kind sporelings of the great marsh. They never forget a friend." },
    { id = 1038, name = "Ogri'la", home = "Ogri'la, Blade's Edge", text = "Ogres the crystals made wise, high on the mountains of Outland." },
    { id = 935,  name = "The Sha'tar", home = "The Terrace of Light, Shattrath", text = "The naaru of Shattrath and all who stand against the Legion." },
    { id = 1011, name = "Lower City", home = "Lower City, Shattrath", text = "Refugees and exiles of every kind, who look after their own." },
    { id = 1073, name = "The Kalu'ak", home = "Kamagua, the Howling Fjord", text = "Tuskarr fishers of Northrend's cold seas. Good fish, good stories." },
    { id = 1105, name = "The Oracles", home = "Rainspeaker Canopy, Sholazar", text = "Gorlocs who keep the Makers' shiny things in Sholazar Basin." },
    { id = 1104, name = "The Frenzyheart Tribe", home = "Frenzyheart Hill, Sholazar", text = "Wolvar of Sholazar Basin. Strong, proud, and always ready for a fight." },
    { id = 1091, name = "The Wyrmrest Accord", home = "Wyrmrest Temple, Dragonblight", text = "The dragonflights united to save the world. Alliance and Horde are brief to a dragon." },
    { id = 1119, name = "The Sons of Hodir", home = "Dun Niffelem, the Storm Peaks", text = "Frost giants of the high peaks, keeping the memory of the Titans' guardian." },
    { id = 1090, name = "The Kirin Tor", home = "Dalaran", text = "The mages of Dalaran. They answer to no throne." },
    { id = 0,    name = "None", home = "Booty Bay", text = "You come from nowhere anyone remembers. No friends yet - and no enemies." },
}

O.pending = false
O.side = nil            -- "A" / "H": your race's side
O.race = nil
O.path = nil
O.people = nil          -- index into O.PEOPLES
O.step = "choose"       -- "choose" / "confirm" / "sent"

local function Send(body)
    SendAddonMessage(PREFIX, body, "WHISPER", UnitName("player"))
end

local function Chat(text)
    DEFAULT_CHAT_FRAME:AddMessage("|cffffd200NikoCraft:|r " .. text)
end

local function SideName(path)
    return path == ALLIANCE and "the Alliance" or "the Horde"
end

-- what a path means for this character
local function PathText(path)
    if path == ALLIANCE or path == HORDE then
        local own = (path == ALLIANCE and O.side == "A") or (path == HORDE and O.side == "H")
        local enemy = path == ALLIANCE and "the Horde" or "the Alliance"
        local tongue = path == ALLIANCE and "Common" or "Orcish"
        local start = own and "where your race starts" or (path == ALLIANCE and "at Northshire Abbey" or "in the Valley of Trials")
        return "A full member of " .. SideName(path) .. " from your first day: its cities and guards welcome you, " .. enemy ..
            " is your enemy, you speak " .. tongue .. ", and you fight for " .. SideName(path) .. " in battlegrounds. You start " .. start .. "."
    elseif path == FACTIONLESS then
        return "You have no faction. Pick the people you come from - or none. You arrive at Booty Bay by ship: your people are Friendly, " ..
            "everyone else Neutral, the Alliance's cities and the Horde's alike. What you do makes your friends and enemies - quests raise " ..
            "standing, killing a people's own lowers it. In battlegrounds you fight for the side that likes you more."
    end
    return "Choose how your story begins. Any race can take any path."
end

-- ---- the window ----
local frame = CreateFrame("Frame", "NikoCraftOriginFrame", UIParent)
frame:SetWidth(640)
frame:SetHeight(480)
frame:SetPoint("CENTER", UIParent, "CENTER", 0, 30)
frame:SetFrameStrata("DIALOG")
frame:SetBackdrop({ bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background", edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Border",
    tile = true, tileSize = 32, edgeSize = 32, insets = { left = 11, right = 12, top = 12, bottom = 11 } })
frame:EnableMouse(true)
frame:SetMovable(true)
frame:RegisterForDrag("LeftButton")
frame:SetScript("OnDragStart", function(self) self:StartMoving() end)
frame:SetScript("OnDragStop", function(self) self:StopMovingOrSizing() end)
frame:Hide()
O.frame = frame

local title = frame:CreateFontString(nil, "OVERLAY", "GameFontNormalLarge")
title:SetPoint("TOP", frame, "TOP", 0, -20)
title:SetText("Choose your path")

local intro = frame:CreateFontString(nil, "OVERLAY", "GameFontHighlight")
intro:SetPoint("TOP", title, "BOTTOM", 0, -8)
intro:SetWidth(580)
O.intro = intro

-- the three paths
O.pathButtons = {}
local PATH_LABELS = { [ALLIANCE] = "The Alliance", [HORDE] = "The Horde", [FACTIONLESS] = "Factionless" }
for path = ALLIANCE, FACTIONLESS do
    local b = CreateFrame("Button", "NikoCraftOriginPath" .. path, frame, "UIPanelButtonTemplate")
    b:SetWidth(170)
    b:SetHeight(28)
    b:SetPoint("TOP", frame, "TOP", (path - 2) * 190, -70)
    b:SetText(PATH_LABELS[path])
    b:SetScript("OnClick", function() O.SelectPath(path) end)
    O.pathButtons[path] = b
end

local desc = frame:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
desc:SetPoint("TOP", frame, "TOP", 0, -108)
desc:SetWidth(580)
desc:SetJustifyH("LEFT")
O.desc = desc

-- the peoples (factionless): two columns of radio buttons, the chosen one's home and a word about it
O.peopleButtons = {}
local peopleHeader = frame:CreateFontString(nil, "OVERLAY", "GameFontNormal")
peopleHeader:SetPoint("TOPLEFT", frame, "TOPLEFT", 24, -168)
peopleHeader:SetText("Your people")
O.peopleHeader = peopleHeader
for i, p in ipairs(O.PEOPLES) do
    local col, row = (i - 1) % 2, math.floor((i - 1) / 2)
    local c = CreateFrame("CheckButton", "NikoCraftOriginPeople" .. i, frame, "UIRadioButtonTemplate")
    c:SetWidth(16)
    c:SetHeight(16)
    c:SetPoint("TOPLEFT", frame, "TOPLEFT", 24 + col * 190, -186 - row * 18)
    local label = c:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
    label:SetPoint("LEFT", c, "RIGHT", 2, 0)
    label:SetText(p.name)
    c.label = label
    c:SetScript("OnClick", function() O.SelectPeople(i) end)
    O.peopleButtons[i] = c
end
local peopleText = frame:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall")
peopleText:SetPoint("TOPLEFT", frame, "TOPLEFT", 410, -186)
peopleText:SetWidth(200)
peopleText:SetJustifyH("LEFT")
O.peopleText = peopleText

-- the error, if the server says no
local errorText = frame:CreateFontString(nil, "OVERLAY", "GameFontRedSmall")
errorText:SetPoint("BOTTOM", frame, "BOTTOM", 0, 58)
errorText:SetWidth(580)
O.errorText = errorText

-- the confirmation
local confirmText = frame:CreateFontString(nil, "OVERLAY", "GameFontNormal")
confirmText:SetPoint("BOTTOM", frame, "BOTTOM", 0, 58)
confirmText:SetWidth(580)
O.confirmText = confirmText

local function Button(name, text, width, x)
    local b = CreateFrame("Button", name, frame, "UIPanelButtonTemplate")
    b:SetWidth(width)
    b:SetHeight(24)
    b:SetPoint("BOTTOM", frame, "BOTTOM", x, 22)
    b:SetText(text)
    return b
end
O.beginButton = Button("NikoCraftOriginBegin", "Begin", 140, 80)
O.laterButton = Button("NikoCraftOriginLater", "Later", 140, -80)
O.yesButton = Button("NikoCraftOriginYes", "Yes, begin", 140, 80)
O.backButton = Button("NikoCraftOriginBack", "Back", 140, -80)

function O.CanBegin()
    if O.path == ALLIANCE or O.path == HORDE then
        return true
    end
    return O.path == FACTIONLESS and O.people ~= nil
end

function O.ChoiceText()
    if O.path == FACTIONLESS then
        local p = O.PEOPLES[O.people]
        if p and p.id ~= 0 then
            return "factionless, of " .. p.name
        end
        return "factionless, of no people"
    end
    return "a member of " .. SideName(O.path)
end

function O.Refresh()
    O.intro:SetText(O.race and ("You are " .. O.race .. ". Your race's own people are " .. (O.side == "H" and "the Horde" or "the Alliance") ..
        " - but the path is yours.") or "")
    O.desc:SetText(PathText(O.path))
    for path, b in pairs(O.pathButtons) do
        if path == O.path then b:LockHighlight() else b:UnlockHighlight() end
    end
    local peoples = O.path == FACTIONLESS and O.step == "choose"
    if peoples then O.peopleHeader:Show() else O.peopleHeader:Hide() end
    for i, c in ipairs(O.peopleButtons) do
        c:SetChecked(O.people == i)
        if peoples then c:Show() else c:Hide() end
    end
    local p = O.PEOPLES[O.people or 0]
    if peoples and p then
        O.peopleText:SetText(p.name .. "\nHome: " .. p.home .. "\n\n" .. p.text)
        O.peopleText:Show()
    else
        O.peopleText:Hide()
    end
    local confirming = O.step == "confirm"
    if confirming then
        O.confirmText:SetText("Begin as " .. O.ChoiceText() .. "? This is for good.")
        O.confirmText:Show()
        O.yesButton:Show()
        O.backButton:Show()
        O.beginButton:Hide()
        O.laterButton:Hide()
    else
        O.confirmText:Hide()
        O.yesButton:Hide()
        O.backButton:Hide()
        O.beginButton:Show()
        O.laterButton:Show()
        if O.CanBegin() and O.step == "choose" then O.beginButton:Enable() else O.beginButton:Disable() end
    end
    for _, b in pairs(O.pathButtons) do
        if O.step == "choose" then b:Enable() else b:Disable() end
    end
end

function O.SelectPath(path)
    if O.step ~= "choose" then return end
    O.path = path
    O.errorText:SetText("")
    O.Refresh()
end

function O.SelectPeople(i)
    if O.step ~= "choose" or O.path ~= FACTIONLESS then return end
    O.people = i
    O.Refresh()
end

O.beginButton:SetScript("OnClick", function()
    if O.step ~= "choose" then return end
    if not O.CanBegin() then
        O.errorText:SetText(O.path == FACTIONLESS and "Pick your people first - or None." or "Pick a path first.")
        return
    end
    O.step = "confirm"
    O.Refresh()
end)

O.backButton:SetScript("OnClick", function()
    O.step = "choose"
    O.Refresh()
end)

O.yesButton:SetScript("OnClick", function()
    if O.step ~= "confirm" or not O.CanBegin() then return end
    local people = O.path == FACTIONLESS and O.PEOPLES[O.people].id or 0
    O.step = "sent"
    O.Refresh()
    Send("C\t" .. O.path .. "\t" .. people)
end)

O.laterButton:SetScript("OnClick", function()
    frame:Hide()
    Chat("Your path waits: this window opens again at your next login, or type /origin.")
end)

function O.Open()
    O.step = "choose"
    O.errorText:SetText("")
    O.Refresh()
    frame:Show()
end

-- a message from the server
function O.Read(msg)
    local kind, rest = string.match(msg, "^(%u)\t?(.*)$")
    if kind == "O" then
        local side, race = string.match(rest, "^([AH])\t(.*)$")
        if not side then return end
        O.pending, O.side, O.race = true, side, race
        O.Open()
    elseif kind == "N" then
        O.pending = false
        frame:Hide()
    elseif kind == "D" then
        local path, people = string.match(rest, "^(%d)\t(%d+)$")
        O.pending = false
        frame:Hide()
        path, people = tonumber(path), tonumber(people)
        if path then
            local name
            for _, p in ipairs(O.PEOPLES) do
                if p.id == people and people ~= 0 then name = p.name end
            end
            Chat("Your path is chosen: " .. (path == FACTIONLESS and ("factionless" .. (name and (", of " .. name) or "")) or SideName(path)) .. ".")
        end
    elseif kind == "E" then
        O.step = "choose"
        O.errorText:SetText(rest)
        O.Refresh()
        if O.pending then frame:Show() end
    end
end

local events = CreateFrame("Frame")
events:RegisterEvent("CHAT_MSG_ADDON")
events:RegisterEvent("PLAYER_ENTERING_WORLD")
events:SetScript("OnEvent", function(_, event, prefix, msg)
    if event == "CHAT_MSG_ADDON" then
        if prefix == PREFIX and msg then
            O.Read(msg)
        end
    elseif event == "PLAYER_ENTERING_WORLD" then
        Send("?")
    end
end)

SLASH_NCORIGIN1 = "/origin"
SlashCmdList["NCORIGIN"] = function()
    if O.pending then
        O.Open()
    else
        Chat("Your path is chosen already.")
        Send("?")
    end
end
