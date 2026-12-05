-- NikoCraft: the Undead remember Common - they were humans once.
-- Their own languages stay exactly as they were: Orcish (the Horde's tongue, what an Undead speaks by default) and
-- Forsaken (Gutterspeak). Common becomes one more language they can pick in chat. New Undead characters get it.
--
-- 1) The skill rules list Common for the Alliance races and every Horde race except the Undead: without a rule the
--    server won't give an Undead the skill (and would drop it at login). Same as the Alliance rule (DBC row 40).
DELETE FROM `skillraceclassinfo_dbc` WHERE `ID` = 971;
INSERT INTO `skillraceclassinfo_dbc` (`ID`, `SkillID`, `RaceMask`, `ClassMask`, `Flags`, `MinLevel`, `SkillTierID`, `SkillCostIndex`) VALUES
(971, 98, 16, 1535, 128, 0, 0, 0);

-- 2) New Undead characters start with the Common skill (300/300 like every language)
DELETE FROM `playercreateinfo_skills` WHERE `raceMask` = 16 AND `classMask` = 0 AND `skill` = 98;
INSERT INTO `playercreateinfo_skills` (`raceMask`, `classMask`, `skill`, `rank`, `comment`) VALUES
(16, 0, 98, 0, 'Language: Common (NikoCraft: the Undead remember it)');

-- 3) ...and the Language: Common spell, which the client lists in the chat language menu. The skill alone doesn't
--    teach it to them (that spell's skill entry is for the Alliance races only). Used with PlayerStart.CustomSpells = 1.
DELETE FROM `playercreateinfo_spell_custom` WHERE `racemask` = 16 AND `classmask` = 0 AND `Spell` = 668;
INSERT INTO `playercreateinfo_spell_custom` (`racemask`, `classmask`, `Spell`, `Note`) VALUES
(16, 0, 668, 'Language: Common (NikoCraft: the Undead remember it)');
