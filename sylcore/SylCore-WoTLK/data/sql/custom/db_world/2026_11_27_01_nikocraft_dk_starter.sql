-- NikoCraft classless: the Death Knight starter chain - "The Lich King's Due" (game/AI/NpcBots/nikocraft_deathknight.h,
-- scripts/Custom/nikocraft_deathknight_script.cpp, docs/CLASSLESS.md in the repack). For a Death Knight made by the
-- conversion (2026_11_25_03_nikocraft_dk_conversion.sql) - it takes the stock starting quests' place. 930011 Risen the
-- Lich King (Acherus) -> Instructor Razuvious 930012 Etched in Runes Razuvious: engrave a rune on your weapon at a
-- runeforge 930013 What the Dreadlord Hid the Lich King -> Mordelyn the Hollow (Stratholme's gates) 930014 Unmasked
-- Mordelyn: Balnazzar's Horn - the Grand Crusader fought this time 930015 The Voice Goes Quiet Mordelyn -> Velric
-- Thorne, Knight of the Ebon Blade (by the gates). The fork: a branch that stays with the Lich King may start here one
-- day 930016 The Ebon Hold Velric -> Highlord Darion Mograine (Acherus over the Eastern Plaguelands) 930017 Knight of
-- the Ebon Blade Darion: 15 Scourge in the Plaguelands -> the tabard and a deathcharger

-- the people: the knight by Stratholme's gates, and the credits the scripts give
DELETE FROM `creature_template` WHERE `entry` BETWEEN 930011 AND 930013;
INSERT INTO `creature_template` (`entry`, `name`, `subname`, `gossip_menu_id`, `minlevel`, `maxlevel`, `faction`, `npcflag`,
  `speed_walk`, `speed_run`, `scale`, `rank`, `unit_class`, `unit_flags`, `type`, `type_flags`, `AIName`, `MovementType`,
  `HealthModifier`, `ManaModifier`, `RegenHealth`, `flags_extra`, `ScriptName`) VALUES
(930011, 'Velric Thorne', 'Knight of the Ebon Blade', 930011, 60, 60, 35, 3, 1, 1.14286, 1, 0, 1, 768, 6, 0, '', 0, 3, 1, 1, 2, ''),
(930012, 'Rune engraved on your weapon', NULL, 0, 60, 60, 35, 0, 1, 1.14286, 1, 0, 1, 33555202, 10, 0, '', 0, 1, 1, 1, 130, ''),
(930013, 'Scourge destroyed in the Plaguelands', NULL, 0, 60, 60, 35, 0, 1, 1.14286, 1, 0, 1, 33555202, 10, 0, '', 0, 1, 1, 1, 130, '');

DELETE FROM `creature_template_model` WHERE `CreatureID` BETWEEN 930011 AND 930013;
INSERT INTO `creature_template_model` (`CreatureID`, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, `VerifiedBuild`) VALUES
(930011, 0, 25998, 1, 1, 0),   -- a Knight of the Ebon Blade's
(930012, 0, 11686, 1, 1, 0),   -- invisible
(930013, 0, 11686, 1, 1, 0);

-- Velric stands on the road a few steps behind where you arrive, facing the gates (the floor by the gates belongs to a
-- building under the hills: a step off the road is inside the hillside)
DELETE FROM `creature` WHERE `guid` = 9300011;
INSERT INTO `creature` (`guid`, `id1`, `map`, `zoneId`, `areaId`, `spawnMask`, `phaseMask`, `position_x`, `position_y`, `position_z`,
  `orientation`, `spawntimesecs`, `wander_distance`, `MovementType`, `Comment`) VALUES
(9300011, 930011, 0, 139, 0, 1, 1, 3236.7, -4053.9, 108.35, 1.94, 300, 0, 0, 'NikoCraft: Velric Thorne (the Death Knight starter chain)');

-- Highlord Darion Mograine in the Heart of Acherus (over the Eastern Plaguelands) gives and takes the last two quests
UPDATE `creature_template` SET `npcflag` = `npcflag` | 3, `gossip_menu_id` = 930012 WHERE `entry` = 29246;

-- what they say
DELETE FROM `npc_text` WHERE `ID` BETWEEN 930011 AND 930013;
INSERT INTO `npc_text` (`ID`, `text0_0`, `text0_1`, `BroadcastTextID0`, `lang0`, `Probability0`) VALUES
(930011, 'Mordelyn''s milky eyes settle on your runeblade, and she bows her head.$B$B"The Master''s own knight, back at the gates where it began. The city remembers you, $N."', '', 0, 0, 1),
(930012, 'The knight stands like a statue, eyes on the city walls.$B$B"The road from Stratholme is long, Death Knight. Longer, when the voice in your head will not stop."', '', 0, 0, 1),
(930013, 'Highlord Darion Mograine rests both hands on the pommel of his runeblade.$B$B"Acherus hangs free of the Lich King now. So do we."', '', 0, 0, 1);

DELETE FROM `gossip_menu` WHERE `MenuID` IN (930011, 930012);
INSERT INTO `gossip_menu` (`MenuID`, `TextID`) VALUES (930011, 930012), (930012, 930013);

-- Balnazzar's Horn: the Grand Crusader drops it as Balnazzar, for a knight on Unmasked
DELETE FROM `item_template` WHERE `entry` = 930011;
INSERT INTO `item_template` (`entry`, `class`, `subclass`, `SoundOverrideSubclass`, `name`, `displayid`, `Quality`, `Flags`, `BuyCount`,
  `BuyPrice`, `SellPrice`, `InventoryType`, `ItemLevel`, `RequiredLevel`, `maxcount`, `stackable`, `bonding`, `description`, `Material`,
  `VerifiedBuild`) VALUES
(930011, 12, 0, -1, 'Balnazzar''s Horn', 13122, 1, 0, 1, 0, 0, 0, 60, 0, 1, 1, 4, 'Still warm. Still whispering.', -1, 0);

DELETE FROM `creature_loot_template` WHERE `Entry` IN (10812, 10813) AND `Item` = 930011;
INSERT INTO `creature_loot_template` (`Entry`, `Item`, `Reference`, `Chance`, `QuestRequired`, `LootMode`, `GroupId`, `MinCount`, `MaxCount`, `Comment`) VALUES
(10813, 930011, 0, 100, 1, 1, 0, 1, 1, 'NikoCraft: Balnazzar''s Horn (Unmasked)'),
(10812, 930011, 0, 100, 1, 1, 0, 1, 1, 'NikoCraft: Balnazzar''s Horn (Unmasked) - the Grand Crusader dead before his true face');
-- ... and from the Grand Crusader if he dies before he shows his true face: he only becomes Balnazzar as his health
-- passes 40% (healed to full, 1.5 sec later), so one blow from above that - a GM's .damage, a burst - kills him as
-- Dathrohan, who has no loot of his own
UPDATE `creature_template` SET `lootid` = 10812 WHERE `entry` = 10812 AND `lootid` = 0;

-- the quests
DELETE FROM `quest_template` WHERE `ID` BETWEEN 930011 AND 930017;
INSERT INTO `quest_template` (`ID`, `QuestType`, `QuestLevel`, `MinLevel`, `QuestSortID`, `QuestInfoID`, `SuggestedGroupNum`,
  `RewardNextQuest`, `RewardXPDifficulty`, `RewardMoney`, `Flags`, `AllowableRaces`, `RewardItem1`, `RewardAmount1`, `LogTitle`,
  `LogDescription`, `QuestDescription`, `AreaDescription`, `QuestCompletionLog`, `RequiredNpcOrGo1`, `RequiredNpcOrGoCount1`,
  `RequiredItemId1`, `RequiredItemCount1`, `ObjectiveText1`) VALUES
(930011, 2, 60, 60, -372, 0, 0, 930012, 1, 10000, 0, 0, 0, 0, 'Risen',
 'Report to Instructor Razuvious in Acherus.',
 'You were a wanderer, $N. A student of every master who would have you. That life ended here, on your knees.$B$BNow you are mine. A Death Knight of Acherus - and a Death Knight who cannot hold a runeblade is only a corpse with ambitions.$B$BInstructor Razuvious trains my knights. Go to him. He will see what the dreadlord''s gift is worth.',
 '', 'Report to Instructor Razuvious in Acherus.', 0, 0, 0, 0, ''),
(930012, 2, 60, 60, -372, 0, 0, 0, 1, 20000, 0, 0, 0, 0, 'Etched in Runes',
 'Stand at a runeforge in Acherus and use Runeforging from your spell book to engrave a rune on your weapon, then return to Instructor Razuvious.',
 'So you are the one Balnazzar sent us. A dabbler. Sword, staff, prayer book - whatever was nearest to hand.$B$BThat ends here. A Death Knight''s blade is not a tool; it is a covenant. Runes of frost and death, carved into the steel by your own will.$B$BYou already know Runeforging - the Master saw to that. Stand at one of the runeforges of Acherus, call on Runeforging from your spell book, choose a rune and engrave it on your weapon - a weapon worth the rune, made for a fighter of level 40 or more. Then come back, and we will see if it takes.',
 '', 'Return to Instructor Razuvious in Acherus.', 930012, 1, 0, 0, 'Rune engraved on your weapon'),
(930013, 2, 60, 60, -372, 0, 0, 930014, 1, 10000, 0, 0, 0, 0, 'What the Dreadlord Hid',
 'Speak to Mordelyn the Hollow at the gates of Stratholme in the Eastern Plaguelands.',
 'The dreadlord sent you to me as a gift, $N. The Nathrezim give nothing freely.$B$BThey schemed against me once, in Lordaeron, and I cast them out of my kingdom. Balnazzar wears a dead man''s face in Stratholme and calls it a crusade. He sent me a knight, and I wonder what he hopes to see through your eyes.$B$BReturn to the city where you died. Mordelyn the Hollow still waits at the gates; she will show you the way to him.$B$BYour Death Gate opens on Acherus above the Eastern Plaguelands. Stratholme lies to the north-west.',
 '', 'Speak to Mordelyn the Hollow at the gates of Stratholme.', 0, 0, 0, 0, ''),
(930014, 2, 60, 60, -372, 81, 5, 930015, 5, 80000, 0, 0, 0, 0, 'Unmasked',
 'Slay Balnazzar in Stratholme and bring his horn to Mordelyn the Hollow.',
 'The Master''s own knight - and the Master''s own errand. I am honored, $N.$B$BYou remember the Scarlet Bastion. You stood before Grand Crusader Dathrohan, and he dropped his mask for you, and you did not raise your blade.$B$BRaise it now. The Grand Crusader fights as a man until he cannot - then Balnazzar shows himself. Kill the dreadlord, and bring me his horn. The Master will want proof that the Nathrezim bleed.',
 '', 'Return to Mordelyn the Hollow at the gates of Stratholme.', 0, 0, 930011, 1, ''),
(930015, 2, 60, 60, -372, 0, 0, 930016, 1, 10000, 0, 0, 0, 0, 'The Voice Goes Quiet',
 'Speak to Velric Thorne, the Knight of the Ebon Blade watching the road by Stratholme''s gates.',
 'His last word. You heard it too - the demon tongue, as his horn came away in your hand.$B$BI cannot hear the Master in you anymore, $N. When you came back to these gates, his voice rode behind your eyes like a passenger. Now there is... nothing. The dreadlord took him out of you with his dying breath.$B$BThere is a rider on the road who has watched these gates since dawn. Not one of ours. A Knight of the Ebon Blade - the traitors who broke from the Master at Light''s Hope.$B$BGo to him. Go now, before I remember my duty.',
 '', 'Speak to Velric Thorne by the gates of Stratholme.', 0, 0, 0, 0, ''),
(930016, 2, 60, 60, -372, 0, 0, 930017, 1, 10000, 0, 0, 0, 0, 'The Ebon Hold',
 'Speak to Highlord Darion Mograine in the Heart of Acherus, above the Eastern Plaguelands.',
 'Acherus does not hang over the Scarlet Enclave for us anymore, $N. When we broke free at Light''s Hope, the necropolis broke free with us. It floats above the chapel now - the Ebon Hold.$B$BHighlord Darion Mograine leads us. He will want to see you: a knight whose chains a dreadlord broke, by spite or by accident. It does not matter which.$B$BUse your Death Gate. Darion waits in the Heart of Acherus, the lowest hall.',
 '', 'Speak to Highlord Darion Mograine in the Heart of Acherus.', 0, 0, 0, 0, ''),
(930017, 2, 60, 60, -372, 0, 0, 0, 5, 100000, 0, 0, 43155, 1, 'Knight of the Ebon Blade',
 'Destroy 15 of the Scourge in the Plaguelands, then return to Highlord Darion Mograine in the Heart of Acherus.',
 'Velric told me what happened in Stratholme. A dreadlord''s dying word, and the Lich King''s grip on you, gone. We were cast aside at Light''s Hope; you were set free by an enemy. The road matters less than where it ends.$B$BBut words are cheap, and the Ebon Blade is bound by deeds. The Scourge still crawls across the Plaguelands - your old master''s will in rotting flesh.$B$BDestroy fifteen of them. Then come back to me, and swear yourself to the Ebon Blade.',
 '', 'Return to Highlord Darion Mograine in the Heart of Acherus.', 930013, 15, 0, 0, 'Scourge destroyed in the Plaguelands');

-- Death Knights only; one after the other - the first after the conversion's last
DELETE FROM `quest_template_addon` WHERE `ID` BETWEEN 930011 AND 930017;
INSERT INTO `quest_template_addon` (`ID`, `AllowableClasses`, `PrevQuestID`) VALUES
(930011, 32, 930003), (930012, 32, 930011), (930013, 32, 930012), (930014, 32, 930013), (930015, 32, 930014), (930016, 32, 930015),
(930017, 32, 930016);

DELETE FROM `quest_request_items` WHERE `ID` IN (930012, 930014, 930017);
INSERT INTO `quest_request_items` (`ID`, `EmoteOnComplete`, `EmoteOnIncomplete`, `CompletionText`) VALUES
(930012, 0, 0, 'Your blade, knight. Let me see the rune.'),
(930014, 0, 0, 'The horn, $N. Did the dreadlord bleed?'),
(930017, 0, 0, 'The Scourge does not thin itself. Have you done what I asked?');

DELETE FROM `quest_offer_reward` WHERE `ID` BETWEEN 930011 AND 930017;
INSERT INTO `quest_offer_reward` (`ID`, `RewardText`) VALUES
(930011, 'Balnazzar''s gift. Let us see what he sent us.$B$BYou have held a sword before, and a staff, and a holy book. Good. Forget all of them. What you hold now is a runeblade - or it will be.'),
(930012, 'Frost in the steel, death in the edge. It took.$B$BThe Master has words for you, $N. Go back to him. Do not make him wait.'),
(930013, 'You came back to the gates. And the Master''s errand with you, I see it in your eyes - cold, like his.$B$BSo. The dreadlord.'),
(930014, 'The horn of a dreadlord. The Master will be...$B$B<Mordelyn falls silent. Her milky eyes search your face for a long moment.>$B$BWhat did he say to you, $N, before he died?'),
(930015, 'I felt it from the road - one more of us, torn free. The voice in your head is gone, is it not? The silence is the first thing that is yours.$B$BI am Velric Thorne. I rode with Darion Mograine at Light''s Hope, when the Lich King threw us away.'),
(930016, 'Velric''s message came ahead of you. A knight freed by a dreadlord''s spite.$B$BMost of us woke from the Lich King''s dream at Light''s Hope, with Tirion Fordring''s light in our eyes. You woke in Stratholme with a demon''s horn in your hand. Welcome, all the same.'),
(930017, 'It is done, then. Kneel - not to a king this time. To your brothers and sisters.$B$BRise, Knight of the Ebon Blade. Wear our colors, and take a deathcharger from the stables of Acherus; it will carry you wherever the Lich King hides. Acherus is your home now.');

DELETE FROM `creature_queststarter` WHERE `quest` BETWEEN 930011 AND 930017;
INSERT INTO `creature_queststarter` (`id`, `quest`) VALUES
(25462, 930011), (28357, 930012), (25462, 930013), (930002, 930014), (930002, 930015), (930011, 930016), (29246, 930017);
DELETE FROM `creature_questender` WHERE `quest` BETWEEN 930011 AND 930017;
INSERT INTO `creature_questender` (`id`, `quest`) VALUES
(28357, 930011), (28357, 930012), (930002, 930013), (930002, 930014), (930011, 930015), (29246, 930016), (29246, 930017);

-- the stock Death Knight start is not for a converted Death Knight (this chain is): In Service Of The Lich King,
-- its first quest, stays hidden once the conversion's last quest is rewarded
DELETE FROM `conditions` WHERE `SourceTypeOrReferenceId` = 19 AND `SourceEntry` = 12593 AND `ConditionTypeOrReference` = 8 AND `ConditionValue1` = 930003;
INSERT INTO `conditions` (`SourceTypeOrReferenceId`, `SourceGroup`, `SourceEntry`, `SourceId`, `ElseGroup`, `ConditionTypeOrReference`,
  `ConditionTarget`, `ConditionValue1`, `ConditionValue2`, `ConditionValue3`, `NegativeCondition`, `ErrorType`, `ErrorTextId`, `ScriptName`, `Comment`) VALUES
(19, 0, 12593, 0, 0, 8, 0, 930003, 0, 0, 1, 0, 0, '', 'NikoCraft: a converted Death Knight takes The Lich King''s Due instead');
