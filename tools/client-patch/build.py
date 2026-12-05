"""
Builds NikoCraft's patch for the WoW 3.3.5a client: Data\\patch-N.MPQ in the client folder.

The client reads its own copy of the game tables (DBFilesClient\\*.dbc), not the server's. Where NikoCraft changes a
table on the server (the *_dbc tables in the world database) and the client decides something from it too, the same
change has to reach the client - this patch carries it. A Data\\patch-?.MPQ is read after the client's own archives,
so its files win. Restart WoW after it changes.

When the patch changes, the client's Cache folder is cleared too: it keeps item data (class limits among them) from
earlier sessions, and would show the old ones.

The character creation screen (Interface\\GlueXML\\CharacterCreate.lua) is changed too, so that it shows the
Adventurer alone, centred, with its own description: the original is read from the client's archives and a NikoCraft
block appended (GLUE_ADDITIONS). The client only loads a changed login screen file once patch_exe.py has turned off
its signature check in Wow.exe - with an unpatched Wow.exe the file is left out of the patch (else the game would
not start).

The spell book files the classless Adventurer's spells by class - General and a tab per class (CLASS_TABS): new skill
lines and rows in the skill tables, and the spell book (Interface\\FrameXML\\SpellBookFrame.lua, SPELLBOOK_ADDITIONS)
with room for the tabs. That interface file loads once patch_exe.py has turned off the in-game interface's check too;
without it neither part is in the patch.

The level cap (docs/LEVELS.md): the gems and enchants the server scaled for it are in
repack\\server\\nikocraft_enchants.txt, the spells (trinkets, potions, procs, creature spells) in nikocraft_spells.txt,
the copies of the shared creature spells in nikocraft_spell_copies.txt, the client's own level displays (the Dungeon
Finder, battleground brackets, achievements) in nikocraft_client_levels.txt - written by the worldserver at startup; their
numbers go into the client's SpellItemEnchantment.dbc and Spell.dbc (the tooltips; the copies are added to Spell.dbc).
After changing the cap, start the server once, then build the patch again (deploy, or by hand).

Run by tools\\deploy.ps1; by hand:  python tools\\client-patch\\build.py [client folder]

Keep EDITS in step with the server-side SQL named in each comment.
"""
import os
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mpq  # noqa: E402
import patch_exe  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DBC_DIR = os.path.join(ROOT, 'repack', 'data', 'dbc')    # the tables as the client ships them (extracted from it)
PATCH_NAME = 'patch-N.MPQ'
ENCHANTS_FILE = os.path.join(ROOT, 'repack', 'server', 'nikocraft_enchants.txt')  # the level cap's scaled enchants
SPELLS_FILE = os.path.join(ROOT, 'repack', 'server', 'nikocraft_spells.txt')      # ... and the spells it scaled
COPIES_FILE = os.path.join(ROOT, 'repack', 'server', 'nikocraft_spell_copies.txt')  # ... copies of shared creature spells
CLIENT_LEVELS_FILE = os.path.join(ROOT, 'repack', 'server', 'nikocraft_client_levels.txt')  # ... the client's level displays
ITEM_COPIES_FILE = os.path.join(ROOT, 'repack', 'server', 'nikocraft_item_copies.txt')    # loot made at your level
ITEM_COPY_BASE, ITEM_COPY_STRIDE = 2000000, 80     # sylcore nikocraft_loot.h: copy = BASE + slot * STRIDE + level - 1
SPELL_FIELDS = 234         # Spell.dbc (3.3.5a): 234 fields; EffectDieSides[3] at 74, EffectBasePoints[3] at 80
SPELL_DIE_SIDES = 74
SPELL_START_RECOVERY_TIME = 206   # the global cooldown a spell starts (205: its category)
SPELL_INTERRUPT_FLAGS, SPELL_CHANNEL_INTERRUPT_FLAGS = 31, 33   # a cast's and a channel's interrupts (movement: 0x1; 0x8, 0x10, 0x20)
SPELL_BASE_POINTS = 80

ADVENTURER = 1                       # classless: the Warrior class, renamed (sylcore nikocraft_classless.h)
PATH_CLASSES = (4, 8)                # factionless: the classes the creation screen's path rides in (Rogue, Mage)
PLAYABLE_RACES = [1, 2, 3, 4, 5, 6, 7, 8, 10, 11]


def read_dbc(table):
    with open(os.path.join(DBC_DIR, table), 'rb') as f:
        data = f.read()
    magic, count, fields, size, strsize = struct.unpack_from('<4s4I', data)
    if magic != b'WDBC':
        raise ValueError('%s: not a WDBC table' % table)
    return data, count, fields, size, strsize


def dbc_rows(table):
    """The records of a table as the client ships it, as tuples of 32-bit words."""
    data, count, _, size, _ = read_dbc(table)
    return [struct.unpack_from('<%dI' % (size // 4), data, 20 + i * size) for i in range(count)]


# Not changed for classless: the class masks of the class lines in the skill tables (SkillLineAbility,
# SkillRaceClassInfo). Marking every class's spell lines as the Adventurer's would give it 27 spell book tabs; it
# gets a tab per class instead (CLASS_TABS, below).


def pack_outfit(rid, race, cls, sex, items, displays, slots):
    """A CharStartOutfit record as 32-bit words: race, class, sex and outfit share one word."""
    u = lambda v: v & 0xFFFFFFFF  # noqa: E731
    return [rid, race | cls << 8 | sex << 16] + [u(v) for v in items + displays + slots]


# Blood Elf Adventurer: the Blood Elf Paladin's clothes and hammer
# (sylcore data/sql/custom/db_world/2026_11_25_02_nikocraft_classless.sql, charstartoutfit_dbc 368 / 369)
_BE_ITEMS = [24143, 24145, 24146, 23346, 0, -1, -1, 6948, 0, 0, 0, 0] + [-1] * 12
_BE_DISPLAY = [36789, 36790, 36793, 2380, -1, -1, -1, 6418] + [-1] * 16
_BE_SLOTS = [4, 7, 8, 17, -1, -1, -1, 0] + [-1] * 16

# The client reads some tables in runs: all the rows of one skill must follow each other (it builds its skill map
# by walking the table and starting a new entry whenever the skill changes - a row of an existing skill added at the
# end becomes a second entry that hides the first). The field that groups the rows; build_files checks every run
# stays in one piece.
GROUPED = {
    'SkillRaceClassInfo.dbc': 1,    # SkillID
    'SkillLineAbility.dbc': 1,      # SkillLine
}

# table -> edits:
#   ('or', record id, field, bits)    sets bits in a field
#   ('put', [fields])                 adds / replaces a record (32-bit words); a new record of a GROUPED table goes
#                                     right after the others of its group
#   ('append', [[fields], ...])       adds new records at the end, in this order (new groups of a GROUPED table)
#   ('str', record id, field, text)   points a string field at new text
#   ('set', record id, field, value)  sets a 32-bit field
#   ('rule', function)                function(records) changes records in place
EDITS = {
    # the 40-player Naxxramas (sylcore data/sql/custom/db_world/2026_11_28_20_nikocraft_naxx40_instance.sql): Naxxramas's
    # 10-player heroic difficulty is the vanilla version - 40 players, a weekly lockout
    'MapDifficulty.dbc': [
        ('put', [754, 533, 2] + [0] * 16 + [16712190, 604800, 40, 0]),   # ID, map, difficulty, message x16 + mask, reset, size, label
        ('str', 754, 3, 'You must be level 60 and in a raid group to enter.'),
        ('str', 754, 22, 'RAID_DIFFICULTY_40PLAYER'),
    ],
    # Factionless (docs/FACTIONLESS.md): the "no faction" a factionless character wears - its own faction (1161, no
    # reputation) and template (2240: ours PLAYER, friends none, enemies MONSTER). The client decides creatures'
    # reactions from these (sylcore data/sql/custom/db_world/2026_11_28_10_nikocraft_factionless.sql)
    'Faction.dbc': [
        ('append', [[1161, 0xFFFFFFFF] + [0] * 37 + [16712190] + [0] * 16 + [16712190]]),   # reputation index -1
        ('str', 1161, 23, 'Factionless'),
    ],
    'FactionTemplate.dbc': [
        ('append', [[2240, 1161, 72, 1, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0]]),
    ],
    # Undead remember Common (sylcore data/sql/custom/db_world/2026_11_25_00_nikocraft_undead_common.sql). The client
    # builds the chat Language menu (and which chat it can read) from these, so without them an Undead who knows
    # Common on the server still only had Orcish and Gutterspeak
    'SkillLineAbility.dbc': [
        ('or', 590, 3, 16),                          # Language: Common (skill 98, spell 668): races 1101 -> + Undead
        # factionless: a side chosen against your race speaks its tongue - the client lists Common for the Horde races
        # and Orcish for the Alliance races once they know it (the server's rules: skillraceclassinfo 41 / 49, 972 / 973)
        ('or', 590, 3, 674),                         # Language: Common (spell 668): + orcs, tauren, trolls, blood elves
        ('or', 592, 3, 1101),                        # Language: Orcish (spell 669): + the Alliance races
    ],
    'SkillRaceClassInfo.dbc': [
        # skill 98 for the Undead, like the Alliance rule (row 40) - next to rows 40 and 41: added at the end, it
        # hid them and humans lost Common in the client (their only language)
        ('put', [971, 98, 16, 1535, 128, 0, 0, 0]),
        # factionless: the cross-side languages for Death Knights too (rows 41 / 49 leave them out)
        ('put', [972, 98, 674, 32, 160, 0, 21, 0]),
        ('put', [973, 109, 1101, 32, 160, 0, 21, 0]),
    ],
    # classless: the Warrior class is called Adventurer (Name, enUS; the male / female forms are empty and fall back)
    'ChrClasses.dbc': [
        ('str', ADVENTURER, 4, 'Adventurer'),
    ],
    'CharStartOutfit.dbc': [
        ('put', pack_outfit(368, 10, ADVENTURER, 0, _BE_ITEMS, _BE_DISPLAY, _BE_SLOTS)),
        ('put', pack_outfit(369, 10, ADVENTURER, 1, _BE_ITEMS, _BE_DISPLAY, _BE_SLOTS)),
    ],
}

def char_base_info():
    """CharBaseInfo: the race / class pairs that exist. The client's own pairs stay - it caches which spells each pair
    may have from this table, and a character whose pair is missing (a Death Knight) loses its languages and spells
    there - plus the Adventurer for every race (the Blood Elf had no Warrior). Character creation shows only the
    Adventurer (GLUE_ADDITIONS); the server refuses the other classes (CharacterCreating.Disabled.ClassMask)."""
    data, count, _, size, _ = read_dbc('CharBaseInfo.dbc')
    pairs = [tuple(data[20 + i * size:20 + i * size + 2]) for i in range(count)]
    pairs += [(race, ADVENTURER) for race in PLAYABLE_RACES if (race, ADVENTURER) not in pairs]
    # factionless (docs/FACTIONLESS.md): the creation screen's Factionless banner sends its choice in a class the screen
    # never shows - Rogue for no faction, Mage for the other side - so both must be valid for every race; the server reads
    # the class as the path and makes the character an Adventurer (sylcore nikocraft_factionless.cpp OnCreatePacket)
    pairs += [(race, cls) for cls in PATH_CLASSES for race in PLAYABLE_RACES if (race, cls) not in pairs]
    return (struct.pack('<4s4I', b'WDBC', len(pairs), 2, 2, 1) +
            b''.join(struct.pack('<BB', race, cls) for race, cls in pairs) + b'\0')


# Tables the patch writes whole
WHOLE = {
    'CharBaseInfo.dbc': char_base_info,
}


def runs_split(recs, field):
    """The values of `field` whose rows don't all follow each other."""
    seen, prev, split = set(), None, set()
    for r in recs:
        if r[field] != prev:
            if r[field] in seen:
                split.add(r[field])
            seen.add(r[field])
        prev = r[field]
    return split


def edit_dbc(data, edits, group=None):
    magic, count, fields, size, strsize = struct.unpack_from('<4s4I', data)
    if magic != b'WDBC' or size % 4:
        raise ValueError('not a WDBC table of 32-bit fields')
    words = size // 4  # some tables pack bytes into a word, so the field count can be larger than this
    recs = [list(struct.unpack_from('<%dI' % words, data, 20 + i * size)) for i in range(count)]
    strings = bytearray(data[20 + count * size:20 + count * size + strsize])
    by_id = {r[0]: r for r in recs}
    for e in edits:
        if e[0] == 'or':
            _, rid, field, bits = e
            if rid not in by_id:
                raise KeyError('record %d not found' % rid)
            by_id[rid][field] |= bits
        elif e[0] == 'put':
            row = list(e[1]) + [0] * (words - len(e[1]))
            if row[0] in by_id:
                by_id[row[0]][:] = row
            else:
                at = len(recs)
                if group is not None:
                    same = [i for i, r in enumerate(recs) if r[group] == row[group]]
                    if same:
                        at = same[-1] + 1
                recs.insert(at, row)
                by_id[row[0]] = row
        elif e[0] == 'append':
            for row in e[1]:
                row = list(row) + [0] * (words - len(row))
                if row[0] in by_id:
                    raise ValueError('record %d is there already' % row[0])
                recs.append(row)
                by_id[row[0]] = row
        elif e[0] == 'set':
            _, rid, field, value = e
            if rid not in by_id:
                raise KeyError('record %d not found' % rid)
            by_id[rid][field] = value & 0xFFFFFFFF
        elif e[0] == 'str':
            _, rid, field, text = e
            if rid not in by_id:
                raise KeyError('record %d not found' % rid)
            by_id[rid][field] = len(strings)
            strings += text.encode('utf8') + b'\0'
        elif e[0] == 'rule':
            e[1](recs)
        else:
            raise ValueError(e[0])
    if group is not None and runs_split(recs, group):
        raise ValueError('rows of %s split into separate runs - the client would lose the first ones' % sorted(runs_split(recs, group)))
    body = b''.join(struct.pack('<%dI' % words, *r) for r in recs)
    return struct.pack('<4s4I', magic, len(recs), fields, size, len(strings)) + body + bytes(strings)


# The client's own archives, the ones that win first (locale patches, then general patches, then the base locale)
CLIENT_ARCHIVES = [r'enUS\patch-enUS-3.MPQ', r'enUS\patch-enUS-2.MPQ', r'enUS\patch-enUS.MPQ', 'patch-3.MPQ',
                   'patch-2.MPQ', 'patch.MPQ', r'enUS\locale-enUS.MPQ']


def client_file(client, path):
    """A file as the client has it (before NikoCraft's patch)."""
    for name in CLIENT_ARCHIVES:
        archive = os.path.join(client, 'Data', name)
        if not os.path.isfile(archive):
            continue
        try:
            with mpq.Archive(archive) as a:
                data = a.read(path)
        except Exception:  # noqa: BLE001 - not in this archive
            data = None
        if data:
            return data
    raise FileNotFoundError('%s is in none of the client\'s archives' % path)


# Appended to the client's CharacterCreate.lua: it runs after the file's own functions are defined and before the
# screen's frames bind them, so the screen calls these
GLUE_ADDITIONS = r'''

-- ---- NikoCraft: classless - the Adventurer (docs/CLASSLESS.md in the repack) --------------------------------------
-- The only class to pick is the Adventurer (the Warrior class, renamed by the client patch; the server refuses the
-- others). The other classes are not shown at all, and the Adventurer is centred where the class grid was.
NIKOCRAFT_ADVENTURER_INFO = {
	"- Role: any - tank, healer or damage, as you build it.",
	"- Every class trainer teaches you its spells.",
	"- 100 talent points to spend in any class's trees.",
	"- Wears any armor and wields any weapon - train a weapon to master it.",
	"- Uses mana, rage and energy, all at once.",
};
NIKOCRAFT_ADVENTURER_TEXT = "Adventurers answer to no single order. They take up the blade beside warriors, study the arcane with mages, pray with priests and run with rogues - learning from every trainer who will teach them. No road is closed to an Adventurer: a spell from one, a talent from another, until the hero they become is one no single class could have made.";

local NikoCraft_EnumerateClasses = CharacterCreateEnumerateClasses;
function CharacterCreateEnumerateClasses(...)
	NikoCraft_EnumerateClasses(...);
	local available = {};
	NikoCraft_AdventurerIndex = nil;
	NikoCraft_ClassIndex = {};
	for i = 1, (CharacterCreate.numClasses or 0) do
		local button = _G["CharacterCreateClassButton"..i];
		local _, classFile = select(3 * i - 2, ...);
		if ( classFile ) then
			NikoCraft_ClassIndex[classFile] = i;
		end
		if ( button.enable and classFile == "WARRIOR" ) then
			available[#available + 1] = button;
			NikoCraft_AdventurerIndex = i;
		else
			button:Hide();
		end
	end
	if ( #available == 0 or #available == CharacterCreate.numClasses ) then
		return;
	end
	local first = _G["CharacterCreateClassButton1"];
	local parent = first:GetParent();
	local step = first:GetWidth() + 6;
	local rows = math.ceil(#available / 5);
	local top = -463 - (2 - rows) * step / 2;	-- one row: halfway down the two rows the grid had
	for k, button in ipairs(available) do
		local row = math.floor((k - 1) / 5);
		local inRow = math.min(5, #available - row * 5);
		local column = (k - 1) % 5;
		button:ClearAllPoints();
		button:SetPoint("TOP", parent, "TOP", (column - (inRow - 1) / 2) * step, top - row * step);
	end
	CharacterCreateClassName:ClearAllPoints();
	CharacterCreateClassName:SetPoint("BOTTOM", CharacterCreateClassName:GetParent(), "TOP", 0, top + 7);
end

-- The screen opens on a random race and class (and a new race keeps its class): the Adventurer is the only class
-- there is, so it is the one picked, whatever the screen chose
local NikoCraft_SetCharacterClass = SetCharacterClass;
function SetCharacterClass(id)
	if ( not PAID_SERVICE_TYPE and NikoCraft_AdventurerIndex and id ~= NikoCraft_AdventurerIndex ) then
		id = NikoCraft_AdventurerIndex;
		SetSelectedClass(id);
	end
	NikoCraft_SetCharacterClass(id);
	local _, classFileName = GetSelectedClass();
	if ( classFileName == "WARRIOR" ) then
		CharacterCreateClassRolesText:SetText(table.concat(NIKOCRAFT_ADVENTURER_INFO, "\n\n").."\n\n");
		CharacterCreateClassText:SetText(NIKOCRAFT_ADVENTURER_TEXT.."|n|n");
		CharacterCreateClassScrollFrameScrollBar:SetValue(0);
	end
end

-- ---- NikoCraft: factionless - the Factionless banner (docs/FACTIONLESS.md in the repack) ----------------------------
-- Three banners: the Alliance's, the Horde's, and a grey Factionless one beside them (the game's own banner art, its
-- colour taken out). The Factionless banner holds every race: a race picked there has no faction - you come from
-- somewhere else and arrive at Booty Bay. A race picked on its side's banner can join the other side instead (the box at
-- the foot of the race's panel). The choice goes to the server in the class the character is made with - two classes
-- this screen never shows, which the server reads as the path and makes an Adventurer like every character (sylcore
-- nikocraft_factionless.cpp OnCreatePacket).
NIKOCRAFT_PATH = false;         -- false: the race's own side; "FACTIONLESS"; "OTHER": the other side
NIKOCRAFT_PATH_CLASS = { FACTIONLESS = "ROGUE", OTHER = "MAGE" };
NIKOCRAFT_FACTIONLESS_INFO = "|cffffd100No faction.|r You come from somewhere else - you just happen to be %s. Every city starts Neutral to you, and what you do decides who your friends and enemies become.";
NIKOCRAFT_OTHER_SIDE_INFO = "|cffffd100%s of the %s.|r The %s takes you in as one of its own: its cities are your home, its language yours, its battles yours - and the %s your enemy. You start where its people start.";
local NIKOCRAFT_BANNER_X = { -78, 0, 78 };
local NIKOCRAFT_BANNER_WIDTH = 72;
local NIKOCRAFT_ICON = 30;
local NikoCraft_FromFactionless = false;

local function NikoCraft_Banner(name, left, right, x)
	local frame = CharacterCreateConfigurationFrame;
	local banner = frame:CreateTexture(name, "BORDER");
	banner:SetTexture("Interface\\Glues\\CharacterCreate\\UI-CharacterCreate-Banners");
	banner:SetTexCoord(left / 256, (right + 1) / 256, 0, 368 / 512);
	banner:SetWidth(NIKOCRAFT_BANNER_WIDTH);
	banner:SetHeight(368);
	banner:SetPoint("TOP", CharacterCreateOuterBorder1, "TOP", x, -5);
	return banner;
end

local function NikoCraft_Label(label, x, scale)
	local font, size, flags = label:GetFont();
	if ( font and size ) then
		label:SetFont(font, size * scale, flags);
	end
	label:ClearAllPoints();
	label:SetPoint("TOP", CharacterCreateConfigurationFrame, "TOP", x, -20);
end

function NikoCraft_FactionlessRace_OnClick(self)
	local id = self:GetID();
	local side = _G["CharacterCreateRaceButton"..id];
	if ( not side or not side.enable or PAID_SERVICE_TYPE ) then
		self:SetChecked(nil);
		return;
	end
	NIKOCRAFT_PATH = "FACTIONLESS";
	local box = rawget(_G, "NikoCraftOtherSideCheck");
	if ( box ) then
		box:SetChecked(nil);
	end
	NikoCraft_FromFactionless = true;
	side:SetChecked(1);
	CharacterRace_OnClick(side, id);        -- the game's own race change (the model, the classes, the hair)
	NikoCraft_FromFactionless = false;
	CharacterCreateTooltip:Hide();
end

-- Your People and Start: two rows above the name box (the customization rows' bar and arrows), only while a race on
-- the Factionless banner is picked. Your People: the neutral people a character with no faction comes from ("Off":
-- none). Start: where it is made - Automatic (its people's home; Booty Bay with no people), Booty Bay, or one of the
-- places below. The creation packet has no room for them, so Accept keeps them in a setting of the client's,
-- nikocraftCreate = "NC" .. people .. start (each a character, '0' + its place), and Wow.exe's 'create' patch sends its
-- first 4 characters with the packet (tools/client-patch/patch_exe.py; the 'cvar' patch lets this screen make the
-- setting). The server reads them as it makes the character (sylcore nikocraft_factionless.cpp OnCreatePacket).
-- The peoples as the server lists them (s_peoples): Faction.dbc id, the row's name, the panel's name, home, a word
-- about them, whether their tabard comes with them, the lands around their home.
NIKOCRAFT_PEOPLES = {
	{ 169, "Steamwheedle Cartel", "the Steamwheedle Cartel", "Booty Bay", "Goblin traders who own the neutral ports - Booty Bay, Gadgetzan, Ratchet, Everlook. Gold has no banner.", false, "Stranglethorn Vale, levels 30-45" },
	{ 609, "Cenarion Circle", "the Cenarion Circle", "Nighthaven, Moonglade", "Druids of every race, keepers of the balance of nature. No king commands them.", false, "Moonglade, a peaceful vale" },
	{ 576, "Timbermaw Hold", "Timbermaw Hold", "Timbermaw Hold", "The one furbolg tribe the fel never touched. They guard their tunnels and trust few.", false, "Felwood and Winterspring, levels 48-60" },
	{ 59, "Thorium Brotherhood", "the Thorium Brotherhood", "Thorium Point", "Dark Iron smiths who broke from the Firelord and answer to no throne.", false, "the Searing Gorge, levels 43-50" },
	{ 87, "Bloodsail Buccaneers", "the Bloodsail Buccaneers", "Fleet Master Firallon's flagship", "Pirates of the southern seas. Booty Bay hates them - and that's half the fun.", false, "Stranglethorn Vale, levels 30-45" },
	{ 529, "Argent Dawn", "the Argent Dawn", "Light's Hope Chapel", "Sworn against the Scourge, whatever banner you once flew. The dead don't ask.", true, "the Eastern Plaguelands, levels 53-60" },
	{ 270, "Zandalar Tribe", "the Zandalar Tribe", "Yojamba Isle", "The eldest troll tribe - priests and keepers, watching Hakkar stir in Zul'Gurub.", false, "Stranglethorn Vale, levels 30-45" },
	{ 349, "Ravenholdt", "Ravenholdt", "Ravenholdt Manor", "The assassins' league in the hills of Alterac. Contracts, and their own.", false, "the Alterac Mountains, levels 30-40" },
	{ 909, "Darkmoon Faire", "the Darkmoon Faire", "the faire grounds by Goldshire", "The travelling faire goes everywhere and belongs nowhere. Talent is all it asks.", false, "Elwynn Forest, levels 1-10" },
	{ 809, "Shen'dralar", "the Shen'dralar", "Dire Maul, Feralas", "The last highborne of Eldre'Thalas, keepers of a forgotten city's lore.", false, "Feralas, levels 40-50" },
	{ 933, "The Consortium", "the Consortium", "the Stormspire, Netherstorm", "Ethereal traders across worlds. Everything has a price - even you.", true, "Netherstorm, levels 67-70" },
	{ 970, "Sporeggar", "Sporeggar", "Sporeggar, Zangarmarsh", "The small, kind sporelings of the great marsh. They never forget a friend.", true, "Zangarmarsh, levels 60-64" },
	{ 1038, "Ogri'la", "Ogri'la", "Ogri'la, Blade's Edge", "Ogres the crystals made wise, high on the mountains of Outland.", false, "the Blade's Edge Mountains, levels 65-70" },
	{ 935, "The Sha'tar", "the Sha'tar", "the Terrace of Light, Shattrath", "The naaru of Shattrath and all who stand against the Legion.", false, "Terokkar Forest, levels 62-65" },
	{ 1011, "Lower City", "Lower City", "Lower City, Shattrath", "Refugees and exiles of every kind, who look after their own.", true, "Terokkar Forest, levels 62-65" },
	{ 1073, "The Kalu'ak", "the Kalu'ak", "Kamagua, the Howling Fjord", "Tuskarr fishers of Northrend's cold seas. Good fish, good stories.", false, "the Howling Fjord, levels 68-72" },
	{ 1105, "The Oracles", "the Oracles", "Rainspeaker Canopy, Sholazar", "Gorlocs who keep the Makers' shiny things in Sholazar Basin.", false, "Sholazar Basin, levels 76-78" },
	{ 1104, "Frenzyheart Tribe", "the Frenzyheart Tribe", "Frenzyheart Hill, Sholazar", "Wolvar of Sholazar Basin. Strong, proud, and always ready for a fight.", false, "Sholazar Basin, levels 76-78" },
	{ 1091, "Wyrmrest Accord", "the Wyrmrest Accord", "Wyrmrest Temple, Dragonblight", "The dragonflights united to save the world. Alliance and Horde are brief to a dragon.", true, "Dragonblight, levels 71-75" },
	{ 1119, "Sons of Hodir", "the Sons of Hodir", "Dun Niffelem, the Storm Peaks", "Frost giants of the high peaks, keeping the memory of the Titans' guardian.", false, "the Storm Peaks, levels 77-80" },
	{ 1090, "Kirin Tor", "the Kirin Tor", "Dalaran", "The mages of Dalaran. They answer to no throne.", true, "Dalaran, above Crystalsong Forest" },
};
-- the Start row: its name, the lands there (the server's s_starts after Automatic and Booty Bay, in this order)
NIKOCRAFT_STARTS = {
	{ "Automatic" },
	{ "Booty Bay", "Stranglethorn Vale, levels 30-45" },
	{ "Northshire Valley", "the humans' start, levels 1-5" },
	{ "Coldridge Valley", "the dwarves' and gnomes' start, levels 1-5" },
	{ "Shadowglen", "the night elves' start, levels 1-5" },
	{ "Ammen Vale", "the draenei's start, levels 1-5" },
	{ "Valley of Trials", "the orcs' and trolls' start, levels 1-5" },
	{ "Deathknell", "the Forsaken's start, levels 1-5" },
	{ "Camp Narache", "the tauren's start, levels 1-5" },
	{ "Sunstrider Isle", "the blood elves' start, levels 1-5" },
	{ "Westfall", "the Alliance's lands, levels 10-20" },
	{ "Elwynn Forest", "the Alliance's lands, levels 1-10" },
	{ "Dun Morogh", "the Alliance's lands, levels 1-10" },
	{ "Teldrassil", "the Alliance's lands, levels 1-10" },
	{ "Azuremyst Isle", "the Alliance's lands, levels 1-10" },
	{ "Stormwind City", "the Alliance's capital" },
	{ "Durotar", "the Horde's lands, levels 1-10" },
	{ "The Barrens", "the Horde's lands, levels 10-25" },
	{ "Tirisfal Glades", "the Horde's lands, levels 1-10" },
	{ "Mulgore", "the Horde's lands, levels 1-10" },
	{ "Eversong Woods", "the Horde's lands, levels 1-10" },
	{ "Orgrimmar", "the Horde's capital" },
	{ "Ratchet", "a neutral port in the Barrens, levels 10-25" },
	{ "Gadgetzan", "a neutral town in Tanaris, levels 40-50" },
	{ "Everlook", "a neutral town in Winterspring, levels 53-60" },
	{ "Cenarion Hold", "a neutral town in Silithus, levels 55-60" },
	{ "Thorium Point", "a neutral town in the Searing Gorge, levels 43-50" },
	{ "Light's Hope Chapel", "a neutral town in the Eastern Plaguelands, levels 53-60" },
	{ "Shattrath City", "the neutral city of Outland, levels 62-65 around it" },
	{ "Area 52", "a neutral town in Netherstorm, levels 67-70" },
	{ "Dalaran", "the neutral city of Northrend, levels 74-80 around it" },
	{ "Stranglethorn Vale", "wild lands, levels 30-45" },
	{ "Tanaris", "wild lands, levels 40-50" },
	{ "Un'Goro Crater", "wild lands, levels 48-55" },
	{ "Silithus", "wild lands, levels 55-60" },
	{ "Eastern Plaguelands", "wild lands, levels 53-60" },
	{ "Hellfire Peninsula", "wild lands of Outland, levels 58-63" },
	{ "Nagrand", "wild lands of Outland, levels 64-67" },
	{ "Borean Tundra", "wild lands of Northrend, levels 68-72" },
	{ "Howling Fjord", "wild lands of Northrend, levels 68-72" },
	{ "Dragonblight", "wild lands of Northrend, levels 71-75" },
};
NIKOCRAFT_PEOPLE = 0;           -- 0: Off (no people); else a place in NIKOCRAFT_PEOPLES
NIKOCRAFT_START = 0;            -- 0: Automatic; 1: Booty Bay; else NIKOCRAFT_STARTS[NIKOCRAFT_START + 1]
NIKOCRAFT_PEOPLE_NONE = "|cffffd100Your people: none.|r You come from nowhere anyone remembers - no friends yet, and no enemies.";
NIKOCRAFT_PEOPLE_INFO = "|cffffd100Your people: %s.|r %s You start Friendly with them, and %s is your home.";
NIKOCRAFT_START_INFO = "|cffffd100You start at %s|r (%s).";
NIKOCRAFT_CREATE_CVAR = "nikocraftCreate";

-- the people's paragraph on the race panel
function NikoCraft_PeopleText()
	local people = NIKOCRAFT_PEOPLES[NIKOCRAFT_PEOPLE];
	if ( not people ) then
		return NIKOCRAFT_PEOPLE_NONE;
	end
	local text = string.format(NIKOCRAFT_PEOPLE_INFO, people[3], people[5], people[4]);
	if ( people[6] ) then
		text = text.." Their tabard is yours.";
	end
	return text;
end

-- where the character will be made: the place, the lands there
function NikoCraft_StartPlace()
	if ( NIKOCRAFT_START == 0 ) then
		local people = NIKOCRAFT_PEOPLES[NIKOCRAFT_PEOPLE];
		if ( people ) then
			return people[4], people[7];
		end
		return NIKOCRAFT_STARTS[2][1], NIKOCRAFT_STARTS[2][2];
	end
	local start = NIKOCRAFT_STARTS[NIKOCRAFT_START + 1];
	return start[1], start[2];
end

-- the start's line on the race panel
function NikoCraft_StartText()
	local place, lands = NikoCraft_StartPlace();
	return string.format(NIKOCRAFT_START_INFO, place, lands);
end

-- the rows: shown for a race on the Factionless banner, each its value (Off: no people; Automatic)
function NikoCraft_PeopleUpdate()
	local frame = rawget(_G, "NikoCraftPeopleFrame");
	if ( not frame ) then
		return;
	end
	local shown = NIKOCRAFT_PATH == "FACTIONLESS" and not PAID_SERVICE_TYPE;
	for _, row in ipairs({ frame, NikoCraftStartFrame }) do
		if ( shown ) then
			row:Show();
		else
			row:Hide();
		end
	end
	local people = NIKOCRAFT_PEOPLES[NIKOCRAFT_PEOPLE];
	if ( people ) then
		NikoCraftPeopleText:SetText(people[2]);
		NikoCraftPeopleText:SetTextColor(1.0, 1.0, 1.0);
	else
		NikoCraftPeopleText:SetText("Off");
		NikoCraftPeopleText:SetTextColor(0.6, 0.6, 0.6);
	end
	NikoCraftStartText:SetText(NIKOCRAFT_STARTS[NIKOCRAFT_START + 1][1]);
	if ( NIKOCRAFT_START == 0 ) then
		NikoCraftStartText:SetTextColor(0.6, 0.6, 0.6);
	else
		NikoCraftStartText:SetTextColor(1.0, 1.0, 1.0);
	end
end

-- an arrow: the next value (or the one before), round from the last to the first
function NikoCraft_PeopleStep(step)
	local count = #NIKOCRAFT_PEOPLES + 1;
	NIKOCRAFT_PEOPLE = (NIKOCRAFT_PEOPLE + step + count) % count;
	PlaySound("gsCharacterCreationLook");
	NikoCraft_PeopleUpdate();
	SetCharacterRace(GetSelectedRace());        -- the race panel says who they are, and where you start
end

function NikoCraft_StartStep(step)
	local count = #NIKOCRAFT_STARTS;
	NIKOCRAFT_START = (NIKOCRAFT_START + step + count) % count;
	PlaySound("gsCharacterCreationLook");
	NikoCraft_PeopleUpdate();
	SetCharacterRace(GetSelectedRace());
end

local function NikoCraft_RowArrow(name, parent, side, stepper)
	local button = CreateFrame("Button", name, parent);
	button:SetWidth(32);
	button:SetHeight(32);
	button:SetPoint(side, parent, side, 0, 0);
	local arrow = (side == "LEFT") and "Left" or "Right";
	button:SetNormalTexture("Interface\\Glues\\Common\\Glue-"..arrow.."Arrow-Button-Up");
	button:SetPushedTexture("Interface\\Glues\\Common\\Glue-"..arrow.."Arrow-Button-Down");
	button:SetHighlightTexture("Interface\\Glues\\Common\\Glue-"..arrow.."Arrow-Button-Highlight", "ADD");
	button:SetScript("OnClick", function()
		stepper((side == "LEFT") and -1 or 1);
	end);
	return button;
end

-- a row: its title, then the bar with an arrow at each end (NikoCraft<name>Frame / Title / Bar / Text / LeftButton ...)
local function NikoCraft_Row(name, title, stepper)
	local frame = CreateFrame("Frame", "NikoCraft"..name.."Frame", CharacterCreateFrame);
	frame:SetWidth(250);
	frame:SetHeight(44);
	local label = frame:CreateFontString("NikoCraft"..name.."Title", "ARTWORK", "GlueFontNormalSmall");
	label:SetText(title);
	label:SetPoint("TOP", frame, "TOP", 0, 0);
	local bar = CreateFrame("Frame", "NikoCraft"..name.."Bar", frame);
	bar:SetWidth(250);
	bar:SetHeight(32);
	bar:SetPoint("BOTTOM", frame, "BOTTOM", 0, 0);
	local texture = "Interface\\Glues\\CharacterCreate\\CharacterCreate-LabelFrame";
	local left = bar:CreateTexture("NikoCraft"..name.."BarLeft", "BACKGROUND");
	left:SetTexture(texture);
	left:SetTexCoord(0, 0.1953125, 0, 1);
	left:SetWidth(25);
	left:SetHeight(64);
	left:SetPoint("LEFT", bar, "LEFT", 28, 0);
	local right = bar:CreateTexture("NikoCraft"..name.."BarRight", "BACKGROUND");
	right:SetTexture(texture);
	right:SetTexCoord(0.8046875, 1, 0, 1);
	right:SetWidth(25);
	right:SetHeight(64);
	right:SetPoint("RIGHT", bar, "RIGHT", -28, 0);
	local middle = bar:CreateTexture("NikoCraft"..name.."BarMiddle", "BACKGROUND");
	middle:SetTexture(texture);
	middle:SetTexCoord(0.1953125, 0.8046875, 0, 1);
	middle:SetHeight(64);
	middle:SetPoint("LEFT", left, "RIGHT", 0, 0);
	middle:SetPoint("RIGHT", right, "LEFT", 0, 0);
	local text = bar:CreateFontString("NikoCraft"..name.."Text", "ARTWORK", "GlueFontHighlightSmall");
	text:SetPoint("CENTER", bar, "CENTER", 0, 2);
	NikoCraft_RowArrow("NikoCraft"..name.."LeftButton", bar, "LEFT", stepper);
	NikoCraft_RowArrow("NikoCraft"..name.."RightButton", bar, "RIGHT", stepper);
	return frame;
end

local function NikoCraft_PeopleLayout()
	if ( rawget(_G, "NikoCraftPeopleFrame") ) then
		return;
	end
	-- above the name box: Start, and Your People above it
	local start = NikoCraft_Row("Start", "Start", NikoCraft_StartStep);
	start:SetPoint("BOTTOM", CharacterCreateNameEdit, "TOP", 0, 20);
	local people = NikoCraft_Row("People", "Your People", NikoCraft_PeopleStep);
	people:SetPoint("BOTTOM", start, "TOP", 0, 0);
	NikoCraft_PeopleUpdate();
end

-- Accept: the choices kept for the packet (a side's character: the setting emptied, so an older pick can't come back)
function NikoCraft_KeepChoices()
	local value = "";
	if ( NIKOCRAFT_PATH == "FACTIONLESS" ) then
		value = "NC"..string.char(48 + NIKOCRAFT_PEOPLE)..string.char(48 + NIKOCRAFT_START);
	end
	local register = rawget(_G, "RegisterCVar");
	if ( register ) then
		pcall(register, NIKOCRAFT_CREATE_CVAR, "");
	end
	pcall(SetCVar, NIKOCRAFT_CREATE_CVAR, value);
end

local function NikoCraft_Layout()
	if ( rawget(_G, "NikoCraftFactionlessBanner") ) then
		return;
	end
	local frame = CharacterCreateConfigurationFrame;
	-- the banners: the game's two, narrower, and the third beside them (the Horde's ragged one, greyed)
	CharacterCreateBanners:Hide();
	NikoCraft_Banner("NikoCraftAllianceBanner", 33, 122, NIKOCRAFT_BANNER_X[1]);
	NikoCraft_Banner("NikoCraftHordeBanner", 133, 221, NIKOCRAFT_BANNER_X[2]);
	local grey = NikoCraft_Banner("NikoCraftFactionlessBanner", 133, 221, NIKOCRAFT_BANNER_X[3]);
	grey:SetDesaturated(1);
	grey:SetVertexColor(0.95, 0.88, 0.72);
	NikoCraft_Label(CharacterCreateAllianceLabel, NIKOCRAFT_BANNER_X[1], 0.72);
	NikoCraft_Label(CharacterCreateHordeLabel, NIKOCRAFT_BANNER_X[2], 0.72);
	local label = frame:CreateFontString("NikoCraftFactionlessLabel", "OVERLAY", "FactionName_Shadow_Huge");
	label:SetText("FACTIONLESS");
	NikoCraft_Label(label, NIKOCRAFT_BANNER_X[3], 0.5);
	label:SetPoint("TOP", frame, "TOP", NIKOCRAFT_BANNER_X[3], -24);
	-- the two sides' races under their banners
	CharacterCreateRaceButton1:ClearAllPoints();
	CharacterCreateRaceButton1:SetPoint("TOP", frame, "TOP", NIKOCRAFT_BANNER_X[1], -61);
	CharacterCreateRaceButton6:ClearAllPoints();
	CharacterCreateRaceButton6:SetPoint("TOP", frame, "TOP", NIKOCRAFT_BANNER_X[2], -61);
	-- every race under the Factionless banner: the Alliance's on the left, the Horde's on the right, row by row as
	-- beside it
	for i = 1, MAX_RACES do
		local button = CreateFrame("CheckButton", "NikoCraftFactionlessRace"..i, frame, "CharacterCreateRaceButtonTemplate");
		button:SetID(i);
		button:SetWidth(NIKOCRAFT_ICON);
		button:SetHeight(NIKOCRAFT_ICON);
		local name = button:GetName();
		_G[name.."Shadow"]:SetWidth(46);
		_G[name.."Shadow"]:SetHeight(46);
		_G[name.."BevelEdge"]:SetWidth(NIKOCRAFT_ICON);
		_G[name.."BevelEdge"]:SetHeight(NIKOCRAFT_ICON);
		_G[name.."DisableTexture"]:SetWidth(NIKOCRAFT_ICON);
		_G[name.."DisableTexture"]:SetHeight(NIKOCRAFT_ICON);
		_G[name.."PushedTexture"]:SetWidth(NIKOCRAFT_ICON);
		_G[name.."PushedTexture"]:SetHeight(NIKOCRAFT_ICON);
		local row, column = (i - 1) % 5, math.floor((i - 1) / 5);
		button:SetPoint("TOP", frame, "TOP", NIKOCRAFT_BANNER_X[3] + (column == 0 and -17 or 17), -65 - row * 59);
		button:SetScript("OnClick", NikoCraft_FactionlessRace_OnClick);
		button:SetScript("OnMouseDown", function(self)
			if ( self:IsEnabled() == 1 ) then
				_G[self:GetName().."BevelEdge"]:SetPoint("CENTER", self, "CENTER", 2, -2);
				_G[self:GetName().."Shadow"]:SetWidth(40);
				_G[self:GetName().."Shadow"]:SetHeight(40);
			end
		end);
		button:SetScript("OnMouseUp", function(self)
			if ( self:IsEnabled() == 1 ) then
				_G[self:GetName().."BevelEdge"]:SetPoint("CENTER", self, "CENTER", 0, 0);
				_G[self:GetName().."Shadow"]:SetWidth(46);
				_G[self:GetName().."Shadow"]:SetHeight(46);
			end
		end);
	end
	-- the other side: a box at the foot of the race's panel (the description scrolls in the room above it)
	local box = CreateFrame("CheckButton", "NikoCraftOtherSideCheck", CharacterCreateCharacterRace, "GlueCheckButtonTemplate");
	box:SetWidth(26);
	box:SetHeight(26);
	box:SetPoint("BOTTOMLEFT", CharacterCreateCharacterRace, "BOTTOMLEFT", 14, 8);
	CharacterCreateRaceScrollFrame:SetHeight(CharacterCreateRaceScrollFrame:GetHeight() - 24);
	box:SetScript("OnClick", function(self)
		PlaySound("gsCharacterCreationClass");
		if ( self:GetChecked() ) then
			NIKOCRAFT_PATH = "OTHER";
		else
			NIKOCRAFT_PATH = false;
		end
		SetCharacterRace(GetSelectedRace());
	end);
	NikoCraft_PeopleLayout();
end

-- the Factionless banner's icons follow the sex picked, as the sides' do
local NikoCraft_EnumerateRaces = CharacterCreateEnumerateRaces;
function CharacterCreateEnumerateRaces(...)
	NikoCraft_EnumerateRaces(...);
	NikoCraft_Layout();
	local gender = (GetSelectedSex() == SEX_MALE) and "MALE" or "FEMALE";
	local index = 1;
	for i = 1, select("#", ...), 3 do
		local button = rawget(_G, "NikoCraftFactionlessRace"..index);
		local coords = RACE_ICON_TCOORDS[strupper(select(i + 1, ...).."_"..gender)];
		if ( button and coords ) then
			_G[button:GetName().."NormalTexture"]:SetTexCoord(coords[1], coords[2], coords[3], coords[4]);
			_G[button:GetName().."PushedTexture"]:SetTexCoord(coords[1], coords[2], coords[3], coords[4]);
			button.name = select(i, ...);
			button.enable = select(i + 2, ...) == 1;
			button.tooltip = "Factionless "..select(i, ...);
			if ( button.enable and not PAID_SERVICE_TYPE ) then
				SetButtonDesaturated(button);
			else
				SetButtonDesaturated(button, 1);
			end
			button:Show();
		end
		index = index + 1;
	end
	for i = index, MAX_RACES do
		local button = rawget(_G, "NikoCraftFactionlessRace"..i);
		if ( button ) then
			button:Hide();
		end
	end
end

-- a race picked on a side's banner: that side (the other-side box unticked)
local NikoCraft_RaceOnClick = CharacterRace_OnClick;
function CharacterRace_OnClick(self, id)
	if ( not NikoCraft_FromFactionless ) then
		NIKOCRAFT_PATH = false;
		local box = rawget(_G, "NikoCraftOtherSideCheck");
		if ( box ) then
			box:SetChecked(nil);
		end
	end
	NikoCraft_RaceOnClick(self, id);
	SetCharacterRace(GetSelectedRace());
end

-- the race shown: the banner it was picked from lit, the panel telling the path, the backdrop its colour
local NikoCraft_SetCharacterRace = SetCharacterRace;
function SetCharacterRace(id)
	NikoCraft_SetCharacterRace(id);
	if ( not rawget(_G, "NikoCraftFactionlessBanner") or not id ) then
		return;
	end
	local factionless = NIKOCRAFT_PATH == "FACTIONLESS";
	for i = 1, MAX_RACES do
		local button = rawget(_G, "NikoCraftFactionlessRace"..i);
		if ( button ) then
			button:SetChecked((factionless and i == id) and 1 or nil);
		end
	end
	local side = _G["CharacterCreateRaceButton"..id];
	if ( factionless and side ) then
		side:SetChecked(nil);
		_G["CharacterCreateRaceButton"..id.."Text"]:SetText("");
	end
	local race = GetNameForRace();
	local _, faction = GetFactionForRace(id);
	local other = (faction == "Alliance") and "Horde" or "Alliance";
	local box = rawget(_G, "NikoCraftOtherSideCheck");
	if ( box ) then
		_G[box:GetName().."Text"]:SetText("Join the "..other.." instead");
		if ( factionless or PAID_SERVICE_TYPE ) then
			box:Hide();
		else
			box:Show();
			box:SetChecked((NIKOCRAFT_PATH == "OTHER") and 1 or nil);
		end
	end
	NikoCraft_PeopleUpdate();
	local article = string.find(strlower(race or ""), "^[aeiou]") and "an " or "a ";
	local lead;
	local color;
	if ( factionless ) then
		lead = string.format(NIKOCRAFT_FACTIONLESS_INFO, article..strlower(race or "")).."\n\n"..NikoCraft_PeopleText().."\n\n"..NikoCraft_StartText();
		color = { 0.16, 0.14, 0.09 };
	elseif ( NIKOCRAFT_PATH == "OTHER" ) then
		lead = string.format(NIKOCRAFT_OTHER_SIDE_INFO, race or "", other, other, faction);
		local backdrop = FACTION_BACKDROP_COLOR_TABLE[other];
		color = backdrop and { backdrop[4], backdrop[5], backdrop[6] };
	end
	if ( lead ) then
		CharacterCreateRaceAbilityText:SetText(lead.."\n\n"..(CharacterCreateRaceAbilityText:GetText() or ""));
		CharacterCreateRaceScrollFrameScrollBar:SetValue(0);
	end
	if ( color ) then
		for _, value in pairs(FRAMES_TO_BACKDROP_COLOR) do
			local frame = _G[value];
			if ( frame ) then
				frame:SetBackdropColor(color[1], color[2], color[3]);
			end
		end
		CharacterCreateConfigurationBackground:SetVertexColor(color[1], color[2], color[3]);
	end
end

-- a new screen starts on its race's own side
local NikoCraft_CreateOnShow = CharacterCreate_OnShow;
function CharacterCreate_OnShow(...)
	NIKOCRAFT_PATH = false;
	NIKOCRAFT_PEOPLE = 0;
	NIKOCRAFT_START = 0;
	NikoCraft_PeopleUpdate();
	local box = rawget(_G, "NikoCraftOtherSideCheck");
	if ( box ) then
		box:SetChecked(nil);
	end
	NikoCraft_CreateOnShow(...);
end

-- Accept: the path rides in the class the character is made with (the server makes it an Adventurer)
local NikoCraft_Okay = CharacterCreate_Okay;
function CharacterCreate_Okay()
	if ( not PAID_SERVICE_TYPE ) then
		NikoCraft_KeepChoices();
	end
	local marker = NIKOCRAFT_PATH and NIKOCRAFT_PATH_CLASS[NIKOCRAFT_PATH];
	local index = marker and NikoCraft_ClassIndex and NikoCraft_ClassIndex[marker];
	if ( index and not PAID_SERVICE_TYPE ) then
		SetSelectedClass(index);
		NikoCraft_Okay();
		if ( NikoCraft_AdventurerIndex ) then
			SetSelectedClass(NikoCraft_AdventurerIndex);
		end
		return;
	end
	NikoCraft_Okay();
end

'''


# A spell book tab per class (docs/CLASSLESS.md). How the client files a spell (worked out from Wow.exe 12340: 0x542030
# adds a spell to the book, 0x53CA70 sorts it, 0x53BA40 orders the tabs): under the skill of the spell's
# SkillLineAbility row that is valid for the character's race and class (0x812410 - the client's cache of
# those rows), when that skill's SkillRaceClassInfo rule for the pair lacks flag 0x80; with no such row, under General.
# A tab is made when its first spell comes; General goes first, the others by their skill's name. Nothing the server
# sends decides it - the character needn't even have the skill.
# So the Adventurer gets a skill of its own per class ("Paladin", "Mage", ...) whose rows name every spell of that
# class's lines - and the talent rework's new spells - valid for the Adventurer alone. The warrior lines (Arms, Fury,
# Protection) were the Adventurer's already (it is the Warrior class): their rules go to a class no one has, so a
# warrior spell keeps one valid row too. Client side only: the server never decides a tab and does without these
# skills. General and nine classes make 10 tabs where the stock spell book has 8 - SPELLBOOK_ADDITIONS gives it 12,
# so the tabs come only with Wow.exe loading changed interface files (patch_exe.py); without that none of this is in.
CLASS_TABS = [   # class, the tab (its skill's name), the class's lines: their spells go to the tab
    (1, 'Warrior', (26, 256, 257)),         # Arms, Fury, Protection
    (2, 'Paladin', (594, 267, 184)),        # Holy, Protection, Retribution
    (3, 'Hunter', (50, 163, 51)),           # Beast Mastery, Marksmanship, Survival
    (4, 'Rogue', (253, 38, 39, 633)),       # Assassination, Combat, Subtlety, Lockpicking (Pick Lock)
    (5, 'Priest', (613, 56, 78)),           # Discipline, Holy, Shadow Magic
    (7, 'Shaman', (375, 373, 374)),         # Elemental Combat, Enhancement, Restoration
    (8, 'Mage', (237, 8, 6)),               # Arcane, Fire, Frost
    (9, 'Warlock', (355, 354, 593)),        # Affliction, Demonology, Destruction
    (11, 'Druid', (574, 134, 573)),         # Balance, Feral Combat, Restoration
]
CLASSLESS_TAB = (0, 'Classless')  # and one for the Classless spells (tools/classless/classless.py): skill 950, rule 980
CLASS_TAB_SKILL = 950            # + class: the tab's skill (SkillLine; the game's ids go up to 788)
CLASS_TAB_RULE = 980             # + class: its SkillRaceClassInfo rule (the game's go up to 971)
CLASS_TAB_ROW = 30000            # the first new SkillLineAbility row (the game's go up to 21980)
WARRIOR_RULES = (107, 109, 110)  # SkillRaceClassInfo of Arms, Fury and Protection (class mask: the Warrior)
NO_CLASS = 1 << 9                # class 10: there is none
CLASS_LINE_FLAGS = 0x410         # what the class lines' rules have
SKILL_NAME, SKILL_DESC, SKILL_ICON, SKILL_VERB = 3, 20, 37, 38   # SkillLine fields (the enUS strings)


def class_tab_edits():
    """{table: edits} for the per-class tabs, and how many spells they file."""
    skills = {r[0]: r for r in dbc_rows('SkillLine.dbc')}
    by_skill = {}
    for r in dbc_rows('SkillLineAbility.dbc'):
        by_skill.setdefault(r[1], []).append(r)
    new_spells = talent_rework().class_spells()
    adventurer = 1 << (ADVENTURER - 1)
    # spells the client files somewhere for the Adventurer already (a skill whose rule takes it - not the warrior
    # lines, which go) keep their place: a second valid row would leave the choice to the client (Felsteed and
    # Dreadsteed are Demonology's and the Mounts')
    placed_skills = {r[1] for r in dbc_rows('SkillRaceClassInfo.dbc')
                     if (not r[3] or r[3] & adventurer) and r[0] not in WARRIOR_RULES}
    placed = {r[2] for skill in placed_skills for r in by_skill.get(skill, []) if not r[4] or r[4] & adventurer}
    lines, rules, rows = [], [], []
    rid = CLASS_TAB_ROW
    # the Classless spells: their own tab, with NikoCraft's emblem
    cls, name = CLASSLESS_TAB
    skill = CLASS_TAB_SKILL + cls
    line = list(skills[CLASS_TABS[0][2][0]])
    line[0], line[SKILL_ICON] = skill, classless().ICON_CLASSLESS
    line[SKILL_DESC] = line[SKILL_VERB] = 0
    lines += [('put', line), ('str', skill, SKILL_NAME, name)]
    rules.append(('put', [CLASS_TAB_RULE + cls, skill, 0xFFFFFFFF, adventurer, CLASS_LINE_FLAGS, 0, 0, 0]))
    for spell in classless().spell_ids():
        rows.append([rid, skill, spell, 0, adventurer, 0, 0, 0, 0, 0, 0, 0, 0, 0])
        rid += 1
    for cls, name, class_lines in CLASS_TABS:
        skill = CLASS_TAB_SKILL + cls
        line = list(skills[class_lines[0]])     # a class line, as the template
        line[0], line[SKILL_ICON] = skill, skills[class_lines[0]][SKILL_ICON]
        line[SKILL_DESC] = line[SKILL_VERB] = 0  # the empty string
        lines += [('put', line), ('str', skill, SKILL_NAME, name)]
        rules.append(('put', [CLASS_TAB_RULE + cls, skill, 0xFFFFFFFF, adventurer, CLASS_LINE_FLAGS, 0, 0, 0]))
        seen = set(placed)
        for class_line in class_lines:
            for r in by_skill[class_line]:
                if r[2] in seen or (r[4] and not r[4] & (1 << (cls - 1))):
                    continue    # once per spell; a row meant for another class (one Holy spell is the Priest's)
                seen.add(r[2])
                # all races, the Adventurer; the rest as the class's row has it (ranks: the superceding spell)
                rows.append([rid, skill, r[2], 0, adventurer, 0, 0] + list(r[7:14]))
                rid += 1
        for spell in new_spells.get(cls, []):
            if spell not in seen:
                seen.add(spell)
                rows.append([rid, skill, spell, 0, adventurer, 0, 0, 0, 0, 0, 0, 0, 0, 0])
                rid += 1
    rules += [('set', rule, 3, NO_CLASS) for rule in WARRIOR_RULES]
    return {'SkillLine.dbc': lines, 'SkillRaceClassInfo.dbc': rules,
            'SkillLineAbility.dbc': [('append', rows)]}, len(rows)


# Appended to the client's SpellBookFrame.lua (FrameXML; only with Wow.exe patched, see CLASS_TABS): the file defines
# the spell book's functions before its frames are made, so the frames bind these
SPELLBOOK_ADDITIONS = r'''

-- ---- NikoCraft: a tab per class (docs/CLASSLESS.md in the repack) ---------------------------------------------------
-- The classless Adventurer's spells are filed by class: General, Classless and a tab per class, eleven in all, where
-- this book had buttons for 8. Up to 12 tabs; past 8 the column starts higher (just under the title) and its tabs
-- come closer; a class's tab shows the class crest.
MAX_SKILLLINE_TABS = 12;
local NIKOCRAFT_CLASS_TABS = { Warrior = "WARRIOR", Paladin = "PALADIN", Hunter = "HUNTER", Rogue = "ROGUE",
	Priest = "PRIEST", Shaman = "SHAMAN", Mage = "MAGE", Warlock = "WARLOCK", Druid = "DRUID" };
local NIKOCRAFT_CRESTS = "Interface\\Glues\\CharacterCreate\\UI-CharacterCreate-Classes";

local NikoCraft_SpellBookFrame_OnLoad = SpellBookFrame_OnLoad;
function SpellBookFrame_OnLoad(self)
	for i = 9, MAX_SKILLLINE_TABS do
		local tab = CreateFrame("CheckButton", "SpellBookSkillLineTab"..i, self, "SpellBookSkillLineTabTemplate");
		tab:SetID(i);
		tab:SetPoint("TOPLEFT", _G["SpellBookSkillLineTab"..(i - 1)], "BOTTOMLEFT", 0, -17);
		local flash = SpellBookTabFlashFrame:CreateTexture("SpellBookSkillLineTab"..i.."Flash", "OVERLAY");
		flash:SetTexture("Interface\\Buttons\\CheckButtonGlow");
		flash:SetBlendMode("ADD");
		flash:SetWidth(64);
		flash:SetHeight(64);
		flash:SetPoint("CENTER", tab);
		flash:Hide();
		SPELLBOOK_PAGENUMBERS[i] = 1;
	end
	NikoCraft_SpellBookFrame_OnLoad(self);
end

local NikoCraft_SpellBookFrame_Update = SpellBookFrame_Update;
function SpellBookFrame_Update(showing)
	NikoCraft_SpellBookFrame_Update(showing);
	local shown = 0;
	for i = 1, MAX_SKILLLINE_TABS do
		local tab = _G["SpellBookSkillLineTab"..i];
		local class = tab:IsShown() and NIKOCRAFT_CLASS_TABS[tab.tooltip or ""];
		if ( tab:IsShown() ) then
			shown = i;
		end
		if ( class ) then
			tab:SetNormalTexture(NIKOCRAFT_CRESTS);
			tab:GetNormalTexture():SetTexCoord(unpack(CLASS_ICON_TCOORDS[class]));
		elseif ( tab:GetNormalTexture() ) then
			tab:GetNormalTexture():SetTexCoord(0, 1, 0, 1);
		end
	end
	-- 8 tabs fit 17 apart where the stock book has them (65 down, 375 high); more start just under the title and
	-- come closer (394 high, down to the page buttons)
	local top, gap = -65, 17;
	if ( shown > 8 ) then
		top = -36;
		gap = max(2, floor((394 - shown * 32) / (shown - 1)));
	end
	SpellBookSkillLineTab1:ClearAllPoints();
	SpellBookSkillLineTab1:SetPoint("TOPLEFT", SpellBookFrame, "TOPRIGHT", -32, top);
	for i = 2, MAX_SKILLLINE_TABS do
		local tab = _G["SpellBookSkillLineTab"..i];
		tab:ClearAllPoints();
		tab:SetPoint("TOPLEFT", _G["SpellBookSkillLineTab"..(i - 1)], "BOTTOMLEFT", 0, -gap);
	end
end

-- The book hides its "Show All Spell Ranks" box from warriors (their spells had few ranks); to the client the
-- Adventurer is a warrior, and its spells of every class have plenty
local NikoCraft_SpellBookFrame_UpdatePages = SpellBookFrame_UpdatePages;
function SpellBookFrame_UpdatePages()
	NikoCraft_SpellBookFrame_UpdatePages();
	local _, class = UnitClass("player");
	if ( class == "WARRIOR" and SpellBookFrame.bookType == BOOKTYPE_SPELL ) then
		ShowAllSpellRanksCheckBox:Show();
	end
end
'''


def enchant_edits():
    """The level cap: the gems, socket bonuses and enchants the server scaled (sylcore nikocraft_levels.cpp writes
    them at startup) - SpellItemEnchantment's amounts (min and max, fields 5-10) and tooltip text (enUS, field 14)."""
    edits = []
    if not os.path.isfile(ENCHANTS_FILE):
        return edits
    with open(ENCHANTS_FILE, encoding='utf8') as f:
        for line in f:
            line = line.rstrip('\r\n')
            if not line or line.startswith('#'):
                continue
            parts = line.split('\t')
            rid = int(parts[0])
            for i, amount in enumerate(parts[1:4]):
                edits.append(('set', rid, 5 + i, int(amount)))
                edits.append(('set', rid, 8 + i, int(amount)))
            if len(parts) > 4 and parts[4]:
                edits.append(('str', rid, 14, parts[4]))
    return edits


def read_numbers(path, columns):
    """The rows of a file the server writes (tab-separated whole numbers, # comments)."""
    rows = []
    if os.path.isfile(path):
        with open(path, encoding='utf8') as f:
            for line in f:
                line = line.strip()
                if line and not line.startswith('#'):
                    row = tuple(int(x) for x in line.split('\t'))
                    if len(row) != columns:
                        raise ValueError('%s: %r' % (path, line))
                    rows.append(row)
    return rows


def global_cooldown():
    """The global cooldown the server gives a player's spells (npcbots.conf NikoCraft.GlobalCooldown, ms; 0: the game's
    own) - the client's spells must say the same, or the client holds back the next spell till its own runs out."""
    conf = os.path.join(ROOT, 'repack', 'server', 'configs', 'npcbots.conf')
    value = 500
    if os.path.isfile(conf):
        with open(conf, encoding='utf8', errors='replace') as f:
            for line in f:
                if line.strip().startswith('NikoCraft.GlobalCooldown'):
                    try:
                        value = int(line.split('=', 1)[1].split('#')[0].strip())
                    except ValueError:
                        pass
    return max(0, min(value, 1500))


def spell_dbc():
    """The level cap: the spells the server scaled - trinkets, potions, flasks, procs, enchants' buffs, set bonuses,
    creature spells (sylcore nikocraft_levels.cpp writes them at startup) - with their new base points and dice in the
    client's Spell.dbc, so their tooltips show the new numbers. Patched in place (the table is 49 MB).

    And the copies of the shared creature spells (a classic creature's or a player's too): a copy of the spell's row
    under a new id (200000 + the spell) with the numbers of the creatures brought down. The server names the copy on
    the auras those creatures put on (their tooltips), the spell itself on everyone else's. None: nothing scaled."""
    changes = read_numbers(SPELLS_FILE, 4)
    copies = read_numbers(COPIES_FILE, 5)
    reworked = talent_rework().client_spells()
    reworked.update(classless().client_spells())     # the Classless spells (tools/classless/classless.py)
    reworked.update(telegraphs().client_spells())    # the telegraphs' Swing (tools/telegraphs/telegraphs.py)
    gcd = global_cooldown()
    moving = True       # the player casts on the move (sylcore Spell::prepare / update, Unit::RemoveAurasWithInterruptFlags)
    with open(os.path.join(DBC_DIR, 'Spell.dbc'), 'rb') as f:
        data = f.read()
    magic, count, fields, size, strsize = struct.unpack_from('<4s4I', data)
    if magic != b'WDBC' or fields != SPELL_FIELDS:
        raise ValueError('Spell.dbc: not the 3.3.5a layout (%d fields)' % fields)
    rows, order = {}, []
    for i in range(count):
        row = list(struct.unpack_from('<%dI' % fields, data, 20 + i * size))
        rows[row[0]] = row
        order.append(row[0])
    strings = bytearray(data[20 + count * size:20 + count * size + strsize])

    def add_string(text):
        if not text:
            return 0                # the block starts with an empty string
        offset = len(strings)
        strings.extend(text.encode('utf8') + b'\0')
        return offset

    # the talent rework (tools/talents/rework.py) first: its rows replace the game's, or come new
    for sid, (row, texts) in reworked.items():
        row = [v & 0xFFFFFFFF for v in row]
        for block, text in texts.items():
            row[block] = add_string(text)
        if sid not in rows:
            order.append(sid)
        rows[sid] = row
    if reworked:
        print('Talent rework: %d spells' % len(reworked))

    for spell, effect, base, dice in changes:
        if spell in rows and 0 <= effect < 3:
            rows[spell][SPELL_BASE_POINTS + effect] = base & 0xFFFFFFFF
            rows[spell][SPELL_DIE_SIDES + effect] = dice & 0xFFFFFFFF
    if changes:
        print('Level cap: %d spell effects from %s' % (len(changes), SPELLS_FILE))

    # the copies: new rows (they share the spell's strings)
    made = {}
    for copy, spell, effect, base, dice in copies:
        if spell not in rows or (copy in rows and copy not in made) or not 0 <= effect < 3:
            continue    # a spell the client doesn't have (the server's own), or an id taken
        if copy not in made:
            made[copy] = list(rows[spell])
            made[copy][0] = copy
            rows[copy] = made[copy]
            order.append(copy)
        made[copy][SPELL_BASE_POINTS + effect] = base & 0xFFFFFFFF
        made[copy][SPELL_DIE_SIDES + effect] = dice & 0xFFFFFFFF
    if made:
        print('Level cap: %d copies of shared creature spells from %s' % (len(made), COPIES_FILE))
    # the global cooldown: every spell that starts the game's 1 to 1.5 sec one starts the server's (sylcore
    # Spell::TriggerGlobalCooldown) - the client would hold the next spell back otherwise
    if gcd:
        quicker = 0
        for row in rows.values():
            if 1000 <= row[SPELL_START_RECOVERY_TIME] <= 1500 and row[SPELL_START_RECOVERY_TIME] > gcd:
                row[SPELL_START_RECOVERY_TIME] = gcd
                quicker += 1
        print('Global cooldown: %d ms on %d spells' % (gcd, quicker))
    # casting on the move: the client holds a cast back while its character moves, cancels one when it moves, and ends a
    # channel when it moves, turns or jumps - from these flags; the server lets players do it (the client's table is only
    # ever its own character's: creatures keep the game's own on the server)
    if moving:
        freed = 0
        for row in rows.values():
            cast, channel = row[SPELL_INTERRUPT_FLAGS], row[SPELL_CHANNEL_INTERRUPT_FLAGS]
            if (cast & 0x1) or (channel & 0x38):
                row[SPELL_INTERRUPT_FLAGS] = cast & ~0x1
                row[SPELL_CHANNEL_INTERRUPT_FLAGS] = channel & ~0x38
                freed += 1
        print('Casting on the move: %d spells' % freed)
    body = b''.join(struct.pack('<%dI' % fields, *rows[sid]) for sid in order)
    return struct.pack('<4s4I', magic, len(order), fields, size, len(strings)) + body + bytes(strings)


def classless():
    """tools/classless/classless.py: the Classless spells, their icons and the start they replace."""
    sys.path.insert(0, os.path.join(ROOT, 'tools', 'classless'))
    import classless as module  # noqa: E402
    return module


def treasure():
    """tools/treasure/treasure.py: Glimmershards, the treasure bags, the currency, the title and the achievements."""
    sys.path.insert(0, os.path.join(ROOT, 'tools', 'treasure'))
    import treasure as module  # noqa: E402
    return module


def telegraphs():
    """tools/telegraphs/telegraphs.py: the spell a creature's swing winds up with (the cast bar)."""
    sys.path.insert(0, os.path.join(ROOT, 'tools', 'telegraphs'))
    import telegraphs as module  # noqa: E402
    return module


def telegraph_ground():
    """tools/telegraphs/ground.py: the shapes drawn on the ground under a telegraphed attack."""
    sys.path.insert(0, os.path.join(ROOT, 'tools', 'telegraphs'))
    import ground as module  # noqa: E402
    return module


def talent_rework():
    """tools/talents/rework.py: the talent rework's spells and talents (one source for the server's SQL and this)."""
    sys.path.insert(0, os.path.join(ROOT, 'tools', 'talents'))
    import rework  # noqa: E402
    return rework


def level_edits():
    """The level cap: the client's own level displays (sylcore nikocraft_levels.cpp writes them at startup) - the
    Dungeon Finder's levels above the cap at the cap, the battleground brackets the server moved, the achievements for
    reaching a level above the cap out of the achievement window. And the battleground list's lowest levels
    (BattlemasterList, field 30 - the server doesn't read that column): above the cap at the cap, as BattlegroundMgr
    has its templates. (The XP bar goes at the cap by the server: XP off at the cap.) {table: edits}"""
    edits = {}
    cap = 0
    if not os.path.isfile(CLIENT_LEVELS_FILE):
        return edits
    with open(CLIENT_LEVELS_FILE, encoding='utf8') as f:
        for line in f:
            parts = line.rstrip('\r\n').split('\t')
            if not parts[0] or parts[0].startswith('#'):
                continue
            if parts[0] == 'cap':
                cap = int(parts[1])
            elif len(parts) == 4:
                edits.setdefault(parts[0], []).append(('set', int(parts[1]), int(parts[2]), int(parts[3])))
    if cap:
        data, count, fields, size, _ = read_dbc('BattlemasterList.dbc')
        for i in range(count):
            rid, low = struct.unpack_from('<I', data, 20 + i * size)[0], struct.unpack_from('<i', data, 20 + i * size + 30 * 4)[0]
            if low > cap:
                edits.setdefault('BattlemasterList.dbc', []).append(('set', rid, 30, cap))
    return edits


def item_copies_dbc(extra=()):
    """Loot made at your level (docs/SCALING.md): the client's Item.dbc with a row for each item's copy at each level -
    the same class, look and slot as the item, under the copy's id (the client keeps an item's stats under its id, and
    needs its id in Item.dbc to show it). The worldserver writes which items have copies at startup
    (nikocraft_item_copies.txt - start the server once, then deploy). extra: whole rows of NikoCraft's own items
    (the treasure's). None without either."""
    levels, pairs = [], []
    if os.path.isfile(ITEM_COPIES_FILE):
        with open(ITEM_COPIES_FILE, encoding='utf8') as f:
            for line in f:
                parts = line.rstrip('\r\n').split('\t')
                if not parts[0] or parts[0].startswith('#'):
                    continue
                if parts[0] == 'levels':
                    levels = [int(v) for v in parts[1:] if v]
                elif len(parts) == 2:
                    pairs.append((int(parts[0]), int(parts[1])))
    if (not levels or not pairs) and not extra:
        return None
    data, count, fields, size, strsize = read_dbc('Item.dbc')
    body = data[20:20 + count * size]
    strings = data[20 + count * size:20 + count * size + strsize]
    rows = {struct.unpack_from('<I', body, i * size)[0]: body[i * size:(i + 1) * size] for i in range(count)}
    out = bytearray(body)
    items = added = 0
    for base, slot in pairs:
        rec = rows.get(base)
        if rec is None:
            continue
        items += 1
        tail = rec[4:]
        for level in levels:
            out += struct.pack('<I', ITEM_COPY_BASE + slot * ITEM_COPY_STRIDE + level - 1) + tail
            added += 1
    print('Loot at your level: %d copies in Item.dbc (%d items x %d levels)' % (added, items, len(levels)))
    for row in extra:
        if row[0] in rows:
            continue
        out += struct.pack('<%dI' % fields, *[v & 0xFFFFFFFF for v in row])
        added += 1
    return struct.pack('<4s4I', b'WDBC', count + added, fields, size, len(strings)) + bytes(out) + strings


def build_files(client=None):
    """The patch's files. client: the client folder - its Wow.exe says which interface files may change (without
    one, as with an unpatched Wow.exe, none do: no login screen, no class tabs)."""
    exe = os.path.join(client, 'Wow.exe') if client else None
    exe_data = None
    if exe and os.path.isfile(exe):
        with open(exe, 'rb') as f:
            exe_data = f.read()
    login = exe_data is not None and patch_exe.unlocked(exe_data, 'login')
    interface = exe_data is not None and patch_exe.unlocked(exe_data, 'interface')
    files = {}
    spells = spell_dbc()
    if spells:
        files['DBFilesClient\\Spell.dbc'] = spells
    edits_by_table = dict(EDITS)
    enchants = enchant_edits()
    if enchants:
        edits_by_table['SpellItemEnchantment.dbc'] = list(EDITS.get('SpellItemEnchantment.dbc', [])) + enchants
        print('Level cap: %d enchant field edits from %s' % (len(enchants), ENCHANTS_FILE))
    talents = [('put', [v & 0xFFFFFFFF for v in row]) for row in talent_rework().client_talents().values()]
    edits_by_table['Talent.dbc'] = list(edits_by_table.get('Talent.dbc', [])) + talents
    print('Talent rework: %d talents' % len(talents))
    levels = level_edits()
    for table, edits in levels.items():
        edits_by_table[table] = list(edits_by_table.get(table, [])) + edits
    if levels:
        print('Level cap: the client\'s level displays - %s' % ', '.join('%s %d' % (t, len(e)) for t, e in sorted(levels.items())))
    # the Classless spells' icons: NikoCraft's own textures (tools/classless/icons.py, drawn from the client's
    # gauntlet art) - or the game's own icons without a client or Pillow
    textures = {}
    if client:
        try:
            textures = classless().icon_textures(lambda path: client_file(client, path))
        except Exception as e:  # noqa: BLE001 - the icons are a nicety; the spells work with the game's
            print('Classless: the icons were not drawn (%s) - the game\'s own icons stand in' % e)
    files.update(textures)
    edits_by_table['SpellIcon.dbc'] = list(edits_by_table.get('SpellIcon.dbc', [])) + classless().icon_edits(bool(textures))
    print('Classless: %d spells, %s' % (len(classless().spell_ids()), 'NikoCraft\'s icons' if textures else 'the game\'s icons'))
    # telegraphs on the ground: the shapes' models, skins and textures, and their model / display rows
    # (tools/telegraphs/ground.py - the server's rows are in the telegraphs SQL)
    ground = telegraph_ground()
    shapes = ground.client_files()
    if shapes:
        files.update(shapes)
        for table, edits in ground.client_dbc_edits().items():
            edits_by_table[table] = list(edits_by_table.get(table, [])) + edits
        print('Telegraphs: %d ground shapes (%d files)' % (len(ground.entries()), len(shapes)))
    else:
        print('Telegraphs: no ground shapes (numpy / Pillow missing)')
    # ... and the attacks' looks: their wind-ups, hits and impacts (new SpellVisualKit / SpellVisual rows)
    for table, edits in telegraphs().client_dbc_edits().items():
        edits_by_table[table] = list(edits_by_table.get(table, [])) + edits
    print('Telegraphs: the attacks\' looks')
    if interface:
        tabs, filed = class_tab_edits()
        for table, edits in tabs.items():
            edits_by_table[table] = list(edits_by_table.get(table, [])) + edits
        print('Spell book: a tab per class - %d class spells filed under their class' % filed)
    # treasure (tools/treasure/treasure.py): the Glimmershards currency, the title, the minichest achievements
    for table, edits in treasure().client_edits().items():
        edits_by_table[table] = list(edits_by_table.get(table, [])) + edits
    print('Treasure: Glimmershards, the Treasure Hunter title, %d achievements' % len(treasure().ACHIEVEMENTS))
    for table, edits in edits_by_table.items():
        with open(os.path.join(DBC_DIR, table), 'rb') as f:
            files['DBFilesClient\\' + table] = edit_dbc(f.read(), edits, GROUPED.get(table))
    for table, make in WHOLE.items():
        files['DBFilesClient\\' + table] = make()
    copies = item_copies_dbc(treasure().item_rows())     # ... and the treasure's items
    if copies:
        files['DBFilesClient\\Item.dbc'] = copies
    if exe_data is not None:
        if login:
            path = 'Interface\\GlueXML\\CharacterCreate.lua'
            original = client_file(client, path).decode('utf8')
            files[path] = (original.rstrip() + '\r\n' + GLUE_ADDITIONS.replace('\n', '\r\n')).encode('utf8')
        else:
            print('Wow.exe still checks the login screen files - the character creation screen keeps its classes '
                  '(tools\\client-patch\\patch_exe.py)')
        if interface:
            path = 'Interface\\FrameXML\\SpellBookFrame.lua'
            original = client_file(client, path).decode('utf8')
            files[path] = (original.rstrip() + '\r\n' + SPELLBOOK_ADDITIONS.replace('\n', '\r\n')).encode('utf8')
            bars = bar_layout_files(client)
            files.update(bars)
            print('Action bars: the totem bar beside the stance bar (%d interface files)' % len(bars))
            path = 'Interface\\FrameXML\\GlobalStrings.lua'
            original = client_file(client, path).decode('utf8')
            nl = '\r\n' if '\r\n' in original else '\n'
            files[path] = (original.rstrip() + nl + VIGOR_STRINGS.replace('\n', nl)).encode('utf8')
            print('Vigor: the Focus power is called Vigor')
        else:
            print('Wow.exe still checks the in-game interface files - the spell book keeps other classes\' spells in '
                  'General (tools\\client-patch\\patch_exe.py)')
    return files


# The classless Adventurer can have stances (or forms) and totems at once. The game keeps the totem bar
# (MultiCastActionBarFrame) where the stance bar is, hides it while the stance bar shows ("HACK: we have too many bars in
# this game now" - UIParent.lua) and shows it again on its own events, on top of the stance buttons. Instead it goes to
# the right of the stance bar, and a pet bar to the right of the totem bar. {file: [(original text, new text)]} - the
# original as the client has it (tabs; compared with its line ends made \n); a change whose text isn't found is left out.
BAR_LAYOUT = {
    'Interface\\FrameXML\\UIParent.lua': [(
        '\tif ( ( ShapeshiftBarFrame and ShapeshiftBarFrame:IsShown() ) or\n'
        '\t\t ( PossessBarFrame and PossessBarFrame:IsShown() ) ) then\n'
        '\t\tHideMultiCastActionBar();\n',
        '\t-- NikoCraft: stances and totems at once (the classless Adventurer) - the totem bar goes to the right of the\n'
        '\t-- stance bar (NikoCraft_PlaceMultiCastBar, MultiCastActionBarFrame.lua) instead of being hidden\n'
        '\tif ( NikoCraft_PlaceMultiCastBar ) then\n'
        '\t\tNikoCraft_PlaceMultiCastBar();\n'
        '\tend\n'
        '\tif ( PossessBarFrame and PossessBarFrame:IsShown() ) then\n'
        '\t\tHideMultiCastActionBar();\n')],
    'Interface\\FrameXML\\PetActionBarFrame.lua': [(
        'function PetActionBar_UpdatePositionValues()\n'
        '\tif ( PetActionBarFrame_IsAboveShapeshift(true) ) then\n'
        '\t\tPETACTIONBAR_XPOS = 36;\n'
        '\telseif ( MainMenuBarVehicleLeaveButton and MainMenuBarVehicleLeaveButton:IsShown() ) then\n'
        '\t\tPETACTIONBAR_XPOS = MainMenuBarVehicleLeaveButton:GetRight() + 20;\n'
        '\telseif ( ShapeshiftBarFrame and GetNumShapeshiftForms() > 0 ) then\n'
        '\t\tPETACTIONBAR_XPOS = _G["ShapeshiftButton"..GetNumShapeshiftForms()]:GetRight() + 20;\n'
        '\telseif ( MultiCastActionBarFrame and HasMultiCastActionBar() ) then\n'
        '\t\tPETACTIONBAR_XPOS = MultiCastActionBarFrame:GetRight() + 20;\n',
        'function PetActionBar_UpdatePositionValues()\n'
        '\t-- NikoCraft: measured from the action bar\'s left edge (the bar is the pet bar\'s parent; the game\'s own measured\n'
        '\t-- from the screen\'s, pushing the pet bar right on a wide screen), and right of the totem bar when that one shows\n'
        '\t-- beside the stance bar (the classless Adventurer can have both)\n'
        '\tlocal left = MainMenuBar:GetLeft() or 0;\n'
        '\tif ( PetActionBarFrame_IsAboveShapeshift(true) ) then\n'
        '\t\tPETACTIONBAR_XPOS = 36;\n'
        '\telseif ( MainMenuBarVehicleLeaveButton and MainMenuBarVehicleLeaveButton:IsShown() ) then\n'
        '\t\tPETACTIONBAR_XPOS = MainMenuBarVehicleLeaveButton:GetRight() - left + 20;\n'
        '\telseif ( MultiCastActionBarFrame and HasMultiCastActionBar() and MultiCastActionBarFrame:IsShown() and MultiCastActionBarFrame:GetRight() ) then\n'
        '\t\tPETACTIONBAR_XPOS = MultiCastActionBarFrame:GetRight() - left + 20;\n'
        '\telseif ( ShapeshiftBarFrame and GetNumShapeshiftForms() > 0 and NikoCraft_LastShapeshiftButton and NikoCraft_LastShapeshiftButton() ) then\n'
        '\t\tPETACTIONBAR_XPOS = NikoCraft_LastShapeshiftButton():GetRight() - left + 20;\n'
        '\telseif ( MultiCastActionBarFrame and HasMultiCastActionBar() ) then\n'
        '\t\tPETACTIONBAR_XPOS = MultiCastActionBarFrame:GetRight() - left + 20;\n')],
}
MULTICAST_ADDITIONS = r'''

-- ---- NikoCraft: stances and totems at once (the classless Adventurer) ------------------------------------------------
-- The totem bar sits to the right of the stance bar when that one shows (else where the game puts it): its spot, kept
-- in MULTICASTACTIONBAR_XPOS (its OnUpdate anchors it there every frame) and the managed position.

-- the rightmost stance button showing: an Adventurer can know more stances, forms and auras than the bar's 10 buttons
-- (ShapeshiftButton11 doesn't exist - the totem bar fell back onto the stance bar)
function NikoCraft_LastShapeshiftButton()
	local last;
	for i = 1, (NUM_SHAPESHIFT_SLOTS or 10) do
		local button = _G["ShapeshiftButton"..i];
		if ( button and button:IsShown() and button:GetRight() ) then
			last = button;
		end
	end
	return last;
end

function NikoCraft_PlaceMultiCastBar()
	local x = 30;
	if ( ShapeshiftBarFrame and ShapeshiftBarFrame:IsShown() and GetNumShapeshiftForms() > 0 ) then
		local last = NikoCraft_LastShapeshiftButton();
		local left = MainMenuBar:GetLeft();
		if ( last and left ) then
			x = last:GetRight() - left + 12;
		end
	end
	MULTICASTACTIONBAR_XPOS = x;
	if ( UIPARENT_MANAGED_FRAME_POSITIONS and UIPARENT_MANAGED_FRAME_POSITIONS["MultiCastActionBarFrame"] ) then
		UIPARENT_MANAGED_FRAME_POSITIONS["MultiCastActionBarFrame"].xOffset = x;
	end
end

local NikoCraft_ShowMultiCastActionBar = ShowMultiCastActionBar;
function ShowMultiCastActionBar(doNotSlide)
	NikoCraft_PlaceMultiCastBar();
	NikoCraft_ShowMultiCastActionBar(doNotSlide);
end

-- the stance bar grows or shrinks (a stance, form or aura learned, a form taken) without the bars being laid out again:
-- a frame later (the stance buttons placed by then), out of combat (the bars are protected), the totem bar moves along
local NikoCraft_BarWatch = CreateFrame("Frame");
NikoCraft_BarWatch.pending = true;
NikoCraft_BarWatch:RegisterEvent("PLAYER_ENTERING_WORLD");
NikoCraft_BarWatch:RegisterEvent("UPDATE_SHAPESHIFT_FORMS");
NikoCraft_BarWatch:RegisterEvent("UPDATE_SHAPESHIFT_FORM");
NikoCraft_BarWatch:RegisterEvent("UPDATE_MULTI_CAST_ACTIONBAR");
NikoCraft_BarWatch:RegisterEvent("LEARNED_SPELL_IN_TAB");
NikoCraft_BarWatch:RegisterEvent("PLAYER_REGEN_ENABLED");
NikoCraft_BarWatch:SetScript("OnEvent", function(self)
	self.pending = true;
end);
NikoCraft_BarWatch:SetScript("OnUpdate", function(self)
	if ( not self.pending or InCombatLockdown() ) then
		return;
	end
	self.pending = false;
	local before = MULTICASTACTIONBAR_XPOS;
	NikoCraft_PlaceMultiCastBar();
	if ( MultiCastActionBarFrame and MultiCastActionBarFrame:IsShown() and before ~= MULTICASTACTIONBAR_XPOS ) then
		UIParent_ManageFramePositions();
	end
end);
'''


# Sprint and Vigor (docs/VIGOR.md): a player's Vigor rides on the Focus power (no player has used Focus in 3.3.5; a hunter
# pet's focus reads Vigor too). Appended to GlobalStrings.lua: the later assignment wins.
VIGOR_STRINGS = r'''

-- NikoCraft: sprint and Vigor (docs/VIGOR.md) - a player's Vigor is the Focus power
FOCUS = "Vigor";
FOCUS_COST = "%d Vigor";
FOCUS_COST_PER_TIME = "%d Vigor, plus %d per sec";
ITEM_MOD_POWER_REGEN2_SHORT = "Vigor Per 5 Sec.";
ERR_OUT_OF_FOCUS = "Not enough Vigor";
'''


def bar_layout_files(client):
    """{archive path: bytes}: the client's bar files with the totem bar beside the stance bar (BAR_LAYOUT,
    MULTICAST_ADDITIONS)."""
    files = {}
    for path, changes in BAR_LAYOUT.items():
        original = client_file(client, path).decode('utf8')
        crlf = '\r\n' in original
        text = original.replace('\r\n', '\n')
        done = 0
        for old, new in changes:
            if text.count(old) == 1:
                text = text.replace(old, new)
                done += 1
            else:
                print('Action bars: %s has not the text expected - left as it is' % path)
        if done:
            files[path] = (text.replace('\n', '\r\n') if crlf else text).encode('utf8')
    path = 'Interface\\FrameXML\\MultiCastActionBarFrame.lua'
    original = client_file(client, path).decode('utf8')
    nl = '\r\n' if '\r\n' in original else '\n'
    files[path] = (original.rstrip() + nl + MULTICAST_ADDITIONS.replace('\n', nl)).encode('utf8')
    return files


def clear_cache(client):
    cache = os.path.join(client, 'Cache')
    if os.path.isdir(cache):
        shutil.rmtree(cache, ignore_errors=True)
        print('Cleared the client cache (%s)' % cache)


def main():
    client = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'game', 'World Of Warcraft 3.3.5a')
    if not os.path.isfile(os.path.join(client, 'Wow.exe')):
        print('No WoW client at %s - skipped' % client)
        return 0
    files = build_files(client)
    out = os.path.join(client, 'Data', PATCH_NAME)
    if os.path.isfile(out):
        try:
            with mpq.Archive(out) as old:   # closed before the file is written again
                same = sorted(old.names()) == sorted(files) and all(old.read(n) == d for n, d in files.items())
            if same:
                print('Client patch %s is up to date' % PATCH_NAME)
                return 0
        except Exception:  # noqa: BLE001 - unreadable: rebuild it
            pass
    try:
        mpq.write(out, files)
    except PermissionError:
        print('Could not write %s - is WoW running? Close it and deploy again.' % out)
        return 1
    with mpq.Archive(out) as check:  # read it back the way the client would
        for name, data in files.items():
            if check.read(name) != data:
                raise RuntimeError('%s: %s does not read back' % (out, name))
    clear_cache(client)
    print('Client patch written: %s (%s) - restart WoW to load it' % (out, ', '.join(n.split('\\')[-1] for n in files)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
