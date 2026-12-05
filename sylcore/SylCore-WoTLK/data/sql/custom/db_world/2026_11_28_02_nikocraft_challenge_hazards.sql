-- NikoCraft: challenge - the Mythic+ affixes' hazards (src/server/game/AI/NpcBots/nikocraft_challenge.cpp): an unseen,
-- untouchable creature at the spot casts the hazard's spell, telegraphed like any creature's. Not a trigger
-- (flags_extra 0): the telegraphs skip triggers.
DELETE FROM `creature_template` WHERE `entry` IN (930300, 930301);
INSERT INTO `creature_template` (`entry`, `name`, `subname`, `gossip_menu_id`, `minlevel`, `maxlevel`, `faction`, `npcflag`,
  `speed_walk`, `speed_run`, `scale`, `rank`, `unit_class`, `unit_flags`, `type`, `type_flags`, `AIName`, `MovementType`,
  `HealthModifier`, `ManaModifier`, `RegenHealth`, `flags_extra`, `ScriptName`) VALUES
(930300, 'Volcanic Plume', '', 0, 60, 60, 14, 0, 1, 1, 1, 0, 1, 33554434, 10, 0, 'NullCreatureAI', 0, 1, 1, 0, 0, ''),
(930301, 'Quake', '', 0, 60, 60, 14, 0, 1, 1, 1, 0, 1, 33554434, 10, 0, 'NullCreatureAI', 0, 1, 1, 0, 0, '');

DELETE FROM `creature_template_model` WHERE `CreatureID` IN (930300, 930301);
INSERT INTO `creature_template_model` (`CreatureID`, `Idx`, `CreatureDisplayID`, `DisplayScale`, `Probability`, `VerifiedBuild`) VALUES
(930300, 0, 11686, 1, 1, 0),   -- unseen
(930301, 0, 11686, 1, 1, 0);
