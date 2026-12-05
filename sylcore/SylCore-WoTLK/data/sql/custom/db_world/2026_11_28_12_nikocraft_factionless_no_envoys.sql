-- NikoCraft: factionless - the envoys leave Booty Bay's dock. A character with no faction picks its people on the creation
-- screen now; their intro quests and texts go with them. The harbormaster (930530) stays.
DELETE FROM `creature` WHERE `id1` BETWEEN 930500 AND 930520;
DELETE FROM `creature_template_model` WHERE `CreatureID` BETWEEN 930500 AND 930520;
DELETE FROM `creature_template` WHERE `entry` BETWEEN 930500 AND 930520;
DELETE FROM `creature_queststarter` WHERE `quest` BETWEEN 930500 AND 930520;
DELETE FROM `creature_questender` WHERE `quest` BETWEEN 930500 AND 930520;
DELETE FROM `quest_offer_reward` WHERE `ID` BETWEEN 930500 AND 930520;
DELETE FROM `quest_template_addon` WHERE `ID` BETWEEN 930500 AND 930520;
DELETE FROM `quest_template` WHERE `ID` BETWEEN 930500 AND 930520;
DELETE FROM `npc_text` WHERE `ID` BETWEEN 930500 AND 930529 OR `ID` = 930534;
