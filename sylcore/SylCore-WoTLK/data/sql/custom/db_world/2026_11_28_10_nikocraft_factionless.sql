-- NikoCraft: factionless, the real one (2026-11-28, docs/FACTIONLESS.md; src/server/game/AI/NpcBots/nikocraft_factionless.cpp,
-- src/server/scripts/Custom/nikocraft_factionless_script.cpp). Ids 930500-930599, creature guids 9300500-9300599.
--  1) the "no faction" a factionless character wears: Faction 1161 (no reputation) and its template 2240 - ours PLAYER,
--     friends none, enemies MONSTER (the client patch carries the same rows: tools/client-patch/build.py)
--  2) the languages across sides for Death Knights too (the stock rules leave them out): Common for the Horde races,
--     Orcish for the Alliance races (a side chosen against your race learns its tongue)
--  3) the envoys of the neutral peoples on a Booty Bay dock, their intro quests, and the harbormaster (one free passage)

-- 1) the no faction
DELETE FROM `faction_dbc` WHERE `ID` = 1161;
INSERT INTO `faction_dbc` (`ID`, `ReputationIndex`, `Name_Lang_enUS`, `Name_Lang_enGB`, `Name_Lang_koKR`, `Name_Lang_frFR`, `Name_Lang_deDE`, `Name_Lang_enCN`, `Name_Lang_zhCN`, `Name_Lang_enTW`, `Name_Lang_zhTW`, `Name_Lang_esES`, `Name_Lang_esMX`, `Name_Lang_ruRU`, `Name_Lang_ptPT`, `Name_Lang_ptBR`, `Name_Lang_itIT`, `Name_Lang_Unk`, `Name_Lang_Mask`) VALUES
(1161, -1, 'Factionless', '', '', '', '', '', '', '', '', '', '', '', '', '', '', '', 16712190);
DELETE FROM `factiontemplate_dbc` WHERE `ID` = 2240;
INSERT INTO `factiontemplate_dbc` (`ID`, `Faction`, `Flags`, `FactionGroup`, `FriendGroup`, `EnemyGroup`, `Enemies_1`, `Enemies_2`,
  `Enemies_3`, `Enemies_4`, `Friend_1`, `Friend_2`, `Friend_3`, `Friend_4`) VALUES
(2240, 1161, 72, 1, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0);

-- 2) the languages across sides, Death Knights too (rows 41 / 49 of the stock table cover every other class)
DELETE FROM `skillraceclassinfo_dbc` WHERE `ID` IN (972, 973);
INSERT INTO `skillraceclassinfo_dbc` (`ID`, `SkillID`, `RaceMask`, `ClassMask`, `Flags`, `MinLevel`, `SkillTierID`, `SkillCostIndex`) VALUES
(972, 98, 674, 32, 160, 0, 21, 0),     -- Language: Common - orcs, tauren, trolls, blood elves (the Undead have 971)
(973, 109, 1101, 32, 160, 0, 21, 0);   -- Language: Orcish - the Alliance races

-- 3) the envoys (930500-930520, in the order of the peoples in nikocraft_factionless.cpp) and the harbormaster (930530):
-- friendly to everyone (35), not to be attacked; the envoys a model of their people
DELETE FROM `creature_template` WHERE `entry` BETWEEN 930500 AND 930530;
INSERT INTO `creature_template` (`entry`, `name`, `subname`, `gossip_menu_id`, `minlevel`, `maxlevel`, `faction`, `npcflag`,
  `speed_walk`, `speed_run`, `scale`, `rank`, `unit_class`, `unit_flags`, `type`, `type_flags`, `AIName`, `MovementType`,
  `HealthModifier`, `ManaModifier`, `RegenHealth`, `flags_extra`, `ScriptName`) VALUES
(930500, 'Fizzik Brasscog', 'Envoy of the Steamwheedle Cartel', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930501, 'Talandria Moonbrook', 'Envoy of the Cenarion Circle', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930502, 'Grakk Deepfur', 'Envoy of Timbermaw Hold', 0, 70, 70, 35, 3, 1, 1.14286, 0.8, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930503, 'Dorgran Emberhand', 'Envoy of the Thorium Brotherhood', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930504, 'Sully Brine', 'Envoy of the Bloodsail Buccaneers', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930505, 'Brother Aldric Vane', 'Envoy of the Argent Dawn', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930506, 'Rak''tasi', 'Envoy of the Zandalar Tribe', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930507, 'Shade Corvin', 'Envoy of Ravenholdt', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930508, 'Rhiannon Darkmoon', 'Envoy of the Darkmoon Faire', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930509, 'Lorekeeper Ithiriel', 'Envoy of the Shen''dralar', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930510, 'Nexus-Envoy Khaz''mir', 'Envoy of the Consortium', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930511, 'Murrt', 'Envoy of Sporeggar', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930512, 'Mog''rok', 'Envoy of Ogri''la', 0, 70, 70, 35, 3, 1, 1.14286, 0.7, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930513, 'Vindicator Aamon', 'Envoy of the Sha''tar', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930514, 'Haggler Rasheen', 'Envoy of Lower City', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930515, 'Elder Nuqaaq', 'Envoy of the Kalu''ak', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930516, 'Soo-tak', 'Envoy of the Oracles', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930517, 'Grrkah', 'Envoy of the Frenzyheart Tribe', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930518, 'Sarastrasza', 'Envoy of the Wyrmrest Accord', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930519, 'Hjorund', 'Envoy of the Sons of Hodir', 0, 70, 70, 35, 3, 1, 1.14286, 0.3, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930520, 'Magister Elandra Voss', 'Envoy of the Kirin Tor', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_origin_envoy'),
(930530, 'Harbormaster Kozzle', 'Booty Bay Harbor', 0, 70, 70, 35, 3, 1, 1.14286, 1, 0, 1, 768, 7, 0, '', 0, 5, 1, 1, 2, 'npc_nikocraft_harbormaster');

DELETE FROM `creature_template_model` WHERE `CreatureID` BETWEEN 930500 AND 930530;
INSERT INTO `creature_template_model` (`CreatureID`, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, `VerifiedBuild`) VALUES
(930500, 0, 7185, 1, 1, 0),
(930501, 0, 13149, 1, 1, 0),
(930502, 0, 11363, 1, 1, 0),
(930503, 0, 14655, 1, 1, 0),
(930504, 0, 7208, 1, 1, 0),
(930505, 0, 10211, 1, 1, 0),
(930506, 0, 14993, 1, 1, 0),
(930507, 0, 6573, 1, 1, 0),
(930508, 0, 14879, 1, 1, 0),
(930509, 0, 14407, 1, 1, 0),
(930510, 0, 17647, 1, 1, 0),
(930511, 0, 17626, 1, 1, 0),
(930512, 0, 21404, 1, 1, 0),
(930513, 0, 20290, 1, 1, 0),
(930514, 0, 20388, 1, 1, 0),
(930515, 0, 28218, 1, 1, 0),
(930516, 0, 23319, 1, 1, 0),
(930517, 0, 25376, 1, 1, 0),
(930518, 0, 23845, 1, 1, 0),
(930519, 0, 26778, 1, 1, 0),
(930520, 0, 27886, 1, 1, 0),
(930530, 0, 7212, 1, 1, 0);

-- on the east dock by Wharfmaster Lozgil (Stranglethorn 33, Booty Bay 35) - the spots were not seen in the client: move
-- one with .npc move if it stands in the water
DELETE FROM `creature` WHERE `guid` BETWEEN 9300500 AND 9300530;
INSERT INTO `creature` (`guid`, `id1`, `map`, `zoneId`, `areaId`, `spawnMask`, `phaseMask`, `position_x`, `position_y`, `position_z`,
  `orientation`, `spawntimesecs`, `wander_distance`, `MovementType`, `Comment`) VALUES
(9300500, 930500, 0, 33, 35, 1, 1, -14319.7, 477.3, 8.8, 6.09, 300, 0, 0, 'NikoCraft factionless: envoy of the Steamwheedle Cartel'),
(9300501, 930501, 0, 33, 35, 1, 1, -14318.9, 481.5, 8.8, 6.09, 300, 0, 0, 'NikoCraft factionless: envoy of the Cenarion Circle'),
(9300502, 930502, 0, 33, 35, 1, 1, -14318.1, 485.6, 8.8, 6.09, 300, 0, 0, 'NikoCraft factionless: envoy of Timbermaw Hold'),
(9300503, 930503, 0, 33, 35, 1, 1, -14317.3, 489.8, 8.8, 6.09, 300, 0, 0, 'NikoCraft factionless: envoy of the Thorium Brotherhood'),
(9300504, 930504, 0, 33, 35, 1, 1, -14316.4, 493.9, 8.8, 6.09, 300, 0, 0, 'NikoCraft factionless: envoy of the Bloodsail Buccaneers'),
(9300505, 930505, 0, 33, 35, 1, 1, -14315.6, 498.1, 8.8, 6.09, 300, 0, 0, 'NikoCraft factionless: envoy of the Argent Dawn'),
(9300506, 930506, 0, 33, 35, 1, 1, -14314.8, 502.2, 8.8, 6.09, 300, 0, 0, 'NikoCraft factionless: envoy of the Zandalar Tribe'),
(9300507, 930507, 0, 33, 35, 1, 1, -14314.0, 506.4, 8.8, 6.09, 300, 0, 0, 'NikoCraft factionless: envoy of Ravenholdt'),
(9300508, 930508, 0, 33, 35, 1, 1, -14312.3, 510.0, 8.8, 5.46, 300, 0, 0, 'NikoCraft factionless: envoy of the Darkmoon Faire'),
(9300509, 930509, 0, 33, 35, 1, 1, -14309.2, 512.9, 9.0, 5.46, 300, 0, 0, 'NikoCraft factionless: envoy of the Shen''dralar'),
(9300510, 930510, 0, 33, 35, 1, 1, -14306.0, 515.8, 9.0, 5.46, 300, 0, 0, 'NikoCraft factionless: envoy of the Consortium'),
(9300511, 930511, 0, 33, 35, 1, 1, -14304.5, 518.0, 9.0, 5.46, 300, 0, 0, 'NikoCraft factionless: envoy of Sporeggar'),
(9300512, 930512, 0, 33, 35, 1, 1, -14301.3, 522.3, 9.0, 6.11, 300, 0, 0, 'NikoCraft factionless: envoy of Ogri''la'),
(9300513, 930513, 0, 33, 35, 1, 1, -14300.5, 526.5, 9.0, 6.11, 300, 0, 0, 'NikoCraft factionless: envoy of the Sha''tar'),
(9300514, 930514, 0, 33, 35, 1, 1, -14299.8, 530.6, 9.0, 6.11, 300, 0, 0, 'NikoCraft factionless: envoy of Lower City'),
(9300515, 930515, 0, 33, 35, 1, 1, -14299.0, 534.8, 9.0, 6.11, 300, 0, 0, 'NikoCraft factionless: envoy of the Kalu''ak'),
(9300516, 930516, 0, 33, 35, 1, 1, -14296.6, 537.5, 9.0, 6.11, 300, 0, 0, 'NikoCraft factionless: envoy of the Oracles'),
(9300517, 930517, 0, 33, 35, 1, 1, -14296.5, 542.8, 9.0, 5.79, 300, 0, 0, 'NikoCraft factionless: envoy of the Frenzyheart Tribe'),
(9300518, 930518, 0, 33, 35, 1, 1, -14294.5, 546.5, 9.0, 5.79, 300, 0, 0, 'NikoCraft factionless: envoy of the Wyrmrest Accord'),
(9300519, 930519, 0, 33, 35, 1, 1, -14292.5, 550.2, 9.0, 5.79, 300, 0, 0, 'NikoCraft factionless: envoy of the Sons of Hodir'),
(9300520, 930520, 0, 33, 35, 1, 1, -14290.5, 554.0, 9.0, 5.79, 300, 0, 0, 'NikoCraft factionless: envoy of the Kirin Tor'),
(9300530, 930530, 0, 33, 35, 1, 1, -14293.5, 530.0, 9.0, 3.10, 300, 0, 0, 'NikoCraft factionless: Booty Bay''s harbormaster');

-- what they say (the scripts send these)
DELETE FROM `npc_text` WHERE `ID` BETWEEN 930500 AND 930533;
INSERT INTO `npc_text` (`ID`, `text0_0`, `text0_1`, `BroadcastTextID0`, `lang0`, `Probability0`) VALUES
(930500, 'A goblin in a good coat counts coins without looking at them.$B$B"Cartel blood, I can smell it on you. Gold and salt. Welcome home, partner."', '', 0, 0, 1),
(930501, 'A druid in leaf-green robes stands apart from the dockside noise, listening to the sea.$B$B"The Circle sent me to meet you, child of Moonglade."', '', 0, 0, 1),
(930502, 'A furbolg sits on a crate, huge and patient, sniffing at the salt air.$B$B"Hrm. One of the Timbermaw, so far from the trees."', '', 0, 0, 1),
(930503, 'A soot-blackened dwarf scowls at the sea as if it owed him money.$B$B"Brotherhood blood. Good. Too much water around here."', '', 0, 0, 1),
(930504, 'A one-eyed pirate leans on a piling as though he owns the dock - and the bruisers are pointedly not looking at him.$B$B"Easy. I''m here under the parley flag. You, though - you''re one of ours."', '', 0, 0, 1),
(930505, 'A paladin in silver and white stands watch even here, hand resting on a sword he plainly hopes not to draw.$B$B"The Light keep you, friend of the Dawn."', '', 0, 0, 1),
(930506, 'A tall troll in feathered robes regards the dock with tired, ancient eyes.$B$B"Zandalar blood, mon. De eldest tribe welcome you."', '', 0, 0, 1),
(930507, 'You hadn''t noticed the hooded figure until it spoke.$B$B"Quietly, now. The Manor sends its regards."', '', 0, 0, 1),
(930508, 'A gnome in a gaudy coat performs a card trick for nobody in particular, then winks at you.$B$B"A carny! I knew it the moment you stepped off the boat."', '', 0, 0, 1),
(930509, 'A highborne elf stands very still, robes untouched by the sea wind, watching the goblins with faint distaste.$B$B"So. One more of us remains outside the walls."', '', 0, 0, 1),
(930510, 'A wrapped figure hovers in a glow of violet light, rings flashing as it gestures.$B$B"Ah! A member of the Consortium. The Nexus-Prince sends greetings, and a ledger."', '', 0, 0, 1),
(930511, 'A small mushroom-like creature bobs up and down on the planks, plainly delighted.$B$B"Friend! Friend from Sporeggar! Murrt is happy happy."', '', 0, 0, 1),
(930512, 'An ogre in surprisingly clean robes sits very carefully on a crate that is not quite big enough.$B$B"You is from Ogri''la. Mog''rok can tell. You thinks good."', '', 0, 0, 1),
(930513, 'A draenei vindicator in shining plate stands at rest, a calm light about him.$B$B"The Naaru sense you, friend. Welcome."', '', 0, 0, 1),
(930514, 'A wiry figure in patched robes eyes your purse, then grins.$B$B"Relax. I don''t rob our own. Lower City sends its love."', '', 0, 0, 1),
(930515, 'A tuskarr elder sits wrapped in furs, unbothered by the tropical heat.$B$B"Too warm here. But a Kalu''ak face is a good sight anywhere."', '', 0, 0, 1),
(930516, 'A small gorloc clutches a shiny pebble and burbles happily at you.$B$B"Mrrgl! You Oracle friend! Soo-tak knew!"', '', 0, 0, 1),
(930517, 'A wolvar paces back and forth, sniffing everyone who passes.$B$B"You smell like Frenzyheart. Good. Strong."', '', 0, 0, 1),
(930518, 'A tall woman with red-gold eyes watches the sky more than the sea.$B$B"The Accord greets you. The dragonflights remember those who serve the world."', '', 0, 0, 1),
(930519, 'A frost giant, shrunk by some charm to merely enormous, stands very carefully on the creaking dock.$B$B"Small kin of Hodir. We see you."', '', 0, 0, 1),
(930520, 'A mage in violet robes taps a foot impatiently, a small arcane light circling her hand.$B$B"There you are. Dalaran keeps track of its own, you know."', '', 0, 0, 1),
(930529, 'The envoy nods politely, but plainly is waiting for someone else.$B$B"Safe travels, stranger. My people have their own to look after."', '', 0, 0, 1),
(930530, 'A goblin with a ledger the size of a door looks you over.$B$B"Fresh off the boat, no flag, no friends? I know the type. Somebody''s paid your fare - one passage, anywhere my ships go. Or stay in the Bay. Nobody asks questions here."', '', 0, 0, 1),
(930531, '"Your free ride''s used up, pal. The Maiden''s Fancy runs to Ratchet, the zeppelins and gryphons go the rest of the way - or walk. The Bay''s still here whenever you need it."', '', 0, 0, 1),
(930532, '"You''ve got a flag and a capital, friend - your own ships to take. Me, I carry the ones nobody claims."', '', 0, 0, 1),
(930533, 'He runs a grubby finger down the ledger.$B$B"Pick one. You get one free trip, so pick well."', '', 0, 0, 1);

-- the intro quests: one per envoy, for its own people (Friendly with them: a factionless character of that people; the
-- envoy only offers it to one), to the harbormaster - their tabard where they have one
DELETE FROM `quest_template` WHERE `ID` BETWEEN 930500 AND 930520;
INSERT INTO `quest_template` (`ID`, `QuestType`, `QuestLevel`, `MinLevel`, `QuestSortID`, `QuestInfoID`, `SuggestedGroupNum`,
  `RewardNextQuest`, `RewardXPDifficulty`, `RewardMoney`, `Flags`, `AllowableRaces`, `RewardItem1`, `RewardAmount1`, `LogTitle`,
  `LogDescription`, `QuestDescription`, `AreaDescription`, `QuestCompletionLog`, `RequiredNpcOrGo1`, `RequiredNpcOrGoCount1`,
  `RequiredItemId1`, `RequiredItemCount1`, `ObjectiveText1`) VALUES
(930500, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'Word from the Cartel', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'Booty Bay, Gadgetzan, Ratchet, Everlook - the Cartel''s towns, and yours. You were born to the trade, $N, and the trade never asks which banner a buyer flies.$B$BFirst things first: the harbormaster down the dock owes the Cartel a favor or six. Tell him you''re ours and he''ll put you on any ship you like. Free. Don''t get used to it.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930501, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'The Circle Remembers', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'You come from the Circle, $N - from Nighthaven, where the moon is kind and no banner of Alliance or Horde means anything at all. Keeper Remulos keeps no armies. Only the balance.$B$BWhen you are ready, Nighthaven will take you in, and its hearth will be yours. For now, the harbormaster of this noisy town has a ship for you. Go to him.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930502, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'Far from the Hold', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'The Hold remembers its own, $N, even ones who wander. The other tribes went wild with the fel - not us. We kept our minds and our tunnels, and we keep strangers out.$B$BYou are no stranger. Go to the goblin who rules the boats here. He will take you anywhere - even home, to the tunnels between Felwood and Winterspring.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930503, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'Forged in Shadowforge', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'The Dark Irons spat us out, $N, and Ironforge never took us in. So we took Thorium Point instead, and we answer to no king. The Brotherhood builds, and the Brotherhood remembers its own.$B$BThe harbormaster here owes us for a shipment of anchors. Tell him who sent you and he''ll put you on a ship - Searing Gorge, if you''ve any sense.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930504, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'Under the Black Sail', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'The Bloodsail fly no kingdom''s colors, $N. Fleet Master Firallon answers to the sea and the gold in it. These goblins hate us, true - but they''re neutral today, and neutral is a fine thing to be.$B$BOur flagship anchors off the coast south of here. The harbormaster will take you there, or anywhere else - he doesn''t want trouble from us.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930505, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 22999, 1, 'The Dawn Takes No Sides', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'The Scourge do not care whose banner you fly, $N, and neither does the Argent Dawn. We stand against the dead - Alliance, Horde, it matters not. Light''s Hope Chapel is our home in the Plaguelands, and you are welcome there always.$B$BThe harbormaster can carry you there, or to any shore. Wear our colors with pride.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930506, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'The Eldest Tribe', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'Before Amani, before Gurubashi, dere was Zandalar, $N. We be priests and keepers, not soldiers of anybody''s war. Now Hakkar stirs in Zul''Gurub, and we watch from Yojamba Isle, not far from here.$B$BDe goblin wit'' de boats will carry you. Go see him.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930507, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'Whispers from the Manor', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'Ravenholdt keeps no flag and no friends, $N - only contracts, and its own. Lord Jorach''s manor sits hidden in the hills above Hillsbrad, where nobody from Stormwind or Orgrimmar finds it unless we wish it.$B$BThe harbormaster has been... persuaded. He will take you wherever you like, once, and he will not remember doing so.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930508, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'A Ticket Home', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'The Faire goes everywhere and belongs nowhere, $N - Elwynn, Mulgore, Terokkar, wherever the crowds and the coin are. Silas Darkmoon takes in anyone with a talent and a taste for the road, and you''re family.$B$BThe faire grounds by Goldshire will feel like home. The harbormaster has your ticket - a free one!', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930509, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'The Last of Eldre''Thalas', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'The Shen''dralar kept Eldre''Thalas while the world forgot it, $N. Now the city is Dire Maul, and it is overrun - but the lorekeepers endure in its northern halls, and they remember every name.$B$BThe goblin harbormaster will take you to Feralas, or wherever you please. Speak to him.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930510, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 31776, 1, 'A Profitable Arrival', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'The Consortium trades across worlds, $N. We do not care for the petty quarrels of this one - only for what can be bought, sold and salvaged. The Stormspire in Netherstorm is our home in the shattered land.$B$BThe goblin harbormaster is a business partner. Your passage is already paid for. Once.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930511, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 31775, 1, 'The Sporelings'' Friend', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'Sporeggar is little, $N, and the marsh is big, and the nagas are mean. But sporelings remember friends! You come from Sporeggar, so you are friend forever.$B$BThe green man with the boats goes everywhere. Murrt asked very nicely. He will take you - even to Zangarmarsh!', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930512, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'The Ogres Who Think', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'The crystals made us smart, $N. Now we live on top of the mountains in Blade''s Edge, and we make friends with the sky people and not the demons. Ogri''la takes in anybody who thinks good.$B$BThe little goblin has boats. He goes everywhere. Go talk to him - he says one is free!', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930513, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'In the Light of A''dal', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'The Sha''tar are beings of the Light, $N, and they gather those who stand against the Legion - whoever they are, wherever they come from. Shattrath is our city, and its Terrace of Light is yours.$B$BThe harbormaster can send you to Outland, or wherever you are needed first.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930514, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 31778, 1, 'Lower City Streets', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'Lower City is everyone nobody else wanted, $N - refugees, exiles, broken-tusked orcs and arakkoa with no flock. In the shadow of Shattrath we look after each other, and we owe no king a thing.$B$BThe harbormaster here owes me one. Go on - he''ll send you anywhere.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930515, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'The Tuskarr Welcome You', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'The Kalu''ak fish the cold seas of Northrend, $N, and we take no part in the wars of the south. Kamagua, in the Howling Fjord, is a good place - good fish, good stories, good people.$B$BThe goblin will take you there when you are strong enough. Or anywhere. He owes the Kalu''ak for many fish.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930516, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'Shiny Friend', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'The Oracles keep the Makers'' shiny things, $N, high in Rainspeaker Canopy in Sholazar Basin. Big wolvar are mean. But Oracles are friends with you!$B$BGreen boat man goes everywhere. Soo-tak gave him shiny pebble. He take you!', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930517, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'Frenzyheart Pride', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'Frenzyheart is strong, $N. We fight the gorlocs, we fight the cold, we fight anyone. But we do not fight for kings far away. Frenzyheart Hill in Sholazar is home.$B$BThe goblin with the boats is scared of Grrkah. He will take you. Go.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930518, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 43156, 1, 'Children of the Aspects', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'The Wyrmrest Accord binds the dragonflights in one cause, $N: the world''s survival. Alliance and Horde are brief things to a dragon. Wyrmrest Temple in Dragonblight is the Accord''s heart.$B$BWhen your strength allows, go there. Until then, the harbormaster will carry you where you need to go.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930519, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 0, 0, 'Hodir''s Kin', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'The Sons of Hodir keep the cold peaks of Northrend, $N, and serve the memory of the Titan''s guardian. We trust few. You are one of the few. Dun Niffelem in the Storm Peaks is our hall.$B$BThe goblin is afraid of me. Good. He will carry you.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, ''),
(930520, 2, -1, 1, 33, 0, 0, 0, 1, 500, 0, 0, 43157, 1, 'The Violet Citadel Calls', 'Speak with Harbormaster Kozzle on the dock in Booty Bay.', 'The Kirin Tor answer to no throne, $N - not Stormwind''s, not Orgrimmar''s. Dalaran floats above Northrend now, and its doors are open to those who serve the arcane and the world.$B$BThe harbormaster has instructions. One passage, anywhere you like. Use it wisely.', '', 'Speak with Harbormaster Kozzle in Booty Bay.', 0, 0, 0, 0, '');
DELETE FROM `quest_template_addon` WHERE `ID` BETWEEN 930500 AND 930520;
INSERT INTO `quest_template_addon` (`ID`, `RequiredMinRepFaction`, `RequiredMinRepValue`) VALUES
(930500, 169, 3000),
(930501, 609, 3000),
(930502, 576, 3000),
(930503, 59, 3000),
(930504, 87, 3000),
(930505, 529, 3000),
(930506, 270, 3000),
(930507, 349, 3000),
(930508, 909, 3000),
(930509, 809, 3000),
(930510, 933, 3000),
(930511, 970, 3000),
(930512, 1038, 3000),
(930513, 935, 3000),
(930514, 1011, 3000),
(930515, 1073, 3000),
(930516, 1105, 3000),
(930517, 1104, 3000),
(930518, 1091, 3000),
(930519, 1119, 3000),
(930520, 1090, 3000);
DELETE FROM `creature_queststarter` WHERE `quest` BETWEEN 930500 AND 930520;
INSERT INTO `creature_queststarter` (`id`, `quest`) VALUES
(930500, 930500),
(930501, 930501),
(930502, 930502),
(930503, 930503),
(930504, 930504),
(930505, 930505),
(930506, 930506),
(930507, 930507),
(930508, 930508),
(930509, 930509),
(930510, 930510),
(930511, 930511),
(930512, 930512),
(930513, 930513),
(930514, 930514),
(930515, 930515),
(930516, 930516),
(930517, 930517),
(930518, 930518),
(930519, 930519),
(930520, 930520);
DELETE FROM `creature_questender` WHERE `quest` BETWEEN 930500 AND 930520;
INSERT INTO `creature_questender` (`id`, `quest`) VALUES
(930530, 930500),
(930530, 930501),
(930530, 930502),
(930530, 930503),
(930530, 930504),
(930530, 930505),
(930530, 930506),
(930530, 930507),
(930530, 930508),
(930530, 930509),
(930530, 930510),
(930530, 930511),
(930530, 930512),
(930530, 930513),
(930530, 930514),
(930530, 930515),
(930530, 930516),
(930530, 930517),
(930530, 930518),
(930530, 930519),
(930530, 930520);
DELETE FROM `quest_offer_reward` WHERE `ID` BETWEEN 930500 AND 930520;
INSERT INTO `quest_offer_reward` (`ID`, `RewardText`) VALUES
(930500, 'Cartel, eh? Then your passage is on the house, and your hearth is right here in the Bay. Where to?'),
(930501, 'The druids'' friend? My ships sail where you like, and the first one is paid for. Moonglade, maybe?'),
(930502, 'A furbolg''s friend. I won''t ask. One free passage, then: where?'),
(930503, 'The Brotherhood''s anchors still hold my ships. Fine, fine - one free passage. Where?'),
(930504, 'Bloodsail. Of course. I don''t want trouble - one free passage, and we''re square. Where?'),
(930505, 'The Dawn''s people pay their debts, so I''ll carry you for free - once. Where to?'),
(930506, 'A Zandalari? You lot are always welcome on my docks. One free passage - where?'),
(930507, 'I don''t know you. I never saw you. Where do you want to go? Once. Free.'),
(930508, 'Faire folk! Always good for business. Your ticket''s paid - once. Where?'),
(930509, 'Old blood, fine manners. One free passage, my lord - or lady. Where?'),
(930510, 'An ethereal''s partner. I''ve been paid in advance, believe it or not. Where?'),
(930511, 'The little mushroom asked so nicely I couldn''t say no. One free passage. Where?'),
(930512, 'A friend of the smart ogres. Don''t tell the others. One free passage - where?'),
(930513, 'Friend of the Naaru, eh? Then the Light can pay my fare. Once. Where?'),
(930514, 'Rasheen''s friend, and Rasheen''s debt. One free passage, then. Where?'),
(930515, 'The tuskarr? Fine fishermen. One free passage - where?'),
(930516, 'He gave me a pebble. A pebble! Fine. One free passage. Where?'),
(930517, 'The dog-man growled at me until I agreed. One free passage, all right? Where?'),
(930518, 'The dragons'' friend. I''d rather not get on their bad side. One free passage - where?'),
(930519, 'I''m not arguing with a giant. One free passage. Where?'),
(930520, 'The Kirin Tor paid in advance - in gold, thankfully, not sheep. One free passage. Where?');

