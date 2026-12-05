-- NikoCraft: the 40-player Naxxramas (docs/NAXX40.md) - the floating necropolis over Plaguewood (optional, on its own):
-- the game's own Naxxramas transport (181056, taxi path 436 - the pre-Wrath event's) as a continent transport on Eastern
-- Kingdoms, as mod-individual-progression restores it (naxx40_gameobjects.sql; MIT, copyright (c) 2021 AzerothCore).
-- Only a sight: the way in is the runestone under it or Archmage Angela Dosantos. Upstream also spawned the transport as
-- an ordinary object 331 yards underground - left out (a transport comes from the transports table).
-- Remove this file (and the row) to go without it.
DELETE FROM `transports` WHERE `guid` = 21 AND `entry` = 181056;
INSERT INTO `transports` (`guid`, `entry`, `name`, `ScriptName`) VALUES
(21, 181056, 'Naxxramas floating in Plaguewood - Eastern Plaguelands', '');

-- speed (Data1) and map (Data6) - the stock row already says 1 and 0
UPDATE `gameobject_template` SET `Data1` = 1, `Data6` = 0 WHERE `entry` = 181056;
