-- NikoCraft raid passes (docs/TELEGRAPHS.md "Boss passes"): attacks SmartAI cast triggered - no cast, so no wind-up
-- and no telegraph - cast as spells again, so they wind up in their shapes (the cast flag 2, triggered, cleared).

-- Qiraji Swarmguard (the Temple of Ahn'Qiraj): its Sundering Cleave went off at once
UPDATE `smart_scripts` SET `action_param2` = `action_param2` & ~2 WHERE `source_type` = 0 AND `entryorguid` = 15343 AND `id` = 0 AND `action_type` = 11;

-- Twilight Shadowblade (Ulduar): Backstab and Fan of Knives went off at once
UPDATE `smart_scripts` SET `action_param2` = `action_param2` & ~2 WHERE `source_type` = 0 AND `entryorguid` = 33824 AND `id` IN (0, 1) AND `action_type` = 11;

-- Twilight Slayer (Ulduar): Mortal Strike likewise (its Bladestorm, a self aura, stays as it was)
UPDATE `smart_scripts` SET `action_param2` = `action_param2` & ~2 WHERE `source_type` = 0 AND `entryorguid` = 33823 AND `id` = 1 AND `action_type` = 11;

-- The Shade of Aran's Blizzard (Karazhan): the invisible storm drops a Blizzard every second as it circles the room -
-- its own warning; each drop wound up 2.4 sec and stopped the storm (one drop every 3.4 sec): triggered again
UPDATE `smart_scripts` SET `action_param2` = `action_param2` | 2 WHERE `source_type` = 0 AND `entryorguid` = 17161 AND `id` = 1 AND `action_type` = 11;
