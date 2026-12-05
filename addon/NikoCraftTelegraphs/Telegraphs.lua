--[[
  NikoCraft Telegraphs - the server's telegraphs, drawn around you (docs/TELEGRAPHS.md).

  Every enemy announces its attacks before they land: a wind-up (its cast bar) and a shape - a swing's cone in front of
  it, a spell's circle where you stood or around the caster, a breath's cone. Whoever is outside the shape when it lands
  dodges it. The server sends the shapes near you ten times a second ("NCTG" addon messages); this draws them on a radar
  under your character - you are the arrow in the middle, ahead is up - and warns you while you stand in one.

  A message: "T" then entries "|shape,ahead,left,size,width,heading,ms,inside" - shape c (circle) or k (cone); its place
  ahead of you and to your left, its radius or length (tenths of a yard); a cone's width and heading (degrees, to the
  left of where you face); the ms until it lands; 1 while you stand in it. "T+" continues the list, a bare "T" clears it.

  The shapes are drawn on the ground under the enemies now (the server and the client patch), so the radar starts off:
  /ntg - on / off.  /ntg big, /ntg small - its size.
]]

local PREFIX = "NCTG"
local YARDS = 30                -- the radar reaches this far around you
local SIZES = { small = 200, big = 320 }
local TEXTURES = {
    c = "Interface\\AddOns\\NikoCraftTelegraphs\\circle",
    k90 = "Interface\\AddOns\\NikoCraftTelegraphs\\cone90",
    k120 = "Interface\\AddOns\\NikoCraftTelegraphs\\cone120",
}
local STALE = 0.6               -- seconds without a message: the shapes are old news

NCTelegraphsDB = NCTelegraphsDB or {}
NikoCraftTelegraphs = NikoCraftTelegraphs or {}
local NCTG = NikoCraftTelegraphs

local frame = CreateFrame("Frame", "NikoCraftTelegraphsFrame", UIParent)
frame:SetFrameStrata("LOW")
frame:SetPoint("CENTER", UIParent, "CENTER", 0, -110)
frame:Hide()
NCTG.frame = frame

local you = frame:CreateTexture(nil, "OVERLAY")
you:SetTexture("Interface\\Minimap\\MinimapArrow")
you:SetWidth(22)
you:SetHeight(22)
you:SetPoint("CENTER", frame, "CENTER", 0, 0)

local warning = frame:CreateFontString(nil, "OVERLAY", "GameFontNormalHuge")
warning:SetPoint("BOTTOM", frame, "TOP", 0, 6)
warning:SetTextColor(1, 0.25, 0.15)
NCTG.warning = warning

local shapes = {}               -- the current list
local pool = {}                 -- textures, reused
local lastMessage = 0
NCTG.shapes = shapes
NCTG.pool = pool

local function Size()
    return SIZES[NCTelegraphsDB.size or "small"] or SIZES.small
end

-- turn a texture `a` radians counterclockwise around its middle (its shape keeps inside the middle circle)
local function Rotate(tex, a)
    local c, s = math.cos(a), math.sin(a)
    local function uv(dx, dy)
        return 0.5 + dx * c + dy * s, 0.5 - (-dx * s + dy * c)
    end
    local ulx, uly = uv(-0.5, 0.5)
    local llx, lly = uv(-0.5, -0.5)
    local urx, ury = uv(0.5, 0.5)
    local lrx, lry = uv(0.5, -0.5)
    tex:SetTexCoord(ulx, uly, llx, lly, urx, ury, lrx, lry)
end
NCTG.Rotate = Rotate

function NCTG.Draw()
    local size = Size()
    frame:SetWidth(size)
    frame:SetHeight(size)
    local scale = size / 2 / YARDS           -- px a yard
    local used, inside, soonest = 0, false, nil
    for _, s in ipairs(shapes) do
        local dist = math.sqrt(s.ahead * s.ahead + s.left * s.left)
        if dist - s.size <= YARDS then
            used = used + 1
            local tex = pool[used]
            if not tex then
                tex = frame:CreateTexture(nil, "ARTWORK")
                pool[used] = tex
            end
            if s.shape == "k" then
                tex:SetTexture(s.width >= 105 and TEXTURES.k120 or TEXTURES.k90)
                Rotate(tex, math.rad(s.heading))
            else
                tex:SetTexture(TEXTURES.c)
                tex:SetTexCoord(0, 1, 0, 1)
            end
            local px = math.max(4, 2 * s.size * scale)
            tex:SetWidth(px)
            tex:SetHeight(px)
            tex:ClearAllPoints()
            tex:SetPoint("CENTER", frame, "CENTER", -s.left * scale, s.ahead * scale)
            if s.inside then
                tex:SetVertexColor(1, 0.15, 0.1, 0.75)
                inside = true
                if not soonest or s.ms < soonest then
                    soonest = s.ms
                end
            else
                tex:SetVertexColor(1, 0.6, 0.15, 0.45)
            end
            tex:Show()
        end
    end
    for i = used + 1, #pool do
        pool[i]:Hide()
    end
    NCTG.drawn = used
    if inside then
        warning:SetText(string.format("MOVE!  %.1f", soonest / 1000))
    else
        warning:SetText("")
    end
    NCTG.inside = inside
    if used > 0 and NCTelegraphsDB.radar then
        frame:Show()
    else
        frame:Hide()
    end
end

-- one message from the server
function NCTG.Read(msg)
    local append = string.sub(msg, 1, 2) == "T+"
    if not append then
        for i = #shapes, 1, -1 do
            shapes[i] = nil
        end
    end
    for entry in string.gmatch(msg, "|([^|]+)") do
        local shape, ahead, left, size, width, heading, ms, inside =
            string.match(entry, "^(%a),(%-?%d+),(%-?%d+),(%d+),(%d+),(%-?%d+),(%d+),(%d)$")
        if shape then
            table.insert(shapes, {
                shape = shape, ahead = tonumber(ahead) / 10, left = tonumber(left) / 10, size = tonumber(size) / 10,
                width = tonumber(width), heading = tonumber(heading), ms = tonumber(ms), inside = inside == "1",
            })
        end
    end
    lastMessage = GetTime()
    NCTG.Draw()
end

local events = CreateFrame("Frame")
events:RegisterEvent("CHAT_MSG_ADDON")
events:SetScript("OnEvent", function(_, _, prefix, msg)
    if prefix == PREFIX and msg then
        NCTG.Read(msg)
    end
end)

-- between messages: the countdown, and old shapes go when the server falls silent
events:SetScript("OnUpdate", function(_, elapsed)
    if #shapes == 0 then
        return
    end
    for _, s in ipairs(shapes) do
        s.ms = math.max(0, s.ms - elapsed * 1000)
    end
    if GetTime() - lastMessage > STALE then
        for i = #shapes, 1, -1 do
            shapes[i] = nil
        end
    end
    NCTG.Draw()
end)

SLASH_NCTG1 = "/ntg"
SlashCmdList["NCTG"] = function(arg)
    arg = string.lower(arg or "")
    if NCTG.Toggle and NCTG.Toggle(arg) then     -- incoming, plate, flash (Incoming.lua)
        return
    end
    if SIZES[arg] then
        NCTelegraphsDB.size = arg
        DEFAULT_CHAT_FRAME:AddMessage("|cffffd200NikoCraft Telegraphs:|r " .. arg .. ".")
    else
        NCTelegraphsDB.radar = not NCTelegraphsDB.radar
        DEFAULT_CHAT_FRAME:AddMessage("|cffffd200NikoCraft Telegraphs:|r the radar is " .. (NCTelegraphsDB.radar and "on" or "off") ..
            " (/ntg big or small for its size).")
    end
    NCTG.Draw()
end
