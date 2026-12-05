-- NikoCraft: factionless - Harbormaster Kozzle leaves Booty Bay's dock too: a character with no faction is made where it
-- starts - its people's home, Booty Bay, or the place picked on the creation screen's Start row.
DELETE FROM `creature` WHERE `id1` = 930530;
DELETE FROM `creature_template_model` WHERE `CreatureID` = 930530;
DELETE FROM `creature_template` WHERE `entry` = 930530;
DELETE FROM `npc_text` WHERE `ID` BETWEEN 930530 AND 930533;
