-- NikoCraft: Death Knights start with Titan's Grip - a two-handed axe, mace or sword in each hand (not polearms or
-- staves), with the same small damage penalty Fury warriors have (49152). Dual Wield comes along, so a second weapon
-- goes in at all. New Death Knights get both (PlayerStart.CustomSpells = 1); Player::resetTalents / ActivateSpec keep
-- the grip when it is a spell of its own rather than the warrior talent.
DELETE FROM `playercreateinfo_spell_custom` WHERE `racemask` = 0 AND `classmask` = 32 AND `Spell` IN (674, 46917);
INSERT INTO `playercreateinfo_spell_custom` (`racemask`, `classmask`, `Spell`, `Note`) VALUES
(0, 32, 674, 'Dual Wield (NikoCraft: Death Knights)'),
(0, 32, 46917, 'Titan''s Grip (NikoCraft: Death Knights wield two two-handers)');
