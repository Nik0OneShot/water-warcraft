-- NikoCraft: the Lich King's knight in Northrend (2026-11-28, docs/CLASSLESS.md "The Lich King's knight"). After the pledge
-- (The Voice Remains, 2026_11_28_03_nikocraft_dk_loyal.sql) the knight's own Lich King waits by the throne in Acherus and
-- sends it through Northrend, one quest after the other (game/AI/NpcBots/nikocraft_deathknight.{h,cpp} KnightKillCredit,
-- scripts/Custom/nikocraft_deathknight_script.cpp):
--   930700 The Keep on the Shore       Valiance Keep: 15 of the Valiance Expedition, General Arlos
--   930701 The Warsong's Last Song     Warsong Hold: 15 of the Warsong Offensive, Overlord Razgor
--   930702 The Harvest of Wintergarde  Wintergarde Keep: 12 defenders slain - each rises as the knight's ghoul for a minute
--   930703 Deserters                   8 Knights of the Ebon Blade, anywhere in Northrend
--   930704 The Crusade Falters         Zul'Drak: 12 of the Argent Crusade, Crusade Commander Korfax
--   930705 At the Citadel's Door       6 of the guard before Icecrown Citadel's gates (the Crusade and the Ebon Blade)
--   930706 Before the Wrathgate        8 at Fordragon Hold, 8 at the Kor'kron Vanguard
--   930707 The Lich King's Champion    Highlord Bolvar Fordragon and Saurfang the Younger: the title "Champion of the Frozen
--                                      Wastes", Rivendare's Deathcharger and the Tabard of Frost
-- Everything the knight fights is hostile to its side (2023): the camps are reputation factions (the pledge put the knight
-- at war with them, hated), and the Wrathgate's two armies (not reputation factions) are forced hostile by the allegiance.
-- The services: the Master's wings - Wingmaster Kral in Acherus and a Bonewing Keeper at five Scourge posts in Northrend
-- fly a knight to each other's posts - and a vault (a banker) in Acherus.
-- Acherus: the knight's Lich King and the vault stand in phase 512, the knights' own bit (a knight in Acherus is in 256|512:
-- the throne's phase and its own), so the conversion's scene in 256 never sees them.

-- ---- the people -------------------------------------------------------------------------------------------------------
DELETE FROM `creature_template` WHERE `entry` BETWEEN 930700 AND 930711;
INSERT INTO `creature_template` (`entry`, `name`, `subname`, `gossip_menu_id`, `minlevel`, `maxlevel`, `faction`, `npcflag`,
  `speed_walk`, `speed_run`, `scale`, `rank`, `unit_class`, `unit_flags`, `type`, `type_flags`, `AIName`, `MovementType`,
  `HealthModifier`, `ManaModifier`, `RegenHealth`, `flags_extra`, `ScriptName`) VALUES
-- the knight's Master (Scourge Invaders: the knight's friends, like the services by the throne)
(930700, 'The Lich King', NULL, 930700, 83, 83, 2048, 3, 1, 1.14286, 1, 3, 1, 768, 6, 0, '', 0, 100, 1, 1, 2, ''),
-- the credits the scripts give (invisible)
(930701, 'Valiance Expedition soldier slain', NULL, 0, 60, 60, 35, 0, 1, 1.14286, 1, 0, 1, 33555202, 10, 0, '', 0, 1, 1, 1, 130, ''),
(930702, 'Warsong Offensive soldier slain', NULL, 0, 60, 60, 35, 0, 1, 1.14286, 1, 0, 1, 33555202, 10, 0, '', 0, 1, 1, 1, 130, ''),
(930703, 'Wintergarde defender raised', NULL, 0, 60, 60, 35, 0, 1, 1.14286, 1, 0, 1, 33555202, 10, 0, '', 0, 1, 1, 1, 130, ''),
(930704, 'Knight of the Ebon Blade slain', NULL, 0, 60, 60, 35, 0, 1, 1.14286, 1, 0, 1, 33555202, 10, 0, '', 0, 1, 1, 1, 130, ''),
(930705, 'Argent crusader slain in Zul''Drak', NULL, 0, 60, 60, 35, 0, 1, 1.14286, 1, 0, 1, 33555202, 10, 0, '', 0, 1, 1, 1, 130, ''),
(930706, 'Guard at the Citadel''s door slain', NULL, 0, 60, 60, 35, 0, 1, 1.14286, 1, 0, 1, 33555202, 10, 0, '', 0, 1, 1, 1, 130, ''),
(930707, 'Soldier slain at Fordragon Hold', NULL, 0, 60, 60, 35, 0, 1, 1.14286, 1, 0, 1, 33555202, 10, 0, '', 0, 1, 1, 1, 130, ''),
(930708, 'Soldier slain at the Kor''kron Vanguard', NULL, 0, 60, 60, 35, 0, 1, 1.14286, 1, 0, 1, 33555202, 10, 0, '', 0, 1, 1, 1, 130, ''),
-- the Master's wings at the Scourge's posts in Northrend: the Scourge's own (hostile to the living, friendly to a knight - the
-- allegiance forces the Scourge friendly), out of every fight (immune, a civilian)
(930710, 'Bonewing Keeper', 'The Master''s Wings', 0, 60, 60, 974, 1, 1, 1.14286, 1, 1, 1, 768, 6, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_loyal_gryphon'),
-- the vault in Acherus: a banker (the reagent bank module's bankers' menu: the deposit box and the reagent bank)
(930711, 'Vaultkeeper Morrow', 'Banker of Acherus', 930711, 60, 60, 2048, 131073, 1, 1.14286, 1, 1, 1, 768, 6, 0, '', 0, 5, 1, 1, 2, '');

DELETE FROM `creature_template_model` WHERE `CreatureID` BETWEEN 930700 AND 930711;
INSERT INTO `creature_template_model` (`CreatureID`, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, `VerifiedBuild`) VALUES
(930700, 0, 24191, 1, 1, 0),   -- the Lich King's
(930701, 0, 11686, 1, 1, 0), (930702, 0, 11686, 1, 1, 0), (930703, 0, 11686, 1, 1, 0), (930704, 0, 11686, 1, 1, 0),
(930705, 0, 11686, 1, 1, 0), (930706, 0, 11686, 1, 1, 0), (930707, 0, 11686, 1, 1, 0), (930708, 0, 11686, 1, 1, 0),
(930710, 0, 23273, 1, 1, 0),   -- a cultist necrolyte's
(930711, 0, 23274, 1, 1, 0);

-- The knight's Lich King where the throne's Lich King stands (the one the scenes summon is in 256 only); the vault beside
-- the other services. The Bonewing Keepers stand 2.5 yards behind the spot a knight lands on - each spot is a Scourge
-- creature's own spawn point (solid ground, no camp of the living within 110 yards): the Cult's camp above Valiance Keep,
-- Naxxramas's siege lines below Wintergarde, the Scourge's lines before the Wrathgate, the dead's ground north of the
-- Argent Stand, the plaza before Icecrown Citadel's gates (among its watchers, 190 yards from the gate's guard)
DELETE FROM `creature` WHERE `guid` BETWEEN 9300700 AND 9300714;
INSERT INTO `creature` (`guid`, `id1`, `map`, `zoneId`, `areaId`, `spawnMask`, `phaseMask`, `position_x`, `position_y`, `position_z`,
  `orientation`, `spawntimesecs`, `wander_distance`, `MovementType`, `Comment`) VALUES
(9300700, 930700, 609, 4298, 0, 1, 512, 2345.3, -5671.68, 426.114, 0.58, 300, 0, 0, 'NikoCraft: the Lich King''s knight - its Master (knights'' phase)'),
(9300701, 930711, 609, 4298, 0, 1, 512, 2356.5, -5673.5, 426.03, 1.65, 300, 0, 0, 'NikoCraft: the Lich King''s knight - the vault (knights'' phase)'),
(9300710, 930710, 571, 3537, 0, 1, 1, 2505.66, 5449.90, 30.57, 3.52, 300, 0, 0, 'NikoCraft: the Lich King''s knight - wings, Borean Tundra (the Cult''s camp above Valiance Keep)'),
(9300711, 930710, 571, 65, 0, 1, 1, 3536.53, -973.08, 76.06, 0.70, 300, 0, 0, 'NikoCraft: the Lich King''s knight - wings, Dragonblight (the siege lines below Wintergarde)'),
(9300712, 930710, 571, 65, 0, 1, 1, 4841.50, 1507.57, 209.70, 4.30, 300, 0, 0, 'NikoCraft: the Lich King''s knight - wings, Dragonblight (the lines before the Wrathgate)'),
(9300713, 930710, 571, 66, 0, 1, 1, 5750.21, -2415.61, 291.05, 3.78, 300, 0, 0, 'NikoCraft: the Lich King''s knight - wings, Zul''Drak (north of the Argent Stand)'),
(9300714, 930710, 571, 210, 0, 1, 1, 6064.52, 2143.28, 636.14, 3.26, 300, 0, 0, 'NikoCraft: the Lich King''s knight - wings, Icecrown (before the Citadel''s gates)');

-- what they say
DELETE FROM `npc_text` WHERE `ID` BETWEEN 930700 AND 930703;
INSERT INTO `npc_text` (`ID`, `text0_0`, `text0_1`, `BroadcastTextID0`, `lang0`, `Probability0`) VALUES
(930700, 'The Lich King stands before the throne, as still as the ice beneath his feet. His gaze finds you, and the cold finds your bones.$B$B"My knight. Northrend is full of the living, and every one of them is an insult to me. Come - I have work for you."', '', 0, 0, 1),
(930701, 'Bone-winged gryphons shift and rattle behind the handler. Their eyes burn the same cold blue as yours.$B$B"The Master''s wings fly where the Master wills, knight. Where will you go?"', '', 0, 0, 1),
(930702, 'The handler does not look up.$B$B"These wings are for the Master''s knight. Not for you."', '', 0, 0, 1),
(930703, 'The vaultkeeper''s ledger is bound in something that was once alive.$B$B"What the knight keeps, the Scourge keeps. Nothing leaves my vaults unless you take it."', '', 0, 0, 1);

DELETE FROM `gossip_menu` WHERE `MenuID` IN (930700, 930711);
INSERT INTO `gossip_menu` (`MenuID`, `TextID`) VALUES (930700, 930700), (930711, 930703);

-- ---- the quests -------------------------------------------------------------------------------------------------------
-- Rewards: a choice of cloth, leather, mail or plate for the same slot (Wrath dungeon blues of level 80 - NikoCraft brings
-- items above the cap down to it, their stats to the share they gave at their level); weapons and a cloak before the last;
-- the last: Rivendare's Deathcharger (Deathcharger's Reins - Journeyman Riding comes with it for a knight below it), the
-- Tabard of Frost and the title Champion of the Frozen Wastes (CharTitles 129)
DELETE FROM `quest_template` WHERE `ID` BETWEEN 930700 AND 930707;
INSERT INTO `quest_template` (`ID`, `QuestType`, `QuestLevel`, `MinLevel`, `QuestSortID`, `QuestInfoID`, `SuggestedGroupNum`,
  `RewardNextQuest`, `RewardXPDifficulty`, `RewardMoney`, `Flags`, `AllowableRaces`, `RewardItem1`, `RewardAmount1`, `RewardItem2`, `RewardAmount2`,
  `RewardChoiceItemID1`, `RewardChoiceItemQuantity1`, `RewardChoiceItemID2`, `RewardChoiceItemQuantity2`, `RewardChoiceItemID3`,
  `RewardChoiceItemQuantity3`, `RewardChoiceItemID4`, `RewardChoiceItemQuantity4`, `RewardTitle`, `LogTitle`, `LogDescription`,
  `QuestDescription`, `AreaDescription`, `QuestCompletionLog`, `RequiredNpcOrGo1`, `RequiredNpcOrGoCount1`, `RequiredNpcOrGo2`,
  `RequiredNpcOrGoCount2`, `ObjectiveText1`, `ObjectiveText2`) VALUES
(930700, 2, 60, 60, -372, 0, 0, 930701, 5, 50000, 0, 0, 0, 0, 0, 0, 37629, 1, 37666, 1, 37870, 1, 37618, 1, 0,
 'The Keep on the Shore',
 'Slay 15 soldiers of the Valiance Expedition at Valiance Keep in the Borean Tundra, and General Arlos, then return to the Lich King in Acherus.',
 'Look south, knight. Across the sea the living built ships, and in the ships they brought an army to my shore. Stormwind''s banners fly over the Borean Tundra now - a keep of stone and hope. They call it Valiance.$B$BThey came to end me. Let them learn what my knight is.$B$BWingmaster Kral will carry you to the Cult''s camp above the keep. Go down among them. Cut down fifteen of their soldiers, and General Arlos who commands them. Then come back and tell me how the valiant die.',
 '', 'Return to the Lich King in Acherus.', 930701, 15, 25250, 1, 'Valiance Expedition soldier slain', ''),
(930701, 2, 60, 60, -372, 0, 0, 930702, 5, 50000, 0, 0, 0, 0, 0, 0, 37725, 1, 37724, 1, 40490, 1, 37682, 1, 0,
 'The Warsong''s Last Song',
 'Slay 15 of the Warsong Offensive at Warsong Hold in the Borean Tundra, and Overlord Razgor, then return to the Lich King in Acherus.',
 'The orcs came too. Hellscream''s Warsong Offensive has sunk its claws into the tundra up the coast from Valiance Keep, and calls its walls a hold.$B$BThey burned my Scourge on those plains and sang of it. Songs are cheap, $N. Blood is not.$B$BSlay fifteen of the Warsong at their hold, and Overlord Razgor, who keeps it while the young warlord boasts. Let Hellscream count his dead and march north to me in a rage. A raging orc is easily killed.',
 '', 'Return to the Lich King in Acherus.', 930702, 15, 25279, 1, 'Warsong Offensive soldier slain', ''),
(930702, 2, 60, 60, -372, 0, 0, 930703, 5, 50000, 0, 0, 0, 0, 0, 0, 44256, 1, 37678, 1, 37614, 1, 37729, 1, 0,
 'The Harvest of Wintergarde',
 'Slay the defenders of Wintergarde Keep in the Dragonblight until 12 have risen for the Scourge, then return to the Lich King in Acherus.',
 'Wintergarde Keep still holds out against my necropolis in the Dragonblight. Its defenders are brave. Bravery is a waste of good corpses.$B$BGo to my siege lines below the keep. Every defender you cut down, I will raise in your shadow - a ghoul with his face, turned on his brothers before his body is cold.$B$BTwelve, $N. Let Wintergarde see its own dead at the gate.',
 '', 'Return to the Lich King in Acherus.', 930703, 12, 0, 0, 'Wintergarde defender raised', ''),
(930703, 2, 60, 60, -372, 0, 0, 930704, 5, 60000, 0, 0, 0, 0, 0, 0, 37680, 1, 37714, 1, 37628, 1, 37152, 1, 0,
 'Deserters',
 'Slay 8 Knights of the Ebon Blade anywhere in Northrend, then return to the Lich King in Acherus.',
 'At Light''s Hope, Mograine and his knights turned their runeblades on me. They call themselves the Ebon Blade now, and they have followed me to Northrend to hunt the one who made them.$B$BThey keep a watch in Zul''Drak - the Ebon Watch. More of them hide at Death''s Rise in Icecrown, and some stand at my very door, beside the Crusade, before the gates of my Citadel.$B$BYou kept my voice when they threw theirs away. Show them what they gave up. Eight of them, $N. Any eight.',
 '', 'Return to the Lich King in Acherus.', 930704, 8, 0, 0, 'Knight of the Ebon Blade slain', ''),
(930704, 2, 60, 60, -372, 1, 3, 930705, 5, 60000, 0, 0, 0, 0, 0, 0, 37691, 1, 37368, 1, 37679, 1, 37690, 1, 0,
 'The Crusade Falters',
 'Slay 12 of the Argent Crusade in Zul''Drak, and Crusade Commander Korfax at the Argent Stand, then return to the Lich King in Acherus.',
 'Fordring''s Argent Crusade has come north with its prayers and its banners. In Zul''Drak they hold the Argent Stand and Light''s Breach against the trolls - and against me.$B$BBreak them. Twelve crusaders, and Crusade Commander Korfax at the Stand. Without him the Stand is only a camp of frightened men waiting for the dark.$B$BThe gryphons will set you down north of the Stand, on ground my dead already hold.',
 '', 'Return to the Lich King in Acherus.', 930705, 12, 28175, 1, 'Argent crusader slain in Zul''Drak', ''),
(930705, 2, 60, 60, -372, 1, 3, 930706, 5, 70000, 0, 0, 0, 0, 0, 0, 37684, 1, 37636, 1, 37592, 1, 37633, 1, 0,
 'At the Citadel''s Door',
 'Slay 6 of the guard before the gates of Icecrown Citadel, then return to the Lich King in Acherus.',
 'They have come to my doorstep, $N. The Crusade and the Ebon Blade, shoulder to shoulder, standing guard before the gates of Icecrown Citadel as though it were theirs to keep.$B$BI could crush them with a thought. I would rather watch my knight do it.$B$BKral will set you down on the plaza before the gates, among my watchers. Slay six of the guard at the door.',
 '', 'Return to the Lich King in Acherus.', 930706, 6, 0, 0, 'Guard at the Citadel''s door slain', ''),
(930706, 2, 60, 60, -372, 1, 3, 930707, 5, 80000, 0, 0, 0, 0, 0, 0, 37721, 1, 37108, 1, 37235, 1, 37728, 1, 0,
 'Before the Wrathgate',
 'Slay 8 soldiers at Fordragon Hold and 8 at the Kor''kron Vanguard in the Dragonblight, then return to the Lich King in Acherus.',
 'At Angrathar in the Dragonblight stands the Wrathgate, the door to Icecrown itself. The Alliance gathers at Fordragon Hold and the Horde at the Kor''kron Vanguard, each of them hungry to be the first through.$B$BNeither will be. Thin their ranks before they march: eight of Fordragon''s soldiers and eight of the Kor''kron.$B$BMy gryphons know the way to my lines before the gate.',
 '', 'Return to the Lich King in Acherus.', 930707, 8, 930708, 8, 'Soldier slain at Fordragon Hold', 'Soldier slain at the Kor''kron Vanguard'),
(930707, 2, 60, 60, -372, 1, 5, 0, 5, 250000, 0, 0, 13335, 1, 23709, 1, 0, 0, 0, 0, 0, 0, 0, 0, 129,
 'The Lich King''s Champion',
 'Slay Highlord Bolvar Fordragon at Fordragon Hold and Saurfang the Younger at the Kor''kron Vanguard, then return to the Lich King in Acherus.',
 'Highlord Bolvar Fordragon leads the Alliance to my gate. Saurfang the Younger leads the Horde. They are the best the living have, $N - brave, beloved, certain that they will be the ones to end me.$B$BKill them. Both of them, before the Wrathgate opens.$B$BDo this, and you will be more than my knight. You will be my champion, and every living thing in Northrend will learn your name in fear.',
 '', 'Return to the Lich King in Acherus.', 27872, 1, 25257, 1, '', '');

-- Death Knights only, one after the other - the first after the pledge
DELETE FROM `quest_template_addon` WHERE `ID` BETWEEN 930700 AND 930707;
INSERT INTO `quest_template_addon` (`ID`, `AllowableClasses`, `PrevQuestID`) VALUES
(930700, 32, 930018), (930701, 32, 930700), (930702, 32, 930701), (930703, 32, 930702), (930704, 32, 930703), (930705, 32, 930704),
(930706, 32, 930705), (930707, 32, 930706);

DELETE FROM `creature_queststarter` WHERE `quest` BETWEEN 930700 AND 930707;
INSERT INTO `creature_queststarter` (`id`, `quest`) VALUES
(930700, 930700), (930700, 930701), (930700, 930702), (930700, 930703), (930700, 930704), (930700, 930705), (930700, 930706), (930700, 930707);
DELETE FROM `creature_questender` WHERE `quest` BETWEEN 930700 AND 930707;
INSERT INTO `creature_questender` (`id`, `quest`) VALUES
(930700, 930700), (930700, 930701), (930700, 930702), (930700, 930703), (930700, 930704), (930700, 930705), (930700, 930706), (930700, 930707);

DELETE FROM `quest_request_items` WHERE `ID` BETWEEN 930700 AND 930707;
INSERT INTO `quest_request_items` (`ID`, `EmoteOnComplete`, `EmoteOnIncomplete`, `CompletionText`) VALUES
(930700, 0, 0, 'Their bells still ring at Valiance, $N. I can hear them from here.'),
(930701, 0, 0, 'Is the Warsong still singing, knight?'),
(930702, 0, 0, 'How many of Wintergarde''s sons walk for me, knight?'),
(930703, 0, 0, 'The traitors, knight. How many?'),
(930704, 0, 0, 'Does the Crusade still pray in Zul''Drak?'),
(930705, 0, 0, 'Is my door clear, knight?'),
(930706, 0, 0, 'The armies at my gate, knight. Are they smaller?'),
(930707, 0, 0, 'The Highlord and Saurfang''s son. Are they dead, knight?');

DELETE FROM `quest_offer_reward` WHERE `ID` BETWEEN 930700 AND 930707;
INSERT INTO `quest_offer_reward` (`ID`, `RewardText`) VALUES
(930700, 'The bells have stopped. Good.$B$BThey will send more ships. Let them come - every soldier they land is one more I will raise.'),
(930701, 'Hellscream will rage, and raging, he will march north to my gate. That is all I want from him.'),
(930702, 'Twelve of them walk for me now. Their mothers will know their faces at the walls.$B$BThat is the gift of the Scourge, $N: no soldier of mine is ever truly lost.'),
(930703, 'Eight. At the end they felt my cold again - I made sure of it.$B$BThe others will hear of you. Let them lie awake.'),
(930704, 'Korfax is dead, and the Crusade will mourn him. Grief makes men slow, $N. Slow men die.'),
(930705, 'My door is clear. Fordring will send more to stand there - and I will send you to meet them.'),
(930706, 'Their camps are quieter tonight. And still Fordragon and Saurfang''s son plan their glorious charge.$B$BThey will not live to make it.'),
(930707, 'The Highlord is dead. Saurfang''s son is dead. Their armies will march on the Wrathgate without them, and they will break against it.$B$BKneel, $N. Rise as my champion - Champion of the Frozen Wastes. Take the Baron''s own deathcharger from my stables, and wear my frost upon your chest. All of Northrend is yours to walk now, and all of it will tremble when you do.');
