--[[
  NikoCraft Talents - the Perks tab (classless characters).

  Perk points come with every level (the server's nikocraft_perks.cpp: 100 a level) and buy ranks of perks:
  attributes, Willpower, weapon families, defense, resources, professions, life on the road. The tab looks like the
  talent window: a tree per group of perks, every perk a talent button with its icon and rank. A rank costs more the
  higher it is and the higher ranks need a level; a perk goes on past its ranks (every rank after the fifth costs
  what the fifth does) - all your points into Stamina if you like. Taking ranks back is free.

    left-click      a rank                     right-click    a rank back (free)

  The server keeps the list and the ranks - this tab asks for them (C, Q), clicks ask it to change them (L, U, X); it
  answers with what happened (R) and the new state (S). Prefix NCPerks.
]]

local NCT = NikoCraftTalents
local Perks = {}
NCT.Perks = Perks

local PREFIX = "NCPerks"

-- the trees: their perks row by row (perk ids). A perk the server has that isn't here gets a row of the last tree
local TREES = {
    { name = "Attributes", icon = "Interface\\Icons\\Spell_Nature_Strength", background = "WarriorArms",
        rows = { { 1, 2, 3, 4 }, { 5, 6 } } },
    { name = "Weapons", icon = "Interface\\Icons\\INV_Sword_04", background = "RogueCombat",
        rows = { { 10, 11, 12, 13 }, { 14, 15, 16, 22 }, { 17, 18, 19, 20 }, { 21 } } },
    { name = "Defense", icon = "Interface\\Icons\\Ability_Defend", background = "WarriorProtection",
        rows = { { 30, 31, 32, 33 }, { 34, 35, 36 } } },
    { name = "Resources and Life", icon = "Interface\\Icons\\INV_Misc_Bag_08", background = "DruidRestoration",
        rows = { { 40, 41, 42 }, { 50, 51, 52, 53 }, { 60, 61, 62, 63 } } },
}
local COLUMNS = 4

local ICONS = {
    [1] = "Spell_Nature_Strength", [2] = "Spell_Holy_BlessingOfAgility", [3] = "Spell_Holy_WordFortitude",
    [4] = "Spell_Holy_MagicalSentry", [5] = "Spell_Holy_DivineSpirit", [6] = "Spell_Shadow_RaiseDead",
    [10] = "INV_Sword_04", [11] = "INV_Axe_01", [12] = "INV_Mace_01", [13] = "INV_Weapon_ShortBlade_01",
    [14] = "INV_Gauntlets_04", [15] = "INV_Spear_06", [16] = "INV_Staff_08", [17] = "INV_Weapon_Bow_07",
    [18] = "INV_Weapon_Rifle_01", [19] = "INV_Weapon_Crossbow_01", [20] = "INV_ThrowingKnife_02", [21] = "INV_Wand_01",
    [22] = "Ability_DualWield",
    [30] = "Ability_Defend", [31] = "INV_Chest_Plate01", [32] = "INV_Shield_06", [33] = "Spell_Shadow_AntiMagicShell",
    [34] = "Spell_Holy_BlessingOfStamina", [35] = "Spell_Nature_Reincarnation", [36] = "Ability_Rogue_Feint",
    [37] = "Spell_Holy_MagicalSentry", [38] = "Ability_Stealth",
    [40] = "Spell_Nature_ManaRegenTotem", [41] = "Spell_Holy_InnerFire", [42] = "Spell_Holy_SealOfMight",
    [43] = "Spell_Nature_Rejuvenation", [44] = "Ability_Rogue_SliceDice", [45] = "Ability_Warrior_BattleShout",
    [50] = "INV_Misc_Flower_02", [51] = "Trade_BlackSmithing", [52] = "Trade_Fishing", [53] = "INV_Misc_Food_15",
    [60] = "Ability_Rogue_Sprint", [61] = "Spell_Magic_FeatherFall", [62] = "Ability_Mount_Gryphon_01",
    [63] = "INV_Misc_ArmorKit_17",
}

local data = { list = {}, byId = {}, costs = {}, levels = {}, ranks = {}, total = 0, free = 0, loaded = false, parts = nil }
Perks.data = data

local function Send(text)
    SendAddonMessage(PREFIX, text, "WHISPER", UnitName("player"))
end

function Perks.Request()
    if not data.loaded then
        Send("C")
    end
    Send("Q")
end

-- the text of a perk at a rank: {v} is its step times the rank, over its divisor (12.5 a rank: step 25, divisor 2)
function Perks.Text(perk, rank)
    local value = perk.step * rank / (perk.divisor or 1)
    local shown = (value == math.floor(value)) and tostring(value) or string.format("%.1f", value)
    return (string.gsub(perk.text, "{v}", shown))
end

-- a perk with a last rank (the server's cap): taken them all?
function Perks.AtCap(perk)
    return perk.cap and perk.cap > 0 and (data.ranks[perk.id] or 0) >= perk.cap
end

local function Split(text, sep)
    local out = {}
    for part in string.gmatch(text .. sep, "(.-)" .. sep) do
        out[#out + 1] = part
    end
    return out
end

-- the server's messages; true when something the tab shows changed
function Perks.OnMessage(text)
    local op, a, b, c = strsplit("\t", text)
    if op == "K" then
        data.costs, data.levels = {}, {}
        for _, v in ipairs(Split(a or "", ",")) do data.costs[#data.costs + 1] = tonumber(v) end
        for _, v in ipairs(Split(b or "", ",")) do data.levels[#data.levels + 1] = tonumber(v) end
        return false
    elseif op == "P" then
        if a == "1" or not data.parts then
            data.parts = {}
        end
        for entry in string.gmatch(c or "", "([^;]+);") do
            local f = Split(entry, "|")
            if #f >= 6 then
                data.parts[#data.parts + 1] = { id = tonumber(f[1]), category = f[2], name = f[3], ranks = tonumber(f[4]),
                    step = tonumber(f[5]), text = f[6], cap = tonumber(f[7] or "0") or 0,
                    divisor = math.max(1, tonumber(f[8] or "1") or 1) }
            end
        end
        if b == "1" then
            data.list, data.byId = data.parts, {}
            for _, p in ipairs(data.list) do data.byId[p.id] = p end
            data.parts = nil
            data.loaded = true
            return true
        end
        return false
    elseif op == "S" then
        data.total, data.free = tonumber(a) or 0, tonumber(b) or 0
        data.ranks = {}
        for id, rank in string.gmatch(c or "", "(%d+):(%d+)") do
            data.ranks[tonumber(id)] = tonumber(rank)
        end
        return true
    elseif op == "R" then
        NCT.Say(b or "", a ~= "1")
        return false
    end
    return false
end

-- the next rank: its number, cost, level and whether it can be taken now (the server decides; this only colours)
-- - past the perk's own ranks, every rank costs and needs what the last one does
function Perks.NextRank(perk)
    local rank = data.ranks[perk.id] or 0
    local n = math.min(rank + 1, #data.costs)
    local cost, level = data.costs[n] or 0, data.levels[n] or 1
    local ok = data.free >= cost and (UnitLevel("player") or 1) >= level and not Perks.AtCap(perk)
    return rank + 1, cost, level, ok
end

-- the perk points a perk's ranks took (past its ranks, each costs what the last one does)
function Perks.SpentOn(rank)
    local spent = 0
    for r = 1, rank do
        spent = spent + (data.costs[math.min(r, #data.costs)] or 0)
    end
    return spent
end

-- ---- the trees, as the talent window draws them (UI.lua's RenderTree) ---------------------------------------------
-- a view like a talent view: trees of buttons. A perk is a "talent" with its icon, its rank shown, and its own ranks
-- as the maximum (past them the button stays gold)
function Perks.View()
    local view = { perks = true, active = true, preview = false, trees = {}, maxTier = 1, maxColumn = COLUMNS,
        pointsPerTier = 0, unspent = data.free, pending = false }
    local placed = {}
    local function Add(tree, id, tier, column)
        local perk = data.byId[id]
        if not perk then
            return false
        end
        local rank = data.ranks[id] or 0
        local nextRank, _, _, ok = Perks.NextRank(perk)
        tree.talents[#tree.talents + 1] = {
            id = id, perk = perk, name = perk.name, icon = "Interface\\Icons\\" .. (ICONS[id] or "INV_Misc_QuestionMark"),
            tier = tier, column = column, rank = rank, shownRank = rank, maxRank = perk.ranks, prereqs = {},
            meets = rank > 0 or ok,
        }
        tree.spent = tree.spent + Perks.SpentOn(rank)
        placed[id] = true
        if tier > view.maxTier then view.maxTier = tier end
        return true
    end
    for _, def in ipairs(TREES) do
        local tree = { name = def.name, icon = def.icon, background = def.background, spent = 0, previewSpent = 0, talents = {} }
        local tier = 0
        for _, row in ipairs(def.rows) do
            tier = tier + 1
            local column = 0
            for _, id in ipairs(row) do
                column = column + 1
                Add(tree, id, tier, column)
            end
        end
        tree.shown = tree.spent
        tree.lastTier = tier
        view.trees[#view.trees + 1] = tree
    end
    -- perks the server has that aren't laid out above: rows of their own in the last tree
    local last = view.trees[#view.trees]
    local tier, column = last.lastTier + 1, 0
    for _, perk in ipairs(data.list) do
        if not placed[perk.id] then
            column = column + 1
            if column > COLUMNS then
                tier, column = tier + 1, 1
            end
            Add(last, perk.id, tier, column)
        end
    end
    for _, tree in ipairs(view.trees) do
        tree.shown = tree.spent
    end
    return view
end

-- left-click: a rank; right-click: a rank back
function Perks.Click(talent, button)
    if not talent or not talent.perk then
        return
    end
    if button == "RightButton" then
        if (data.ranks[talent.id] or 0) > 0 then
            Send("U\t" .. talent.id)
        end
    else
        Send("L\t" .. talent.id)
    end
end

function Perks.Tooltip(talent)
    local perk = talent and talent.perk
    if not perk then
        return
    end
    local rank = data.ranks[perk.id] or 0
    GameTooltip:AddLine(perk.name, 1, 1, 1)
    if rank > perk.ranks then
        GameTooltip:AddLine(string.format("Rank %d (%d + %d past its ranks)", rank, perk.ranks, rank - perk.ranks), 1, 0.82, 0)
    else
        GameTooltip:AddLine(string.format("Rank %d/%d", rank, perk.ranks), 1, 0.82, 0)
    end
    if rank > 0 then
        GameTooltip:AddLine(Perks.Text(perk, rank), 0.1, 1, 0.1, true)
    end
    local nextRank, cost, level, ok = Perks.NextRank(perk)
    GameTooltip:AddLine(" ")
    if Perks.AtCap(perk) then
        GameTooltip:AddLine("Every rank taken", 0.6, 0.6, 0.6)
        if rank > 0 then
            GameTooltip:AddLine("Right-click: a rank back (free)", 0.5, 0.8, 1)
        end
        GameTooltip:Show()
        return
    end
    GameTooltip:AddLine("Next rank: " .. Perks.Text(perk, nextRank), 1, 1, 1, true)
    if nextRank > perk.ranks then
        GameTooltip:AddLine("Past its ranks: it keeps going", 0.6, 0.6, 0.6)
    end
    local afford = data.free >= cost
    GameTooltip:AddLine(string.format("Costs %d perk points (you have %d)", cost, data.free), afford and 1 or 1,
        afford and 0.82 or 0.1, afford and 0 or 0.1)
    if level > 1 then
        local lvlOk = (UnitLevel("player") or 1) >= level
        GameTooltip:AddLine("Needs level " .. level, 1, lvlOk and 0.82 or 0.1, lvlOk and 0 or 0.1)
    end
    if ok then
        GameTooltip:AddLine("Click: a rank", 0.1, 1, 0.1)
    end
    if rank > 0 then
        GameTooltip:AddLine("Right-click: a rank back (free)", 0.5, 0.8, 1)
    end
    GameTooltip:Show()
end

-- ---- the reset button (the window draws the trees) ------------------------------------------------------------
local resetButton

function Perks.ShowReset(frame, margin)
    if not resetButton then
        resetButton = NCT.MakeButton(frame, RESET or "Reset", 90, function() Send("X") end, "Take every perk back - free")
    end
    resetButton:ClearAllPoints()
    resetButton:SetPoint("BOTTOMRIGHT", -margin - 4, 27)
    resetButton:Show()
end

function Perks.Hide()
    if resetButton then
        resetButton:Hide()
    end
end

function Perks.Loaded()
    return data.loaded
end

-- ---- the server's answers -----------------------------------------------------------------------------------------
local events = CreateFrame("Frame")
events:RegisterEvent("CHAT_MSG_ADDON")
events:RegisterEvent("PLAYER_LEVEL_UP")
events:SetScript("OnEvent", function(_, event, prefix, text)
    if event == "PLAYER_LEVEL_UP" then
        if data.loaded then
            Send("Q")
        end
        return
    end
    if prefix == PREFIX and text and Perks.OnMessage(text) then
        NCT.Refresh()
    end
end)
