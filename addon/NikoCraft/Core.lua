--[[
  NikoCraft addon panel - talking to the server.

  The server side is src/server/game/AI/NpcBots/nikocraft_panel.cpp (protocol described in its header):
  we whisper ourselves addon messages with the prefix "NikoCraft" and the answers come back the same way,
  tab separated, one record per message.
]]

NikoCraft = NikoCraft or {}
local NC = NikoCraft

NC.PREFIX = "NikoCraft"
NC.PROTOCOL = 1

NC.bots = {}            -- your bots, from the last list
NC.botsByEntry = {}
NC.selected = nil       -- the bot the panel works on (entry)
NC.detail = nil         -- the selected bot in detail (with .gear and .specs)
NC.tactics = nil
NC.prof = nil           -- the selected bot's professions (with .recipes)
NC.serverReady = false
NC.serverEnabled = false
NC.features = 0         -- 1 professions, 2 tactics, 4 bot guild, 8 skill, 16 bond
NC.log = {}

-- ---- callbacks --------------------------------------------------------------------------------
local callbacks = {}

function NC:On(event, fn)
    callbacks[event] = callbacks[event] or {}
    table.insert(callbacks[event], fn)
end

function NC:Fire(event, ...)
    local list = callbacks[event]
    if not list then return end
    for _, fn in ipairs(list) do
        fn(...)
    end
end

-- ---- output -----------------------------------------------------------------------------------
function NC:Print(text)
    table.insert(self.log, text)
    if #self.log > 200 then
        table.remove(self.log, 1)
    end
    self:Fire("LOG", text)
end

function NC:Chat(text)
    DEFAULT_CHAT_FRAME:AddMessage("|cff66ccffNikoCraft:|r " .. text)
end

-- ---- sending ----------------------------------------------------------------------------------
function NC:Send(body)
    SendAddonMessage(self.PREFIX, body, "WHISPER", UnitName("player"))
end

function NC:Hello()
    self:Send("H")
end

function NC:RequestList()
    self:Send("L")
end

function NC:RequestDetail(entry)
    entry = entry or self.selected
    if entry then
        self:Send("D" .. entry)
    end
end

function NC:RequestTactics()
    self:Send("T")
end

function NC:RequestProfessions(entry, search)
    entry = entry or self.selected
    if entry then
        self.profSearch = search or self.profSearch or ""
        self:Send("P" .. entry .. "\t" .. string.sub(self.profSearch, 1, 40))
    end
end

-- a chat command run with the bot selected (entry nil or 0: yourself selected = all your bots)
function NC:RunCommand(entry, command)
    command = string.gsub(command, "^[%.%s]+", "")
    self:Print("|cff808080> ." .. command .. "|r")
    self:Send("C" .. (entry or 0) .. "\t" .. command)
end

function NC:Action(entry, what, arg)
    if entry then
        self:Send("A" .. entry .. "\t" .. what .. "\t" .. (arg or ""))
    end
end

function NC:Select(entry)
    if self.selected == entry then return end
    self.selected = entry
    self.detail = nil
    self.prof = nil
    self:Fire("SELECT", entry)
    if entry then
        self:RequestDetail(entry)
    end
end

-- ---- receiving --------------------------------------------------------------------------------
local function Split(msg)
    local out, start = {}, 1
    while true do
        local tab = string.find(msg, "\t", start, true)
        if not tab then
            out[#out + 1] = string.sub(msg, start)
            return out
        end
        out[#out + 1] = string.sub(msg, start, tab - 1)
        start = tab + 1
    end
end

local function num(v) return tonumber(v) or 0 end

local pendingBots, pendingDetail, pendingProf
local handlers = {}

handlers.H = function(f)
    if not f[2] then return end -- our own request echoed by a server without the panel module
    NC.serverReady = true
    NC.serverProtocol = num(f[2])
    NC.serverEnabled = f[3] == "1"
    NC.features = num(f[4])
    NC:Fire("HELLO")
end

handlers.b = function()
    pendingBots = {}
end

handlers.B = function(f)
    pendingBots = pendingBots or {}
    table.insert(pendingBots, {
        entry = num(f[2]), name = f[3] or "?", botClass = num(f[4]), class = num(f[5]), level = num(f[6]),
        spec = f[7] or "", roles = num(f[8]), hp = num(f[9]), power = num(f[10]), powerType = num(f[11]),
        state = num(f[12]), flags = num(f[13]), className = f[14] or "",
    })
end

handlers.D = function(f)
    pendingDetail = {
        entry = num(f[2]), name = f[3] or "?", className = f[4] or "", class = num(f[5]), level = num(f[6]),
        specId = num(f[7]), spec = f[8] or "", roles = num(f[9]), ilvl = num(f[10]), gs = num(f[11]),
        skill = f[12] or "", skillPct = num(f[13]), xp = num(f[14]), xpMax = num(f[15]), bond = f[16] or "",
        personality = f[17] or "", professions = f[18] or "", gear = {}, specs = {},
    }
end

handlers.Q = function(f)
    if pendingDetail and num(f[2]) == pendingDetail.entry then
        pendingDetail.gear[num(f[3])] = { id = num(f[4]), quality = num(f[5]), name = f[6] or "?" }
    end
end

handlers.S = function(f)
    if pendingDetail and num(f[2]) == pendingDetail.entry then
        table.insert(pendingDetail.specs, { id = num(f[3]), name = f[4] or "?" })
    end
end

handlers.T = function(f)
    if not f[2] then return end
    NC.tactics = { formation = num(f[2]), tactic = num(f[3]), flags = num(f[4]), enabled = f[5] == "1" }
    NC:Fire("TACTICS")
end

handlers.P = function(f)
    pendingProf = {
        entry = num(f[2]), gatherName = f[3] or "", gatherValue = num(f[4]), craftName = f[5] or "",
        craftValue = num(f[6]), cap = num(f[7]), gatherOn = f[8] == "1", matches = num(f[9]), enabled = f[10] == "1",
        recipes = {},
    }
end

handlers.R = function(f)
    if pendingProf then
        table.insert(pendingProf.recipes, {
            spell = num(f[2]), item = num(f[3]), quality = num(f[4]), difficulty = num(f[5]), canMake = num(f[6]), name = f[7] or "?",
        })
    end
end

handlers.E = function(f)
    local kind = f[2]
    if kind == "B" then
        NC.bots = pendingBots or {}
        pendingBots = nil
        wipe(NC.botsByEntry)
        for _, bot in ipairs(NC.bots) do
            NC.botsByEntry[bot.entry] = bot
        end
        if NC.selected and not NC.botsByEntry[NC.selected] then
            NC:Select(nil)
        end
        NC:Fire("BOTS")
    elseif kind == "D" and pendingDetail then
        if pendingDetail.entry == NC.selected then
            NC.detail = pendingDetail
            NC:Fire("DETAIL")
        end
        pendingDetail = nil
    elseif kind == "P" and pendingProf then
        if pendingProf.entry == NC.selected then
            NC.prof = pendingProf
            NC:Fire("PROF")
        end
        pendingProf = nil
    end
end

handlers.O = function(f)
    NC:Fire("DONE", f[2] == "1")
end

handlers.G = function(f)
    if num(f[2]) == NC.selected then
        NC:Select(nil)
    end
    NC:RequestList()
end

function NC:OnMessage(msg)
    local tag = string.sub(msg, 1, 2)
    if tag == "M\t" then
        self:Print(string.sub(msg, 3))
        return
    end
    local f = Split(msg)
    local handler = handlers[f[1]]
    if handler then
        handler(f)
    end
end

-- ---- events -----------------------------------------------------------------------------------
local events = CreateFrame("Frame")
events:RegisterEvent("PLAYER_LOGIN")
events:RegisterEvent("CHAT_MSG_ADDON")
events:SetScript("OnEvent", function(self, event, prefix, msg, channel, sender)
    if event == "CHAT_MSG_ADDON" then
        if prefix == NC.PREFIX and channel == "WHISPER" and sender == UnitName("player") then
            NC:OnMessage(msg)
        end
    elseif event == "PLAYER_LOGIN" then
        NikoCraftDB = NikoCraftDB or {}
        NC.db = NikoCraftDB
        NC:Fire("LOGIN")
        NC:Hello()
    end
end)

SLASH_NIKOCRAFT1 = "/niko"
SLASH_NIKOCRAFT2 = "/nikocraft"
SlashCmdList["NIKOCRAFT"] = function(msg)
    msg = string.lower(msg or "")
    if msg == "reset" then
        NC:Fire("RESET")
        NC:Chat("panel position reset.")
    else
        NC:Fire("TOGGLE")
    end
end
