--[[
  NikoCraft Talents - where the talent window gets its trees from.

  The window only talks to NCT.Source. For a character with a class that is the game's own talent API (your class's
  trees, your hunter pet's). A classless character (the server says so, nikocraft_classless.h) gets every class's
  trees instead: their layout from ClassTrees.lua (generated from the client's talent tables), the ranks from the
  server (the "S" state messages), and learning and refunds go through the server too - the client's talent API
  only knows the trees of the character's own class. Talent layouts come from the data (tier, column), not from a
  fixed 4 x 11 grid.

  A "view" is everything the window draws: the trees of one talent group (spec), or of the pet - for a classless
  character, the three trees of the class picked in the window.
]]

NikoCraftTalents = NikoCraftTalents or {}
local NCT = NikoCraftTalents

local Source = {}
NCT.Source = Source

local PLAYER_POINTS_PER_TIER = 5
local PET_POINTS_PER_TIER = 3
local PREFIX = "NCTalents"

-- what the server said about this character: classless, may it use the Death Knight trees, and the ranks of every
-- talent with points in the active spec (talent id -> rank)
local CL = { on = false, dk = false, ranks = {}, building = nil }
NCT.CL = CL
local classIndex      -- the class whose trees a classless window shows (index into ClassTrees)

local function Send(text)
    SendAddonMessage(PREFIX, text, "WHISPER", UnitName("player"))
end

-- asks the server for the state (it answers with "S" parts)
function NCT.Query()
    Send("Q")
end

-- one "S" part: part number, last part?, classless, Death Knight trees, "id:rank,id:rank,..."; true when complete
function NCT.OnState(part, last, classless, dk, list)
    if part == "1" or not CL.building then
        CL.building = {}
    end
    for id, rank in string.gmatch(list or "", "(%d+):(%d+)") do
        CL.building[tonumber(id)] = tonumber(rank)
    end
    if last ~= "1" then
        return false
    end
    CL.ranks = CL.building
    CL.building = nil
    CL.on = classless == "1"
    CL.dk = dk == "1"
    return true
end

function Source:Classless()
    return CL.on and NCT.ClassTrees ~= nil
end

-- the classes a classless character has trees from: every class, the Death Knight only for Death Knights
function Source:ClassList()
    local list = {}
    for i, class in ipairs(NCT.ClassTrees or {}) do
        if class.token ~= "DEATHKNIGHT" or CL.dk then
            list[#list + 1] = i
        end
    end
    return list
end

function Source:ClassPoints(i)
    local points = 0
    for _, tree in ipairs(NCT.ClassTrees[i].trees) do
        for _, talent in ipairs(tree.talents) do
            points = points + (CL.ranks[talent.id] or 0)
        end
    end
    return points
end

function Source:SelectedClass()
    local list = self:ClassList()
    for _, i in ipairs(list) do
        if i == classIndex then
            return i
        end
    end
    -- the first time: the class with the most points (yours, for a converted character), else the first
    local best, bestPoints = list[1], -1
    for _, i in ipairs(list) do
        local points = self:ClassPoints(i)
        if points > bestPoints then
            best, bestPoints = i, points
        end
    end
    classIndex = best
    return best
end

function Source:SelectClass(i)
    classIndex = i
end

function Source:IsPreview()
    return GetCVarBool("previewTalents") and true or false
end

function Source:SetPreview(on)
    SetCVar("previewTalents", on and "1" or "0")
end

-- number of talent groups (dual spec: 2) and the active one
function Source:Groups(pet)
    return GetNumTalentGroups(false, pet) or 1, GetActiveTalentGroup(false, pet) or 1
end

-- a hunter pet with talents
function Source:HasPetTalents()
    local hasUI, isHunterPet = HasPetUI()
    return (hasUI and isHunterPet and (GetNumTalentTabs(false, true) or 0) > 0) and true or false
end

local function AddPrereqs(talent, preview, ...)
    for k = 1, select("#", ...), 4 do
        local tier, column, learnable, previewLearnable = select(k, ...)
        if tier and column then
            local met
            if preview then met = previewLearnable else met = learnable end
            talent.prereqs[#talent.prereqs + 1] = { tier = tier, column = column, met = met and true or false }
        end
    end
end

-- a classless character's view: the trees of the class picked in the window. The server only reports the active
-- spec's ranks; another spec shows empty until it is activated
local function ReadClassless(self, group)
    local _, active = self:Groups(false)
    local isActive = (group == active)
    local ci = self:SelectedClass()
    local class = NCT.ClassTrees[ci]
    local view = {
        classless = true, classIndex = ci, className = class.name, pet = false, group = group, preview = false,
        active = isActive, trees = {}, maxTier = 0, maxColumn = 0, pointsPerTier = PLAYER_POINTS_PER_TIER,
        unspent = GetUnspentTalentPoints(false, false, group) or 0, pending = false, totalSpent = 0,
    }
    local function RankOf(id)
        return isActive and (CL.ranks[id] or 0) or 0
    end
    for _, rank in pairs(CL.ranks) do
        view.totalSpent = view.totalSpent + (isActive and rank or 0)
    end
    -- the class's points: they open the rows of all its trees (nikocraft_talents.cpp, SharesRows)
    view.classSpent = 0
    for t, data in ipairs(class.trees) do
        local tree = { index = t, id = data.id, name = data.name, icon = data.icon, background = data.background,
            spent = 0, previewSpent = 0, talents = {} }
        local byId = {}
        for _, d in ipairs(data.talents) do
            byId[d.id] = d
            tree.spent = tree.spent + RankOf(d.id)
        end
        tree.shown = tree.spent
        view.classSpent = view.classSpent + tree.spent
        for i, d in ipairs(data.talents) do
            local name, _, icon = GetSpellInfo(d.ranks[1])
            local talent = {
                id = d.id, tree = t, index = i, name = name or "?", icon = icon, tier = d.row, column = d.column,
                rank = RankOf(d.id), maxRank = #d.ranks, spells = d.ranks, prereqs = {}, meets = true,
                treeName = data.name,
            }
            talent.shownRank = talent.rank
            local dep = d.dep and byId[d.dep]
            if dep then
                local met = RankOf(dep.id) >= d.depRank
                talent.prereqs[1] = { tier = dep.row, column = dep.column, met = met }
                talent.dep = { name = GetSpellInfo(dep.ranks[1]) or "?", rank = d.depRank, met = met }
                talent.meets = met
            end
            tree.talents[#tree.talents + 1] = talent
            if d.row > view.maxTier then view.maxTier = d.row end
            if d.column > view.maxColumn then view.maxColumn = d.column end
        end
        view.trees[#view.trees + 1] = tree
    end
    return view
end

-- everything the window draws for the pet or not, and a talent group
function Source:Read(pet, group)
    if not pet and self:Classless() then
        return ReadClassless(self, group)
    end
    local preview = self:IsPreview()
    local _, active = self:Groups(pet)
    local view = {
        pet = pet, group = group, preview = preview, active = (group == active),
        trees = {}, maxTier = 0, maxColumn = 0,
        pointsPerTier = pet and PET_POINTS_PER_TIER or PLAYER_POINTS_PER_TIER,
    }
    view.unspent = (GetUnspentTalentPoints(false, pet, group) or 0) - (GetGroupPreviewTalentPointsSpent(pet, group) or 0)
    view.pending = (GetGroupPreviewTalentPointsSpent(pet, group) or 0) > 0

    for t = 1, GetNumTalentTabs(false, pet) or 0 do
        local name, icon, spent, background, previewSpent = GetTalentTabInfo(t, false, pet, group)
        local tree = {
            index = t, name = name or "?", icon = icon, background = background,
            spent = spent or 0, previewSpent = previewSpent or 0, talents = {},
        }
        tree.shown = tree.spent + (preview and tree.previewSpent or 0)
        for i = 1, GetNumTalents(t, false, pet) or 0 do
            local tname, ticon, tier, column, rank, maxRank, exceptional, meets, previewRank, meetsPreview =
                GetTalentInfo(t, i, false, pet, group)
            if tname and tier and column then
                local talent = {
                    tree = t, index = i, name = tname, icon = ticon, tier = tier, column = column,
                    rank = rank or 0, maxRank = maxRank or 1, exceptional = exceptional, prereqs = {},
                }
                if preview then
                    talent.shownRank = previewRank or 0
                    talent.meets = meetsPreview and true or false
                else
                    talent.shownRank = talent.rank
                    talent.meets = meets and true or false
                end
                AddPrereqs(talent, preview, GetTalentPrereqs(t, i, false, pet, group))
                tree.talents[#tree.talents + 1] = talent
                if tier > view.maxTier then view.maxTier = tier end
                if column > view.maxColumn then view.maxColumn = column end
            end
        end
        view.trees[#view.trees + 1] = tree
    end
    return view
end

-- what a right-click does on this talent: "preview" (take a planned point back), "refund" (a learned point back,
-- the server checks the tree can spare it), or nil
function Source:RightClickAction(view, talent)
    if not view.active then
        return nil
    end
    if view.classless then
        return talent.rank > 0 and "refund" or nil
    end
    if view.preview and talent.shownRank > talent.rank then
        return "preview"
    end
    if talent.rank > 0 and not view.pet then
        return "refund"
    end
    return nil
end

-- asks the server (nikocraft_talents.cpp) for one point of a talent back; it answers with "R", ok, message
function Source:Refund(talent)
    local id = talent.id
    if not id then
        local link = GetTalentLink(talent.tree, talent.index, false, false, nil, false)
        id = link and tonumber(string.match(link, "talent:(%d+)"))
    end
    if id then
        Send("R\t" .. id)
    end
end

-- a classless character's talent link (the client builds these itself only for its own class's trees)
local function ClasslessLink(talent)
    return string.format("|cff4e96f7|Htalent:%d:%d|h[%s]|h|r", talent.id, talent.rank - 1, talent.name)
end

local function ClasslessClick(self, view, talent, button)
    if IsModifiedClick("CHATLINK") then
        ChatEdit_InsertLink(ClasslessLink(talent))
        return
    end
    if not view.active then
        return
    end
    if button == "LeftButton" then
        Send("L\t" .. talent.id) -- the server checks the rules and answers like a refund
    elseif button == "RightButton" and self:RightClickAction(view, talent) == "refund" then
        self:Refund(talent)
    end
end

local function ClasslessTooltip(self, view, talent)
    local spell = talent.spells[math.max(1, talent.rank)]
    GameTooltip:SetHyperlink("spell:" .. spell)
    GameTooltip:AddLine(string.format("Rank %d/%d", talent.rank, talent.maxRank), 1, 1, 1)
    -- points anywhere in the class open the row
    local needed = (talent.tier - 1) * view.pointsPerTier
    if (view.classSpent or 0) < needed then
        GameTooltip:AddLine(string.format("Requires %d points in %s talents", needed, view.className), 1, 0.1, 0.1)
    end
    if talent.dep and not talent.dep.met then
        GameTooltip:AddLine(string.format("Requires %d point%s in %s", talent.dep.rank, talent.dep.rank == 1 and "" or "s",
            talent.dep.name), 1, 0.1, 0.1)
    end
    if talent.rank > 0 and talent.rank < talent.maxRank then
        local nextName, nextRank = GetSpellInfo(talent.spells[talent.rank + 1])
        if nextName then
            GameTooltip:AddLine("Next: " .. nextName .. (nextRank and nextRank ~= "" and (" (" .. nextRank .. ")") or ""), 0.6, 0.6, 0.6)
        end
    end
    if view.active then
        if talent.rank < talent.maxRank then
            GameTooltip:AddLine("Click: learn a point", 0.1, 1, 0.1)
        end
        if talent.rank > 0 then
            GameTooltip:AddLine("Right-click: refund a point (free)", 0.5, 0.8, 1)
        end
    end
    GameTooltip:Show()
end

-- left-click: a point (a planned point in preview mode); right-click: take a planned point back, or refund a learned
-- one; shift-click: link
function Source:Click(view, talent, button)
    if view.classless then
        return ClasslessClick(self, view, talent, button)
    end
    if IsModifiedClick("CHATLINK") then
        local link = GetTalentLink(talent.tree, talent.index, false, view.pet, view.group, view.preview)
        if link then
            ChatEdit_InsertLink(link)
        end
        return
    end
    if not view.active then
        return -- like the standard window: only the active spec takes points
    end
    if button == "LeftButton" then
        if view.preview then
            AddPreviewTalentPoints(talent.tree, talent.index, 1, view.pet, view.group)
        else
            LearnTalent(talent.tree, talent.index, view.pet, view.group)
        end
    elseif button == "RightButton" then
        local action = self:RightClickAction(view, talent)
        if action == "preview" then
            AddPreviewTalentPoints(talent.tree, talent.index, -1, view.pet, view.group)
        elseif action == "refund" then
            if view.pending then
                NCT.Say("Learn or reset the points you planned first, then refund.", true)
            else
                self:Refund(talent)
            end
        end
    end
end

function Source:Tooltip(view, talent)
    if view.classless then
        return ClasslessTooltip(self, view, talent)
    end
    GameTooltip:SetTalent(talent.tree, talent.index, false, view.pet, view.group, view.preview)
    local action = self:RightClickAction(view, talent)
    if action == "preview" then
        GameTooltip:AddLine("Right-click: take a planned point back", 0.5, 0.8, 1)
    elseif action == "refund" then
        GameTooltip:AddLine("Right-click: refund a point (free)", 0.5, 0.8, 1)
    end
    GameTooltip:Show()
end

-- a message from the talent window: errors in red in the middle of the screen too
function NCT.Say(text, isError)
    if isError then
        UIErrorsFrame:AddMessage(text, 1.0, 0.1, 0.1, 1.0)
    end
    DEFAULT_CHAT_FRAME:AddMessage("|cffffd200NikoCraft Talents:|r " .. text)
end

function Source:LearnPreview(view)
    LearnPreviewTalents(view.pet)
end

function Source:ResetPreview(view)
    ResetGroupPreviewTalentPoints(view.pet, view.group)
end

function Source:Activate(group)
    SetActiveTalentGroup(group)
end
