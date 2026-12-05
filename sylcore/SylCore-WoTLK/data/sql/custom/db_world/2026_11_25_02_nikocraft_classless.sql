-- NikoCraft classless: the Adventurer (docs/CLASSLESS.md in the repack). The Adventurer is the Warrior class, which
-- the client patch renames and offers to every race - so every race needs what a race/class pair needs to be
-- created. The Warrior had them all but the Blood Elf. Kept in step with tools/client-patch/build.py (CharBaseInfo,
-- CharStartOutfit).

-- 1) Where a Blood Elf Adventurer starts: Sunstrider Isle, like the Blood Elf Paladin
DELETE FROM `playercreateinfo` WHERE `race` = 10 AND `class` = 1;
INSERT INTO `playercreateinfo` (`race`, `class`, `map`, `zone`, `position_x`, `position_y`, `position_z`, `orientation`) VALUES
(10, 1, 530, 3431, 10349.6, -6357.29, 33.4026, 5.31605);

-- 2) The action bars of the other Adventurers (Attack, Heroic Strike) with the Blood Elf's Arcane Torrent
DELETE FROM `playercreateinfo_action` WHERE `race` = 10 AND `class` = 1;
INSERT INTO `playercreateinfo_action` (`race`, `class`, `button`, `action`, `type`) VALUES
(10, 1, 72, 6603, 0),
(10, 1, 73, 78, 0),
(10, 1, 82, 28730, 0),
(10, 1, 84, 6603, 0),
(10, 1, 96, 6603, 0);

-- 3) Arcane Torrent: the racial skill only has it for the Blood Elf's own classes - the mana one, since Adventurers
--    use mana (used with PlayerStart.CustomSpells = 1)
DELETE FROM `playercreateinfo_spell_custom` WHERE `racemask` = 512 AND `classmask` = 1 AND `Spell` = 28730;
INSERT INTO `playercreateinfo_spell_custom` (`racemask`, `classmask`, `Spell`, `Note`) VALUES
(512, 1, 28730, 'Arcane Torrent (NikoCraft: Blood Elf Adventurers)');

-- 4) The starting clothes and hammer of a Blood Elf Paladin (CharStartOutfit rows 343 / 344), male and female
DELETE FROM `charstartoutfit_dbc` WHERE `ID` IN (368, 369);
INSERT INTO `charstartoutfit_dbc` VALUES
(368, 10, 1, 0, 0, 24143, 24145, 24146, 23346, 0, -1, -1, 6948, 0, 0, 0, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 36789, 36790, 36793, 2380, -1, -1, -1, 6418, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 4, 7, 8, 17, -1, -1, -1, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1),
(369, 10, 1, 1, 0, 24143, 24145, 24146, 23346, 0, -1, -1, 6948, 0, 0, 0, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 36789, 36790, 36793, 2380, -1, -1, -1, 6418, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 4, 7, 8, 17, -1, -1, -1, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1);
