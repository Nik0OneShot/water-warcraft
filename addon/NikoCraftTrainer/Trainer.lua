--[[
  NikoCraft Trainer - class trainers for a classless character (docs/CLASSLESS.md).

  The server teaches the Adventurer every class's spells, but the client only lists the spells its own data gives
  the character's class: a paladin trainer's window came up empty. The server sends the trainer's list to this
  addon too (prefix NCTrainer, see sylcore game/AI/NpcBots/nikocraft_trainer.h), and while that list is open the
  game's own trainer window reads it: the trainer functions it calls (GetNumTrainerServices, GetTrainerServiceInfo,
  BuyTrainerService, ...) answer from the list. Train goes back to the server, which runs the game's own purchase
  and sends the list again. Any other trainer (professions, a character with a class) is left to the game.
]]

local PREFIX = "NCTrainer"
local NCT = {}
NikoCraftTrainer = NCT

local TYPES = { [0] = "available", [1] = "unavailable", [2] = "used" }

NCT.lines = {}          -- skill line id -> name (the headers)
NCT.list = nil          -- the services of the trainer below
NCT.guid = nil          -- that trainer
NCT.active = nil        -- the trainer window is showing that list
NCT.expanded = {}       -- skill line id -> false while collapsed
NCT.filter = { available = true, unavailable = true, used = false }
NCT.selected = nil      -- the spell selected
NCT.view = {}           -- the rows shown: { header = line } or { service = s }
local incoming

local function Send(text)
    SendAddonMessage(PREFIX, text, "WHISPER", UnitName("player"))
end

-- the rows: a header per skill line (in the order its first spell comes, so the filter doesn't reorder them) with
-- spells the filter shows, those spells under it while expanded
local function Rebuild()
    wipe(NCT.view)
    if not NCT.list then return end
    local order, seen, byLine = {}, {}, {}
    for _, s in ipairs(NCT.list) do
        if not seen[s.line] then
            seen[s.line] = true
            order[#order + 1] = s.line
        end
        if NCT.filter[TYPES[s.state] or "unavailable"] then
            byLine[s.line] = byLine[s.line] or {}
            table.insert(byLine[s.line], s)
        end
    end
    for _, line in ipairs(order) do
        if byLine[line] then
            table.insert(NCT.view, { header = line })
            if NCT.expanded[line] ~= false then
                for _, s in ipairs(byLine[line]) do
                    table.insert(NCT.view, { service = s })
                end
            end
        end
    end
end

local function Service(i)
    local row = NCT.view[i]
    return row and row.service
end

-- the selected spell's row; when it isn't shown, the first spell that can be learned (else the first spell)
local function SelectionIndex()
    local first, firstAvailable
    for i, row in ipairs(NCT.view) do
        if row.service then
            if row.service.spell == NCT.selected then return i end
            first = first or i
            if row.service.state == 0 then firstAvailable = firstAvailable or i end
        end
    end
    local i = firstAvailable or first
    NCT.selected = i and NCT.view[i].service.spell or nil
    return i
end

local function Refresh(selectFirst)
    if ClassTrainerFrame and ClassTrainerFrame:IsShown() and ClassTrainerFrame_Update then
        if selectFirst and ClassTrainer_SelectFirstLearnableSkill then
            ClassTrainer_SelectFirstLearnableSkill()
        end
        ClassTrainerFrame_Update()
    end
end

-- a spell's description: the last line of its tooltip
local scan
local function Describe(spell)
    if not scan then
        scan = CreateFrame("GameTooltip", "NikoCraftTrainerScan", nil, "GameTooltipTemplate")
    end
    scan:SetOwner(WorldFrame, "ANCHOR_NONE")
    scan:ClearLines()
    scan:SetHyperlink("spell:" .. spell)
    local n = scan:NumLines() or 0
    local line = n > 1 and _G["NikoCraftTrainerScanTextLeft" .. n]
    local text = line and line:GetText() or ""
    scan:Hide()
    return text
end

local function LineName(line)
    return NCT.lines[line] or OTHER or "Other"
end

-- the trainer functions the game's window calls, answered from the list
local api = {}

function api.GetNumTrainerServices()
    return #NCT.view
end

function api.GetTrainerServiceInfo(i)
    local row = NCT.view[i]
    if not row then return nil end
    if row.header then
        return LineName(row.header), "", "header", NCT.expanded[row.header] ~= false and 1 or nil
    end
    local name, rank = GetSpellInfo(row.service.spell)
    return name or ("#" .. row.service.spell), rank or "", TYPES[row.service.state] or "unavailable", nil
end

function api.GetTrainerServiceIcon(i)
    local s = Service(i)
    if not s then return nil end
    local _, _, icon = GetSpellInfo(s.spell)
    return icon
end

function api.GetTrainerServiceCost(i)
    local s = Service(i)
    return s and s.cost or 0, 0, 0
end

function api.GetTrainerServiceLevelReq(i)
    local s = Service(i)
    return s and s.level or 0
end

function api.GetTrainerServiceSkillReq(i)
    local s = Service(i)
    if s and s.skill > 0 then
        return LineName(s.skill), s.skillValue, s.skillMet
    end
    return nil
end

function api.GetTrainerServiceNumAbilityReq(i)
    local s = Service(i)
    return (s and s.req > 0) and 1 or 0
end

function api.GetTrainerServiceAbilityReq(i)
    local s = Service(i)
    if not s or s.req == 0 then return nil end
    local name, rank = GetSpellInfo(s.req)
    name = name or ("#" .. s.req)
    if rank and rank ~= "" then name = name .. " (" .. rank .. ")" end
    return name, s.reqMet
end

function api.GetTrainerServiceStepReq()
    return nil
end

function api.GetTrainerServiceDescription(i)
    local s = Service(i)
    return s and Describe(s.spell) or ""
end

function api.GetTrainerServiceSkillLine(i)
    local row = NCT.view[i]
    if not row then return nil end
    return LineName(row.header or row.service.line)
end

function api.GetTrainerServiceItemLink(i)
    local s = Service(i)
    return s and GetSpellLink(s.spell) or nil
end

function api.GetTrainerSelectionIndex()
    return SelectionIndex()
end

function api.SelectTrainerService(i)
    local s = Service(i)
    if s then NCT.selected = s.spell end
end

function api.BuyTrainerService(i)
    local s = Service(i)
    if s and s.state == 0 then
        Send("T\t" .. s.spell)
    end
end

local function SetExpanded(i, expanded)
    -- expanded is the default: nil (not "expanded and nil or false" - that is always false)
    local value = false
    if expanded then value = nil end
    if i == 0 then
        for _, s in ipairs(NCT.list or {}) do
            NCT.expanded[s.line] = value
        end
    else
        local row = NCT.view[i]
        if row and row.header then
            NCT.expanded[row.header] = value
        end
    end
    Rebuild()
    Refresh(false)
end

function api.ExpandTrainerSkillLine(i)
    SetExpanded(i, true)
end

function api.CollapseTrainerSkillLine(i)
    SetExpanded(i, false)
end

function api.GetTrainerServiceTypeFilter(kind)
    return NCT.filter[kind] and 1 or nil
end

function api.SetTrainerServiceTypeFilter(kind, on)
    NCT.filter[kind] = (on == 1 or on == true)
    Rebuild()
    Refresh(true)
end

-- each function: the list's answer while it is open, the game's otherwise
NCT.original = {}
for name, fn in pairs(api) do
    local original = _G[name]
    NCT.original[name] = original
    _G[name] = function(...)
        if NCT.active then
            return fn(...)
        end
        if original then
            return original(...)
        end
    end
end

-- the skill icon's tooltip (GameTooltip:SetTrainerService)
if GameTooltip then
    local original = GameTooltip.SetTrainerService
    GameTooltip.SetTrainerService = function(tooltip, i, ...)
        if NCT.active then
            local s = Service(i)
            if s then tooltip:SetHyperlink("spell:" .. s.spell) end
            return
        end
        if original then
            return original(tooltip, i, ...)
        end
    end
end

-- a message from the server
local function Receive(msg)
    local kind, rest = msg:match("^(%a)\t?(.*)$")
    if kind == "B" then
        local guid = rest:match("^(%S+)")
        incoming = { guid = guid, list = {} }
    elseif kind == "H" then
        local id, name = rest:match("^(%d+)\t(.*)$")
        if id then NCT.lines[tonumber(id)] = name end
    elseif kind == "S" and incoming then
        for entry in rest:gmatch("[^;]+") do
            local f = {}
            for n in entry:gmatch("[^,]+") do f[#f + 1] = tonumber(n) or 0 end
            if #f >= 10 then
                table.insert(incoming.list, {
                    spell = f[1], state = f[2], cost = f[3], level = f[4], line = f[5],
                    skill = f[6], skillValue = f[7], skillMet = f[8] == 1, req = f[9], reqMet = f[10] == 1,
                })
            end
        end
    elseif kind == "E" and incoming then
        local first = NCT.guid ~= incoming.guid or not NCT.active
        NCT.list, NCT.guid = incoming.list, incoming.guid
        incoming = nil
        -- the window for this trainer is (or is about to be) open: its list is the server's
        if UnitGUID("npc") == NCT.guid then
            NCT.active = true
        end
        Rebuild()
        if NCT.active then
            Refresh(first)
        end
    end
end

local events = CreateFrame("Frame")
events:RegisterEvent("CHAT_MSG_ADDON")
events:RegisterEvent("TRAINER_SHOW")
events:RegisterEvent("TRAINER_CLOSED")
events:SetScript("OnEvent", function(_, event, prefix, msg, channel, sender)
    if event == "CHAT_MSG_ADDON" then
        if prefix == PREFIX and channel == "WHISPER" and sender == UnitName("player") then
            Receive(msg)
        end
    elseif event == "TRAINER_SHOW" then
        -- another trainer than the list's: the game's own until the server sends this one's
        if UnitGUID("npc") ~= NCT.guid then
            NCT.active = nil
        end
    elseif event == "TRAINER_CLOSED" then
        NCT.active = nil
        NCT.guid = nil
        NCT.list = nil
        NCT.selected = nil
        wipe(NCT.view)
    end
end)
