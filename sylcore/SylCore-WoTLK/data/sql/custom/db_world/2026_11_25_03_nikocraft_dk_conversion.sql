-- NikoCraft classless, phase 3: the Death Knight conversion (game/AI/NpcBots/nikocraft_deathknight.h,
-- scripts/Custom/nikocraft_deathknight_script.cpp, docs/CLASSLESS.md in the repack).
--   930001 An Unholy Summons      Haldor the Pale (north of the Ruins of Lordaeron) -> Mordelyn the Hollow
--   930002 The Dreadlord's Mask   Mordelyn (Stratholme's gates): 20 Scarlet Crusaders in Stratholme, confront
--                                 Grand Crusader Dathrohan -> Balnazzar
--   930003 Kneel Before the King  Balnazzar -> the Lich King (Acherus, a phase of your own): submit, or refuse
-- For an Adventurer (class 1 - a Death Knight is class 6) of level 60 or more.

-- the people
DELETE FROM `creature_template` WHERE `entry` BETWEEN 930001 AND 930008;
INSERT INTO `creature_template` (`entry`, `name`, `subname`, `gossip_menu_id`, `minlevel`, `maxlevel`, `faction`, `npcflag`,
  `speed_walk`, `speed_run`, `scale`, `rank`, `unit_class`, `unit_flags`, `type`, `type_flags`, `AIName`, `MovementType`,
  `HealthModifier`, `ManaModifier`, `RegenHealth`, `flags_extra`, `ScriptName`) VALUES
(930001, 'Haldor the Pale', 'Cult of the Damned', 930001, 60, 60, 35, 3, 1, 1.14286, 1, 0, 8, 768, 7, 0, '', 0, 2, 1, 1, 2, ''),
(930002, 'Mordelyn the Hollow', 'Cult of the Damned', 0, 60, 60, 35, 3, 1, 1.14286, 1, 0, 8, 768, 7, 0, '', 0, 2, 1, 1, 2, 'npc_nikocraft_mordelyn'),
(930003, 'Balnazzar', NULL, 0, 62, 62, 35, 3, 1, 1.14286, 1, 1, 2, 768, 3, 0, '', 0, 10, 1, 1, 2, 'npc_nikocraft_balnazzar'),
(930004, 'The Lich King', NULL, 0, 83, 83, 35, 3, 1, 1.14286, 1, 3, 2, 768, 6, 0, '', 0, 100, 1, 1, 2, 'npc_nikocraft_throne_lich_king'),
(930005, 'NikoCraft Dreadlord Watcher', NULL, 0, 60, 60, 35, 0, 1, 1.14286, 1, 0, 1, 33555202, 10, 0, '', 0, 1, 1, 1, 130, 'npc_nikocraft_dreadlord_watcher'),
(930006, 'Scarlet Crusader slain', NULL, 0, 60, 60, 35, 0, 1, 1.14286, 1, 0, 1, 33555202, 10, 0, '', 0, 1, 1, 1, 130, ''),
(930007, 'Kneel before the Lich King', NULL, 0, 60, 60, 35, 0, 1, 1.14286, 1, 0, 1, 33555202, 10, 0, '', 0, 1, 1, 1, 130, ''),
(930008, 'Grand Crusader Dathrohan confronted', NULL, 0, 60, 60, 35, 0, 1, 1.14286, 1, 0, 1, 33555202, 10, 0, '', 0, 1, 1, 1, 130, '');

DELETE FROM `creature_template_model` WHERE `CreatureID` BETWEEN 930001 AND 930008;
INSERT INTO `creature_template_model` (`CreatureID`, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, `VerifiedBuild`) VALUES
(930001, 0, 10427, 1, 1, 0),   -- a necromancer's robes
(930002, 0, 10432, 1, 1, 0),   -- a deathspeaker's
(930003, 0, 10691, 1, 1, 0),   -- Balnazzar
(930004, 0, 24191, 1, 1, 0),   -- the Lich King
(930005, 0, 11686, 1, 1, 0),   -- invisible
(930006, 0, 11686, 1, 1, 0),
(930007, 0, 11686, 1, 1, 0),
(930008, 0, 11686, 1, 1, 0);

-- where they stand: Haldor north of the Ruins of Lordaeron (outside the Undercity, away from its guards - the
-- Alliance can reach him), Mordelyn at Stratholme's main gate, the watcher on Grand Crusader Dathrohan's spot
DELETE FROM `creature` WHERE `guid` BETWEEN 9300001 AND 9300003;
INSERT INTO `creature` (`guid`, `id1`, `map`, `zoneId`, `areaId`, `spawnMask`, `phaseMask`, `position_x`, `position_y`, `position_z`,
  `orientation`, `spawntimesecs`, `wander_distance`, `MovementType`, `Comment`) VALUES
(9300001, 930001, 0, 85, 0, 1, 1, 1968.89, 355.661, 39.631, 4.1, 300, 0, 0, 'NikoCraft: Haldor the Pale (the Death Knight conversion)'),
(9300002, 930002, 0, 139, 0, 1, 1, 3234.0, -4046.9, 108.6, 5.08, 300, 0, 0, 'NikoCraft: Mordelyn the Hollow (the Death Knight conversion)'),
(9300003, 930005, 329, 2017, 0, 1, 1, 3415.84, -3044.54, 136.814, 5.428, 300, 0, 0, 'NikoCraft: the dreadlord watcher (the Death Knight conversion)');

-- what they say
DELETE FROM `npc_text` WHERE `ID` BETWEEN 930001 AND 930005;
INSERT INTO `npc_text` (`ID`, `text0_0`, `text0_1`, `BroadcastTextID0`, `lang0`, `Probability0`) VALUES
(930001, 'A hooded figure watches the road from the shadow of the trees. He smells of grave dirt and old incense.$B$B"You are not like the others who pass this way, are you?"', '', 0, 0, 1),
(930002, 'Mordelyn''s eyes are milky and unblinking.$B$B"The city remembers its dead. Soon it will remember you."', '', 0, 0, 1),
(930003, 'Balnazzar looms over you, wings folded, plainly amused.$B$B"Ner''zhul''s cultists have been whispering your name, mortal. I care nothing for his war - but a soul like yours is a coin worth spending. Go to him. Kneel, or refuse. Either way, I am entertained."', '', 0, 0, 1),
(930004, 'The Lich King regards you in silence. Frost creeps across the floor toward your boots.$B$B"I have watched you, $N. You learned from every master who would have you. Now learn from me - in death. Kneel, and serve. Or leave, and be forgotten."', '', 0, 0, 1),
(930005, 'The Lich King does not even look at you.$B$B"You are not the one I am waiting for."', '', 0, 0, 1);

DELETE FROM `gossip_menu` WHERE `MenuID` = 930001;
INSERT INTO `gossip_menu` (`MenuID`, `TextID`) VALUES (930001, 930001);

-- the quests
DELETE FROM `quest_template` WHERE `ID` BETWEEN 930001 AND 930003;
INSERT INTO `quest_template` (`ID`, `QuestType`, `QuestLevel`, `MinLevel`, `QuestSortID`, `QuestInfoID`, `SuggestedGroupNum`,
  `RewardNextQuest`, `RewardXPDifficulty`, `RewardMoney`, `Flags`, `AllowableRaces`, `LogTitle`, `LogDescription`, `QuestDescription`,
  `AreaDescription`, `QuestCompletionLog`, `RequiredNpcOrGo1`, `RequiredNpcOrGo2`, `RequiredNpcOrGoCount1`, `RequiredNpcOrGoCount2`,
  `ObjectiveText1`, `ObjectiveText2`) VALUES
(930001, 2, 60, 60, 85, 0, 0, 930002, 2, 5000, 0, 0, 'An Unholy Summons',
 'Speak to Mordelyn the Hollow at the gates of Stratholme in the Eastern Plaguelands.',
 'Keep your voice down. The Deathguard have sharp ears, and the Dark Lady has no love for my kind.$B$BThe Cult of the Damned has watched you, $N. Every master who would teach you, you sought out - blade, spell, prayer, it made no difference to you. Such hunger. The Lich King has a use for hunger like yours.$B$BGo east, to the Eastern Plaguelands. My sister in the Cult, Mordelyn the Hollow, waits at the gates of Stratholme. She will tell you what the Master asks of you.',
 '', 'Speak to Mordelyn the Hollow at the gates of Stratholme.', 0, 0, 0, 0, '', ''),
(930002, 2, 60, 60, 2017, 81, 5, 930003, 5, 50000, 0, 0, 'The Dreadlord''s Mask',
 'Slay 20 of the Scarlet Crusade in Stratholme, then stand before Grand Crusader Dathrohan in the Scarlet Bastion - without raising your weapon against him.',
 'The living quarter of Stratholme belongs to the Scarlet Crusade, and the Crusade belongs to Grand Crusader Dathrohan. So they believe. Dathrohan is a mask. Beneath it waits Balnazzar, a dreadlord of the Burning Legion.$B$BThe Master wants a word with him - through you. Cut through his zealots until he cannot ignore you; twenty should do. Then stand before the Grand Crusader in the Scarlet Bastion.$B$BDo not raise your weapon against him. He will show you his true face.',
 '', 'Speak to Balnazzar in Stratholme.', 930006, 930008, 20, 1, 'Scarlet Crusaders slain in Stratholme', 'Grand Crusader Dathrohan confronted'),
(930003, 2, 60, 60, 2017, 0, 0, 0, 0, 0, 0, 0, 'Kneel Before the King',
 'Let Balnazzar send you to the Lich King. Kneel before him - or refuse him.',
 'Do not mistake me for his servant, mortal. The Legion''s dreadlords answer to no dead orc on a frozen chair. But Ner''zhul wants you, and a soul like yours is a coin worth spending.$B$BI will send you to him. What happens there is your own affair. Kneel, and rise as one of his knights. Refuse him, and crawl back to your little life.$B$BTell me when you are ready.',
 '', 'Kneel before the Lich King.', 930007, 0, 1, 0, 'Kneel before the Lich King', '');

DELETE FROM `quest_template_addon` WHERE `ID` BETWEEN 930001 AND 930003;
INSERT INTO `quest_template_addon` (`ID`, `PrevQuestID`) VALUES (930001, 0), (930002, 930001), (930003, 930002);

DELETE FROM `quest_offer_reward` WHERE `ID` BETWEEN 930001 AND 930003;
INSERT INTO `quest_offer_reward` (`ID`, `RewardText`) VALUES
(930001, 'Haldor sent you? Good. I can feel it on you already - the cold, settling in. You have no idea what you are walking toward, $N, and that is exactly how it should be.'),
(930002, 'A mortal who walks through my Crusade and does not even draw on me. How... interesting. Yes, I know who sent you. Ner''zhul''s little cultists are not as quiet as they think.'),
(930003, 'Kneel.');

DELETE FROM `creature_queststarter` WHERE `quest` BETWEEN 930001 AND 930003;
INSERT INTO `creature_queststarter` (`id`, `quest`) VALUES (930001, 930001), (930002, 930002), (930003, 930003);
DELETE FROM `creature_questender` WHERE `quest` BETWEEN 930001 AND 930003;
INSERT INTO `creature_questender` (`id`, `quest`) VALUES (930002, 930001), (930003, 930002), (930004, 930003);

-- Adventurers only: the class as stored (a Death Knight - class 6 - already went through it)
DELETE FROM `conditions` WHERE `SourceTypeOrReferenceId` = 19 AND `SourceEntry` = 930001;
INSERT INTO `conditions` (`SourceTypeOrReferenceId`, `SourceGroup`, `SourceEntry`, `SourceId`, `ElseGroup`, `ConditionTypeOrReference`,
  `ConditionTarget`, `ConditionValue1`, `ConditionValue2`, `ConditionValue3`, `NegativeCondition`, `ErrorType`, `ErrorTextId`, `ScriptName`, `Comment`) VALUES
(19, 0, 930001, 0, 0, 15, 0, 1, 0, 0, 0, 0, 0, '', 'NikoCraft: the Death Knight conversion - Adventurers only');

-- the Scarlet Crusade in Stratholme counts for the second quest
UPDATE `creature_template` SET `KillCredit1` = 930006
WHERE `entry` IN (10418, 10419, 10420, 10421, 10422, 10423, 10424, 10425, 10426, 11043) AND `KillCredit1` = 0;
