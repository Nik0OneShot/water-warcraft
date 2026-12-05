-- NikoCraft: the Lich King's knight (2026-11-28) - the Death Knight starter chain's fork (docs/CLASSLESS.md). After
-- Unmasked, Mordelyn offers The Voice Goes Quiet (to Velric Thorne, the Ebon Blade) or The Voice Remains: back to the
-- Lich King in Acherus, a pledge (src/server/scripts/Custom/nikocraft_deathknight_script.cpp) - every side your enemy,
-- the Scourge yours, Acherus your home (in the throne's phase: a quartermaster, an innkeeper, the Master's gryphons).

DELETE FROM `quest_template` WHERE `ID` = 930018;
INSERT INTO `quest_template` (`ID`, `QuestType`, `QuestLevel`, `MinLevel`, `QuestSortID`, `QuestInfoID`, `SuggestedGroupNum`,
  `RewardNextQuest`, `RewardXPDifficulty`, `RewardMoney`, `Flags`, `AllowableRaces`, `RewardItem1`, `RewardAmount1`, `LogTitle`,
  `LogDescription`, `QuestDescription`, `AreaDescription`, `QuestCompletionLog`, `RequiredNpcOrGo1`, `RequiredNpcOrGoCount1`,
  `RequiredItemId1`, `RequiredItemCount1`, `ObjectiveText1`) VALUES
(930018, 2, 60, 60, -372, 0, 0, 0, 1, 10000, 0, 0, 0, 0, 'The Voice Remains',
 'Have Mordelyn send you to the Lich King in Acherus, and pledge yourself to him.',
 'His last word. The demon tongue, as his horn came away in your hand. I watched it strike at the Master''s voice in you.$B$BBut you are still standing at these gates, $N. You came back. If the voice were gone, would you have come back?$B$BListen. Under the silence. He is still there - fainter, but there. The dreadlord could not cut a knight of the Lich King loose with a single word.$B$BThe Ebon Blade''s rider waits on the road for the ones who want to be free. Let him wait. Tell me to send you home to the Master, and I will.',
 '', 'Pledge yourself to the Lich King in Acherus (Mordelyn sends you).', 0, 0, 0, 0, '');

-- a Death Knight's, after Unmasked; it or The Voice Goes Quiet, not both
DELETE FROM `quest_template_addon` WHERE `ID` = 930018;
INSERT INTO `quest_template_addon` (`ID`, `AllowableClasses`, `PrevQuestID`, `ExclusiveGroup`) VALUES (930018, 32, 930014, 930015);
UPDATE `quest_template_addon` SET `ExclusiveGroup` = 930015 WHERE `ID` = 930015;

DELETE FROM `creature_queststarter` WHERE `quest` = 930018;
INSERT INTO `creature_queststarter` (`id`, `quest`) VALUES (930002, 930018);
DELETE FROM `creature_questender` WHERE `quest` = 930018;
INSERT INTO `creature_questender` (`id`, `quest`) VALUES (930004, 930018);

DELETE FROM `quest_offer_reward` WHERE `ID` = 930018;
INSERT INTO `quest_offer_reward` (`ID`, `RewardText`) VALUES
(930018, 'You came back. They all hear me again, in the end - but you never stopped listening.$B$BKneel, knight. Not as a stray the dreadlord threw at my feet. As mine.');

-- the knight's services: Acherus in the throne's phase (256), by the throne. Scourge Invaders (2048) - friendly to the
-- knight's side (2023), as the Scourge is
-- (930021-930022 were these three's ids with 930020 - the Sentient Chest's: the old rows go, the chest's stays)
DELETE FROM `creature_template` WHERE `entry` IN (930021, 930022) OR `entry` BETWEEN 930030 AND 930032;
INSERT INTO `creature_template` (`entry`, `name`, `subname`, `gossip_menu_id`, `minlevel`, `maxlevel`, `faction`, `npcflag`,
  `speed_walk`, `speed_run`, `scale`, `rank`, `unit_class`, `unit_flags`, `type`, `type_flags`, `AIName`, `MovementType`,
  `HealthModifier`, `ManaModifier`, `RegenHealth`, `flags_extra`, `ScriptName`) VALUES
(930030, 'Gravewarden Ossa', 'Quartermaster of the Scourge', 0, 60, 60, 2048, 4224, 1, 1.14286, 1, 1, 1, 768, 6, 0, '', 0, 5, 1, 1, 2, ''),
(930031, 'Keeper Vael', 'Innkeeper of Acherus', 0, 60, 60, 2048, 1, 1, 1.14286, 1, 1, 1, 768, 6, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_loyal_innkeeper'),
(930032, 'Wingmaster Kral', 'The Lich King''s Gryphons', 0, 60, 60, 2048, 1, 1, 1.14286, 1, 1, 1, 768, 6, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_loyal_gryphon');

DELETE FROM `creature_template_model` WHERE `CreatureID` IN (930021, 930022) OR `CreatureID` BETWEEN 930030 AND 930032;
INSERT INTO `creature_template_model` (`CreatureID`, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, `VerifiedBuild`) VALUES
(930030, 0, 10427, 1, 1, 0),   -- a necromancer's robes
(930031, 0, 10432, 1, 1, 0),   -- a deathspeaker's
(930032, 0, 10427, 1, 1, 0);

DELETE FROM `creature` WHERE `guid` BETWEEN 9300020 AND 9300022 OR `guid` BETWEEN 9300030 AND 9300032;
INSERT INTO `creature` (`guid`, `id1`, `map`, `zoneId`, `areaId`, `spawnMask`, `phaseMask`, `position_x`, `position_y`, `position_z`,
  `orientation`, `spawntimesecs`, `wander_distance`, `MovementType`, `Comment`) VALUES
(9300030, 930030, 609, 4298, 0, 1, 256, 2350.5, -5660.0, 426.03, 4.5, 300, 0, 0, 'NikoCraft: the Lich King''s knight - quartermaster (throne phase)'),
(9300031, 930031, 609, 4298, 0, 1, 256, 2360.5, -5668.5, 426.03, 2.6, 300, 0, 0, 'NikoCraft: the Lich King''s knight - innkeeper (throne phase)'),
(9300032, 930032, 609, 4298, 0, 1, 256, 2348.0, -5668.0, 426.03, 0.3, 300, 0, 0, 'NikoCraft: the Lich King''s knight - gryphons (throne phase)');

-- the quartermaster: water and food (the repairs are its own)
DELETE FROM `npc_vendor` WHERE `entry` IN (930020, 930030);
INSERT INTO `npc_vendor` (`entry`, `slot`, `item`, `maxcount`, `incrtime`, `ExtendedCost`) VALUES
(930030, 0, 8766, 0, 0, 0),    -- Morning Glory Dew
(930030, 1, 8952, 0, 0, 0);    -- Roasted Quail
