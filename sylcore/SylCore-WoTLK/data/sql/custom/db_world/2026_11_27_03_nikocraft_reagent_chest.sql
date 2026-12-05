-- NikoCraft: the Sentient Chest - a reagent bank on demand. Summon Sentient Chest (111013, a Classless spell every
-- character knows: tools/classless/classless.py) puts it in front of you for 3 minutes
-- (scripts/Custom/nikocraft_bank_script.cpp). It is mod-reagent-bank-account's reagent banker (its ScriptName), in a
-- chest: the Titan chest model (27106, The Guardian's Charge's), friendly to everyone, not attackable, rooted and
-- unable to turn - it stands completely still. (2026-11-28: run again - the Lich King's knight's quartermaster had
-- been given this id and replaced the chest; the knight's three NPCs are 930030-930032 now)
SET @CHEST := 930020;

DELETE FROM `creature_template` WHERE `entry` = @CHEST;
INSERT INTO `creature_template` (`entry`, `name`, `subname`, `IconName`, `gossip_menu_id`, `minlevel`, `maxlevel`, `exp`, `faction`,
  `npcflag`, `rank`, `dmgschool`, `baseattacktime`, `rangeattacktime`, `unit_class`, `unit_flags`, `unit_flags2`, `type`, `type_flags`,
  `lootid`, `pickpocketloot`, `skinloot`, `AIName`, `MovementType`, `HoverHeight`, `RacialLeader`, `movementId`, `RegenHealth`,
  `flags_extra`, `ScriptName`) VALUES
-- unit_flags: not attackable 0x2, can't move 0x4, immune to players 0x100 and creatures 0x200; unit_flags2: can't turn 0x8000
-- flags_extra: civilian 0x2
(@CHEST, 'Sentient Chest', 'Reagent Bank', NULL, 0, 60, 60, 0, 35, 1, 0, 0, 2000, 0, 1, 0x306, 0x8000, 10, 0, 0, 0, 0, '', 0, 1, 0,
  0, 1, 2, 'mod_reagent_bank_account');

DELETE FROM `creature_template_model` WHERE `CreatureID` = @CHEST;
INSERT INTO `creature_template_model` (`CreatureID`, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, `VerifiedBuild`) VALUES
(@CHEST, 0, 27106, 1, 1, NULL);

DELETE FROM `creature_template_movement` WHERE `CreatureId` = @CHEST;
INSERT INTO `creature_template_movement` (`CreatureId`, `Ground`, `Swim`, `Flight`, `Rooted`, `Chase`, `Random`, `InteractionPauseTimer`) VALUES
(@CHEST, 0, 0, 0, 1, 0, 0, 0);

-- the spell's script: the summon
DELETE FROM `spell_script_names` WHERE `ScriptName` = 'spell_nikocraft_summon_sentient_chest';
INSERT INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES (111013, 'spell_nikocraft_summon_sentient_chest');
