-- NikoCraft: the 40-player Naxxramas (docs/NAXX40.md) - the instance: map 533's 10-player heroic difficulty for 40
-- players, the way in at level 60, its encounters, which creatures and objects spawn in it, its area triggers and its
-- spells. Ported from mod-individual-progression's naxx40.sql and naxx40_spells.sql (Sogladev's Naxx 40 data; MIT,
-- copyright (c) 2021 AzerothCore; https://github.com/ZhengPeiRu21/mod-individual-progression).
-- NikoCraft's changes: the Wrath Naxxramas keeps its entrance and exits (area trigger scripts decide by difficulty -
-- scripts/Custom/nikocraft_naxx40/nikocraft_naxx40_entrance.cpp); the vanilla spell scripts are bound beside the Wrath
-- ones (upstream deleted those bindings first); no Dungeon Finder entry; no level cap on the way in.

-- the 10-player heroic difficulty of Naxxramas: 40 players, a weekly lockout (the client's MapDifficulty.dbc has no such
-- row - the client patch adds it, tools/client-patch/build.py; the server reads this one)
DELETE FROM `mapdifficulty_dbc` WHERE `ID` = 754;
INSERT INTO `mapdifficulty_dbc` (`ID`, `MapID`, `Difficulty`, `Message_Lang_enUS`, `Message_Lang_Mask`, `RaidDuration`, `MaxPlayers`, `Difficultystring`) VALUES
(754, 533, 2, 'You must be level 60 and in a raid group to enter.', 16712190, 604800, 40, 'RAID_DIFFICULTY_40PLAYER');

-- level 60 (NikoCraft.Levels caps level requirements anyway; Instance.IgnoreLevel skips it)
DELETE FROM `dungeon_access_template` WHERE `id` = 122;
INSERT INTO `dungeon_access_template` (`id`, `map_id`, `difficulty`, `min_level`, `max_level`, `min_avg_item_level`, `comment`) VALUES
(122, 533, 2, 60, 0, 0, 'Naxxramas - 40man (NikoCraft Naxx40)');

-- the encounters (boss kill credit for the 10-player heroic difficulty)
DELETE FROM `dungeonencounter_dbc` WHERE `ID` BETWEEN 1001 AND 1015;
INSERT INTO `dungeonencounter_dbc` (`ID`, `MapID`, `Difficulty`, `OrderIndex`, `Bit`, `Name_Lang_enUS`, `Name_Lang_Mask`, `SpellIconID`) VALUES
(1001, 533, 2, 0, 0, 'Anub''Rekhan', 16712190, 0),
(1002, 533, 2, 1000, 1, 'Grand Widow Faerlina', 16712190, 0),
(1003, 533, 2, 2000, 2, 'Maexxna', 16712190, 0),
(1004, 533, 2, 3000, 3, 'Noth the Plaguebringer', 16712190, 0),
(1005, 533, 2, 4000, 4, 'Heigan the Unclean', 16712190, 0),
(1006, 533, 2, 5000, 5, 'Loatheb', 16712190, 0),
(1007, 533, 2, 6000, 6, 'Instructor Razuvious', 16712190, 0),
(1008, 533, 2, 7000, 7, 'Gothik the Harvester', 16712190, 0),
(1009, 533, 2, 8000, 8, 'The Four Horsemen', 16712190, 0),
(1010, 533, 2, 9000, 9, 'Patchwerk', 16712190, 0),
(1011, 533, 2, 10000, 10, 'Grobbulus', 16712190, 0),
(1012, 533, 2, 11000, 11, 'Gluth', 16712190, 0),
(1013, 533, 2, 12000, 12, 'Thaddius', 16712190, 0),
(1014, 533, 2, 13000, 13, 'Sapphiron', 16712190, 0),
(1015, 533, 2, 14000, 14, 'Kel''Thuzad', 16712190, 0);

DELETE FROM `instance_encounters` WHERE `entry` BETWEEN 1001 AND 1015;
INSERT INTO `instance_encounters` (`entry`, `creditType`, `creditEntry`, `lastEncounterDungeon`, `comment`) VALUES
(1001, 0, 351009, 0, 'Anub''Rekhan (Naxx40)'),
(1002, 0, 351007, 0, 'Grand Widow Faerlina (Naxx40)'),
(1003, 0, 351006, 0, 'Maexxna (Naxx40)'),
(1004, 0, 351008, 0, 'Noth the Plaguebringer (Naxx40)'),
(1005, 0, 351005, 0, 'Heigan the Unclean (Naxx40)'),
(1006, 0, 351020, 0, 'Loatheb (Naxx40)'),
(1007, 0, 351036, 0, 'Instructor Razuvious (Naxx40)'),
(1008, 0, 351035, 0, 'Gothik the Harvester (Naxx40)'),
(1009, 1, 59450, 0, 'The Four Horsemen (Naxx40)'),
(1010, 0, 351028, 0, 'Patchwerk (Naxx40)'),
(1011, 0, 351003, 0, 'Grobbulus (Naxx40)'),
(1012, 0, 351004, 0, 'Gluth (Naxx40)'),
(1013, 0, 351000, 0, 'Thaddius (Naxx40)'),
(1014, 0, 351018, 0, 'Sapphiron (Naxx40)'),
(1015, 0, 351019, 0, 'Kel''Thuzad (Naxx40)');

-- what spawns in the vanilla version (spawn mask 4): its own creatures (2026_11_28_21), the Lich King (he answers
-- Kel'Thuzad in both) and the trigger that sends the living poisons down Patchwerk's hall; every door and object of the
-- necropolis but the Wrath orbs that teleport to Sapphiron (vanilla had none)
UPDATE `creature` SET `spawnMask` = `spawnMask` | 4 WHERE `map` = 533 AND `id1` IN (16980, 16082);
UPDATE `gameobject` SET `spawnMask` = 7 WHERE `map` = 533 AND `spawnMask` = 3 AND `id` NOT IN (202277, 202278);

-- the area triggers: the exit portals in the entrance hall (out to Light's Hope from the vanilla version, Dragonblight
-- from the Wrath one) and Dragonblight's entrance (always the Wrath version) - their teleports stay for the Wrath one
DELETE FROM `areatrigger_scripts` WHERE `entry` IN (5191, 5192, 5193, 5194, 5196, 5197, 5198, 5199);
INSERT INTO `areatrigger_scripts` (`entry`, `ScriptName`) VALUES
(5191, 'at_nikocraft_naxx40_northrend'),
(5192, 'at_nikocraft_naxx40_northrend'),
(5193, 'at_nikocraft_naxx40_northrend'),
(5194, 'at_nikocraft_naxx40_northrend'),
(5196, 'at_nikocraft_naxx40_exit'),
(5197, 'at_nikocraft_naxx40_exit'),
(5198, 'at_nikocraft_naxx40_exit'),
(5199, 'at_nikocraft_naxx40_exit');

-- the spells the vanilla creatures summon with (server only - the client never shows them): upstream's 90001-90008
-- (NikoCraft's own spells are 111000+; Spell.dbc ends at 80864)
DELETE FROM `spell_dbc` WHERE `ID` BETWEEN 90001 AND 90008;
INSERT INTO `spell_dbc` (`ID`, `Category`, `DispelType`, `Mechanic`, `Attributes`, `AttributesEx`, `AttributesEx2`, `AttributesEx3`, `AttributesEx4`, `AttributesEx5`, `AttributesEx6`, `AttributesEx7`, `ShapeshiftMask`, 
`unk_320_2`, `ShapeshiftExclude`, `unk_320_3`, `Targets`, `TargetCreatureType`, `RequiresSpellFocus`, `FacingCasterFlags`, `CasterAuraState`, `TargetAuraState`, `ExcludeCasterAuraState`, `ExcludeTargetAuraState`, 
`CasterAuraSpell`, `TargetAuraSpell`, `ExcludeCasterAuraSpell`, `ExcludeTargetAuraSpell`, `CastingTimeIndex`, `RecoveryTime`, `CategoryRecoveryTime`, `InterruptFlags`, `AuraInterruptFlags`, `ChannelInterruptFlags`, 
`ProcTypeMask`, `ProcChance`, `ProcCharges`, `MaxLevel`, `BaseLevel`, `SpellLevel`, `DurationIndex`, `PowerType`, `ManaCost`, `ManaCostPerLevel`, `ManaPerSecond`, `ManaPerSecondPerLevel`, `RangeIndex`, `Speed`, 
`ModalNextSpell`, `CumulativeAura`, `Totem_1`, `Totem_2`, `Reagent_1`, `Reagent_2`, `Reagent_3`, `Reagent_4`, `Reagent_5`, `Reagent_6`, `Reagent_7`, `Reagent_8`, `ReagentCount_1`, `ReagentCount_2`, `ReagentCount_3`,
`ReagentCount_4`, `ReagentCount_5`, `ReagentCount_6`, `ReagentCount_7`, `ReagentCount_8`, `EquippedItemClass`, `EquippedItemSubclass`, `EquippedItemInvTypes`, `Effect_1`, `Effect_2`, `Effect_3`, `EffectDieSides_1`, 
`EffectDieSides_2`, `EffectDieSides_3`, `EffectRealPointsPerLevel_1`, `EffectRealPointsPerLevel_2`, `EffectRealPointsPerLevel_3`, `EffectBasePoints_1`, `EffectBasePoints_2`, `EffectBasePoints_3`, `EffectMechanic_1`, 
`EffectMechanic_2`, `EffectMechanic_3`, `ImplicitTargetA_1`, `ImplicitTargetA_2`, `ImplicitTargetA_3`, `ImplicitTargetB_1`, `ImplicitTargetB_2`, `ImplicitTargetB_3`, `EffectRadiusIndex_1`, `EffectRadiusIndex_2`,
`EffectRadiusIndex_3`, `EffectAura_1`, `EffectAura_2`, `EffectAura_3`, `EffectAuraPeriod_1`, `EffectAuraPeriod_2`, `EffectAuraPeriod_3`, `EffectMultipleValue_1`, `EffectMultipleValue_2`, `EffectMultipleValue_3`, 
`EffectChainTargets_1`, `EffectChainTargets_2`, `EffectChainTargets_3`, `EffectItemType_1`, `EffectItemType_2`, `EffectItemType_3`, `EffectMiscValue_1`, `EffectMiscValue_2`, `EffectMiscValue_3`, `EffectMiscValueB_1`, 
`EffectMiscValueB_2`, `EffectMiscValueB_3`, `EffectTriggerSpell_1`, `EffectTriggerSpell_2`, `EffectTriggerSpell_3`, `EffectPointsPerCombo_1`, `EffectPointsPerCombo_2`, `EffectPointsPerCombo_3`, `EffectSpellClassMaskA_1`, 
`EffectSpellClassMaskA_2`, `EffectSpellClassMaskA_3`, `EffectSpellClassMaskB_1`, `EffectSpellClassMaskB_2`, `EffectSpellClassMaskB_3`, `EffectSpellClassMaskC_1`, `EffectSpellClassMaskC_2`, `EffectSpellClassMaskC_3`, 
`SpellVisualID_1`, `SpellVisualID_2`, `SpellIconID`, `ActiveIconID`, `SpellPriority`, `Name_Lang_enUS`, `Name_Lang_enGB`, `Name_Lang_koKR`, `Name_Lang_frFR`, `Name_Lang_deDE`, `Name_Lang_enCN`, `Name_Lang_zhCN`, 
`Name_Lang_enTW`, `Name_Lang_zhTW`, `Name_Lang_esES`, `Name_Lang_esMX`, `Name_Lang_ruRU`, `Name_Lang_ptPT`, `Name_Lang_ptBR`, `Name_Lang_itIT`, `Name_Lang_Unk`, `Name_Lang_Mask`, `NameSubtext_Lang_enUS`, 
`NameSubtext_Lang_enGB`, `NameSubtext_Lang_koKR`, `NameSubtext_Lang_frFR`, `NameSubtext_Lang_deDE`, `NameSubtext_Lang_enCN`, `NameSubtext_Lang_zhCN`, `NameSubtext_Lang_enTW`, `NameSubtext_Lang_zhTW`, 
`NameSubtext_Lang_esES`, `NameSubtext_Lang_esMX`, `NameSubtext_Lang_ruRU`, `NameSubtext_Lang_ptPT`, `NameSubtext_Lang_ptBR`, `NameSubtext_Lang_itIT`, `NameSubtext_Lang_Unk`, `NameSubtext_Lang_Mask`, 
`Description_Lang_enUS`, `Description_Lang_enGB`, `Description_Lang_koKR`, `Description_Lang_frFR`, `Description_Lang_deDE`, `Description_Lang_enCN`, `Description_Lang_zhCN`, `Description_Lang_enTW`, 
`Description_Lang_zhTW`, `Description_Lang_esES`, `Description_Lang_esMX`, `Description_Lang_ruRU`, `Description_Lang_ptPT`, `Description_Lang_ptBR`, `Description_Lang_itIT`, `Description_Lang_Unk`, 
`Description_Lang_Mask`, `AuraDescription_Lang_enUS`, `AuraDescription_Lang_enGB`, `AuraDescription_Lang_koKR`, `AuraDescription_Lang_frFR`, `AuraDescription_Lang_deDE`, `AuraDescription_Lang_enCN`, 
`AuraDescription_Lang_zhCN`, `AuraDescription_Lang_enTW`, `AuraDescription_Lang_zhTW`, `AuraDescription_Lang_esES`, `AuraDescription_Lang_esMX`, `AuraDescription_Lang_ruRU`, `AuraDescription_Lang_ptPT`, 
`AuraDescription_Lang_ptBR`, `AuraDescription_Lang_itIT`, `AuraDescription_Lang_Unk`, `AuraDescription_Lang_Mask`, `ManaCostPct`, `StartRecoveryCategory`, `StartRecoveryTime`, `MaxTargetLevel`, `SpellClassSet`, 
`SpellClassMask_1`, `SpellClassMask_2`, `SpellClassMask_3`, `MaxTargets`, `DefenseType`, `PreventionType`, `StanceBarOrder`, `EffectChainAmplitude_1`, `EffectChainAmplitude_2`, `EffectChainAmplitude_3`, `MinFactionID`, 
`MinReputation`, `RequiredAuraVision`, `RequiredTotemCategoryID_1`, `RequiredTotemCategoryID_2`, `RequiredAreasID`, `SchoolMask`, `RuneCostID`, `SpellMissileID`, `PowerDisplayID`, `EffectBonusMultiplier_1`, 
`EffectBonusMultiplier_2`, `EffectBonusMultiplier_3`, `SpellDescriptionVariableID`, `SpellDifficultyID`) VALUES

-- Anub'Arak
-- 29105 - Corpse Scarabs (5)
(90001, 0, 0, 0, 8388864, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 101, 0, 0, 0, 0, 21,
0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0, 28, 0, 0, 1, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 18,
0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 351083, 0, 0, 64, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7626, 0, 1, 0, 0,
'Summon Corpse Scarabs (5)', '', '', '', '', '', '', '', '', '', '', '', '', '', '', '', 16712190, '', '', '', '', '', '', '', '', '', '', '', '', '', '', '', '', 16712172,
'', '', '', '', '', '', '', '', '', '', '', '', '', '', '', '', 16712188, '', '', '', '', '', '', '', '', '', '', '', '', '', '', '', '', 16712188,
0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0),
-- 28864 - Corpse Scarabs (10)
(90002, 0, 0, 0, 8388864, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 101, 0, 0, 0, 0, 21,
0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0, 28, 0, 0, 1, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 18,
0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 351083, 0, 0, 64, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7626, 0, 1, 0, 0,
'Summon Corpse Scarabs (10)', '', '', '', '', '', '', '', '', '', '', '', '', '', '', '', 16712190, '', '', '', '', '', '', '', '', '', '', '', '', '', '', '', '', 16712172,
'', '', '', '', '', '', '', '', '', '', '', '', '', '', '', '', 16712188, '', '', '', '', '', '', '', '', '', '', '', '', '', '', '', '', 16712188,
0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0),

-- Trash Construct Quarter
-- 28280 - Spell Bombard Slime - Sewage Slime (10)
(90003, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 101, 0, 0, 0, 0, 26,
0, 0, 0, 0, 0, 6, 25, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0, 28, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 17,
0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 351071, 0, 0, 64, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 68, 0, 0,
"Bombard Slime", '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190, '', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190,
'Bombards the area below with a Sewage Slime.', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190,
"", '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0),
    
-- Trash Military Quarter
-- 28383 - Portal of Shadows - Update summon to 351092 Ghost of Naxxramas
(90004, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 101, 0, 0, 0, 0, 3,
0, 0, 0, 0, 0, 1, 0.0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0, 28, 0, 0, 1, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 18, 
0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 351092, 0, 0, 64, 0, 0, 0, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3459, 0, 1490, 0, 0, 
'Portal of Shadows', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190, '', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190, 
'Opens a portal into the Twisting Nether that periodically summons demonic minions to aid the caster in battle for $d.', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190, 
'', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1.0, 1.0, 1.0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1.0, 1.0, 1.0, 0, 0),

-- 351024 - Living Monstrosity - Summon Lightning Totem with entry 351091
(90005, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 101, 0, 0, 29, 29, 3, 
0, 0, 0, 0, 0, 1, 0.0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0, 28, 0, 0, 1, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 32, 
0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 351091, 0, 0, 61, 0, 0, 0, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 36, 0, 62, 0, 0, 
'Lightning Totem', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190, '', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190, 
'Summons an Lightning Totem that lasts $d and periodically damages nearby enemies.', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190, 
'', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1.0, 1.0, 1.0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0.0, 0.0, 0.0, 0, 0),

-- Loatheb
-- 29234 - Summon Spore - Spore entry to 351066
(90006, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 101, 0, 0, 0, 0, 23, 
0, 0, 0, 0, 0, 14, 0.0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0, 28, 0, 0, 1, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 73, 
0, 0, 0, 0, 0, 23, 0, 0, 0, 0, 0, 0, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 351066, 0, 0, 1362, 0, 0, 0, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 
'Summon Spore', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190, '', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712188, 
'Summons a Spore that lasts for $d.', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190, '', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712188, 
0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1.0, 1.0, 1.0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0.0, 0.0, 0.0, 0, 0),
    
-- Maexxna
-- 90007: Summon Web Wrap. custom summon entry: 16486 -> 351079
(90007, 0, 0, 0, 256, 268435456, 0, 268435456, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 101, 0, 0, 0, 0, 265,
0, 0, 0, 0, 0, 1, 0.0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0, 28, 6, 0, 1, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 18, 1, 
0, 0, 0, 0, 0, 0, 0, 0, 56, 0, 0, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 351079, 17286, 0, 64, 0, 0, 0, 0, 0, 0.0, 0.0, 0.0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 
'Summon Web Wrap', NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, 
NULL, NULL, NULL, NULL, NULL, NULL, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, 0, NULL, NULL, NULL, NULL, NULL, 
NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1.0, 1.0, 0.0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0.0, 0.0, 0.0, 0, 0),

-- Grobbulus
-- 28157 Slime Spray triggers a public SpellScript in boss_grobbulus.cpp
(90008, 0, 0, 0, 0, 128, 4, 256, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 101, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 37, 
0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0, 2, 0, 0, 1401, 0, 0, 0, 0, 0, 6299, 0, 0, 0, 0, 0, 24, 0, 0, 0, 0, 0, 11, 
0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7572, 0, 68, 0, 0, 
'Slime Spray', '', '', '', '软泥喷射', '泥漿噴霧', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190, '', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712188, 
'Slime sprays out, dealing $s1 Nature damage to enemies in front of Grobbulus. Enemies hit by Slime Spray summon a Fallout Slime.', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712190, 
'', '', '', '', '', '', '', '', '', 0, 0, 0, 0, 0, 0, 0, 16712188, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0);

-- Grobbulus's Sewage Slime falls here
DELETE FROM `spell_target_position` WHERE `ID` = 90003;
INSERT INTO `spell_target_position` (`ID`, `EffectIndex`, `MapID`, `PositionX`, `PositionY`, `PositionZ`, `Orientation`, `VerifiedBuild`) VALUES
(90003, 0, 533, 3128.96, -3312.96, 293.25, 0.0, 0);

-- the vanilla numbers of spells both versions cast (each script acts only in the vanilla instance) - bound beside the
-- Wrath scripts, never in their place
DELETE FROM `spell_script_names` WHERE `ScriptName` IN ('spell_anub_locust_swarm_aura_40', 'spell_disease_cloud_damage_40', 'spell_feugen_static_field_40', 'spell_grobbulus_poison_cloud_poison_damage_40', 'spell_heigan_eruption_40', 'spell_heigan_plague_cloud_aura_40', 'spell_kelthuzad_dark_blast_40', 'spell_kelthuzad_frostbolt_40', 'spell_loatheb_corrupted_mind_40', 'spell_noth_curse_of_the_plaguebringer_aura_40', 'spell_patchwork_golem_war_stomp_40', 'spell_razuvious_disrupting_shout_40', 'spell_sapphiron_chill_40', 'spell_sapphiron_frost_aura_40', 'spell_sapphiron_icebolt_40', 'spell_submerge_visual_aura', 'spell_unholy_staff_arcane_explosion_40');
INSERT INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES
(28785, 'spell_anub_locust_swarm_aura_40'),
(28241, 'spell_grobbulus_poison_cloud_poison_damage_40'),
(29350, 'spell_heigan_plague_cloud_aura_40'),
(29371, 'spell_heigan_eruption_40'),
(26234, 'spell_submerge_visual_aura'),
(28819, 'spell_submerge_visual_aura'),
(28457, 'spell_kelthuzad_dark_blast_40'),
(28479, 'spell_kelthuzad_frostbolt_40'),
(28522, 'spell_sapphiron_icebolt_40'),
(28531, 'spell_sapphiron_frost_aura_40'),
(28547, 'spell_sapphiron_chill_40'),
(60960, 'spell_patchwork_golem_war_stomp_40'),
(29213, 'spell_noth_curse_of_the_plaguebringer_aura_40'),
(26046, 'spell_razuvious_disrupting_shout_40'),
(28450, 'spell_unholy_staff_arcane_explosion_40'),
(28153, 'spell_disease_cloud_damage_40'),
(28135, 'spell_feugen_static_field_40'),
(29201, 'spell_loatheb_corrupted_mind_40');

-- Loatheb's Corrupted Mind: the healing spells fizzle while it holds (upstream's isAllowedToCastSpell lists - the druids',
-- priests', paladins' and shamans' heals)
DELETE FROM `spell_script_names` WHERE `ScriptName` = 'spell_naxx40_corrupted_mind_check';
INSERT INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES
(17, 'spell_naxx40_corrupted_mind_check'), (139, 'spell_naxx40_corrupted_mind_check'), (331, 'spell_naxx40_corrupted_mind_check'), (332, 'spell_naxx40_corrupted_mind_check'), (526, 'spell_naxx40_corrupted_mind_check'), (527, 'spell_naxx40_corrupted_mind_check'),
(528, 'spell_naxx40_corrupted_mind_check'), (547, 'spell_naxx40_corrupted_mind_check'), (552, 'spell_naxx40_corrupted_mind_check'), (592, 'spell_naxx40_corrupted_mind_check'), (596, 'spell_naxx40_corrupted_mind_check'), (600, 'spell_naxx40_corrupted_mind_check'),
(633, 'spell_naxx40_corrupted_mind_check'), (635, 'spell_naxx40_corrupted_mind_check'), (639, 'spell_naxx40_corrupted_mind_check'), (647, 'spell_naxx40_corrupted_mind_check'), (740, 'spell_naxx40_corrupted_mind_check'), (774, 'spell_naxx40_corrupted_mind_check'),
(913, 'spell_naxx40_corrupted_mind_check'), (939, 'spell_naxx40_corrupted_mind_check'), (959, 'spell_naxx40_corrupted_mind_check'), (974, 'spell_naxx40_corrupted_mind_check'), (988, 'spell_naxx40_corrupted_mind_check'), (996, 'spell_naxx40_corrupted_mind_check'),
(1026, 'spell_naxx40_corrupted_mind_check'), (1042, 'spell_naxx40_corrupted_mind_check'), (1058, 'spell_naxx40_corrupted_mind_check'), (1064, 'spell_naxx40_corrupted_mind_check'), (1152, 'spell_naxx40_corrupted_mind_check'), (1430, 'spell_naxx40_corrupted_mind_check'),
(2050, 'spell_naxx40_corrupted_mind_check'), (2052, 'spell_naxx40_corrupted_mind_check'), (2053, 'spell_naxx40_corrupted_mind_check'), (2054, 'spell_naxx40_corrupted_mind_check'), (2055, 'spell_naxx40_corrupted_mind_check'), (2060, 'spell_naxx40_corrupted_mind_check'),
(2061, 'spell_naxx40_corrupted_mind_check'), (2090, 'spell_naxx40_corrupted_mind_check'), (2091, 'spell_naxx40_corrupted_mind_check'), (2782, 'spell_naxx40_corrupted_mind_check'), (2800, 'spell_naxx40_corrupted_mind_check'), (2893, 'spell_naxx40_corrupted_mind_check'),
(3472, 'spell_naxx40_corrupted_mind_check'), (3627, 'spell_naxx40_corrupted_mind_check'), (3747, 'spell_naxx40_corrupted_mind_check'), (4987, 'spell_naxx40_corrupted_mind_check'), (5185, 'spell_naxx40_corrupted_mind_check'), (5186, 'spell_naxx40_corrupted_mind_check'),
(5187, 'spell_naxx40_corrupted_mind_check'), (5188, 'spell_naxx40_corrupted_mind_check'), (5189, 'spell_naxx40_corrupted_mind_check'), (6063, 'spell_naxx40_corrupted_mind_check'), (6064, 'spell_naxx40_corrupted_mind_check'), (6065, 'spell_naxx40_corrupted_mind_check'),
(6066, 'spell_naxx40_corrupted_mind_check'), (6074, 'spell_naxx40_corrupted_mind_check'), (6075, 'spell_naxx40_corrupted_mind_check'), (6076, 'spell_naxx40_corrupted_mind_check'), (6077, 'spell_naxx40_corrupted_mind_check'), (6078, 'spell_naxx40_corrupted_mind_check'),
(6778, 'spell_naxx40_corrupted_mind_check'), (8004, 'spell_naxx40_corrupted_mind_check'), (8005, 'spell_naxx40_corrupted_mind_check'), (8008, 'spell_naxx40_corrupted_mind_check'), (8010, 'spell_naxx40_corrupted_mind_check'), (8903, 'spell_naxx40_corrupted_mind_check'),
(8910, 'spell_naxx40_corrupted_mind_check'), (8918, 'spell_naxx40_corrupted_mind_check'), (8936, 'spell_naxx40_corrupted_mind_check'), (8938, 'spell_naxx40_corrupted_mind_check'), (8939, 'spell_naxx40_corrupted_mind_check'), (8940, 'spell_naxx40_corrupted_mind_check'),
(8941, 'spell_naxx40_corrupted_mind_check'), (8946, 'spell_naxx40_corrupted_mind_check'), (9472, 'spell_naxx40_corrupted_mind_check'), (9473, 'spell_naxx40_corrupted_mind_check'), (9474, 'spell_naxx40_corrupted_mind_check'), (9750, 'spell_naxx40_corrupted_mind_check'),
(9758, 'spell_naxx40_corrupted_mind_check'), (9839, 'spell_naxx40_corrupted_mind_check'), (9840, 'spell_naxx40_corrupted_mind_check'), (9841, 'spell_naxx40_corrupted_mind_check'), (9856, 'spell_naxx40_corrupted_mind_check'), (9857, 'spell_naxx40_corrupted_mind_check'),
(9858, 'spell_naxx40_corrupted_mind_check'), (9862, 'spell_naxx40_corrupted_mind_check'), (9863, 'spell_naxx40_corrupted_mind_check'), (9888, 'spell_naxx40_corrupted_mind_check'), (9889, 'spell_naxx40_corrupted_mind_check'), (10310, 'spell_naxx40_corrupted_mind_check'),
(10328, 'spell_naxx40_corrupted_mind_check'), (10329, 'spell_naxx40_corrupted_mind_check'), (10395, 'spell_naxx40_corrupted_mind_check'), (10396, 'spell_naxx40_corrupted_mind_check'), (10466, 'spell_naxx40_corrupted_mind_check'), (10467, 'spell_naxx40_corrupted_mind_check'),
(10468, 'spell_naxx40_corrupted_mind_check'), (10622, 'spell_naxx40_corrupted_mind_check'), (10623, 'spell_naxx40_corrupted_mind_check'), (10898, 'spell_naxx40_corrupted_mind_check'), (10899, 'spell_naxx40_corrupted_mind_check'), (10900, 'spell_naxx40_corrupted_mind_check'),
(10901, 'spell_naxx40_corrupted_mind_check'), (10915, 'spell_naxx40_corrupted_mind_check'), (10916, 'spell_naxx40_corrupted_mind_check'), (10917, 'spell_naxx40_corrupted_mind_check'), (10927, 'spell_naxx40_corrupted_mind_check'), (10928, 'spell_naxx40_corrupted_mind_check'),
(10929, 'spell_naxx40_corrupted_mind_check'), (10960, 'spell_naxx40_corrupted_mind_check'), (10961, 'spell_naxx40_corrupted_mind_check'), (10963, 'spell_naxx40_corrupted_mind_check'), (10964, 'spell_naxx40_corrupted_mind_check'), (10965, 'spell_naxx40_corrupted_mind_check'),
(15229, 'spell_naxx40_corrupted_mind_check'), (15237, 'spell_naxx40_corrupted_mind_check'), (15286, 'spell_naxx40_corrupted_mind_check'), (15430, 'spell_naxx40_corrupted_mind_check'), (15431, 'spell_naxx40_corrupted_mind_check'), (18562, 'spell_naxx40_corrupted_mind_check'),
(19236, 'spell_naxx40_corrupted_mind_check'), (19238, 'spell_naxx40_corrupted_mind_check'), (19240, 'spell_naxx40_corrupted_mind_check'), (19241, 'spell_naxx40_corrupted_mind_check'), (19242, 'spell_naxx40_corrupted_mind_check'), (19243, 'spell_naxx40_corrupted_mind_check'),
(19750, 'spell_naxx40_corrupted_mind_check'), (19939, 'spell_naxx40_corrupted_mind_check'), (19940, 'spell_naxx40_corrupted_mind_check'), (19941, 'spell_naxx40_corrupted_mind_check'), (19942, 'spell_naxx40_corrupted_mind_check'), (19943, 'spell_naxx40_corrupted_mind_check'),
(20473, 'spell_naxx40_corrupted_mind_check'), (20929, 'spell_naxx40_corrupted_mind_check'), (20930, 'spell_naxx40_corrupted_mind_check'), (25210, 'spell_naxx40_corrupted_mind_check'), (25213, 'spell_naxx40_corrupted_mind_check'), (25217, 'spell_naxx40_corrupted_mind_check'),
(25218, 'spell_naxx40_corrupted_mind_check'), (25221, 'spell_naxx40_corrupted_mind_check'), (25222, 'spell_naxx40_corrupted_mind_check'), (25233, 'spell_naxx40_corrupted_mind_check'), (25235, 'spell_naxx40_corrupted_mind_check'), (25292, 'spell_naxx40_corrupted_mind_check'),
(25297, 'spell_naxx40_corrupted_mind_check'), (25299, 'spell_naxx40_corrupted_mind_check'), (25308, 'spell_naxx40_corrupted_mind_check'), (25314, 'spell_naxx40_corrupted_mind_check'), (25315, 'spell_naxx40_corrupted_mind_check'), (25316, 'spell_naxx40_corrupted_mind_check'),
(25331, 'spell_naxx40_corrupted_mind_check'), (25357, 'spell_naxx40_corrupted_mind_check'), (25391, 'spell_naxx40_corrupted_mind_check'), (25396, 'spell_naxx40_corrupted_mind_check'), (25420, 'spell_naxx40_corrupted_mind_check'), (25422, 'spell_naxx40_corrupted_mind_check'),
(25423, 'spell_naxx40_corrupted_mind_check'), (25437, 'spell_naxx40_corrupted_mind_check'), (26978, 'spell_naxx40_corrupted_mind_check'), (26979, 'spell_naxx40_corrupted_mind_check'), (26980, 'spell_naxx40_corrupted_mind_check'), (26981, 'spell_naxx40_corrupted_mind_check'),
(26982, 'spell_naxx40_corrupted_mind_check'), (26983, 'spell_naxx40_corrupted_mind_check'), (27135, 'spell_naxx40_corrupted_mind_check'), (27136, 'spell_naxx40_corrupted_mind_check'), (27137, 'spell_naxx40_corrupted_mind_check'), (27154, 'spell_naxx40_corrupted_mind_check'),
(27174, 'spell_naxx40_corrupted_mind_check'), (27799, 'spell_naxx40_corrupted_mind_check'), (27800, 'spell_naxx40_corrupted_mind_check'), (27801, 'spell_naxx40_corrupted_mind_check'), (32546, 'spell_naxx40_corrupted_mind_check'), (32593, 'spell_naxx40_corrupted_mind_check'),
(32594, 'spell_naxx40_corrupted_mind_check'), (33072, 'spell_naxx40_corrupted_mind_check'), (33076, 'spell_naxx40_corrupted_mind_check'), (33763, 'spell_naxx40_corrupted_mind_check'), (34865, 'spell_naxx40_corrupted_mind_check'), (34866, 'spell_naxx40_corrupted_mind_check'),
(51886, 'spell_naxx40_corrupted_mind_check');
