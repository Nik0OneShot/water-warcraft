-- NikoCraft boss passes (docs/TELEGRAPHS.md "Boss passes"): attacks SmartAI cast triggered - no cast, so no wind-up
-- and no telegraph - cast as spells again, so they wind up in their shapes (the cast flag 2, triggered, cleared).

-- Unrelenting Construct (Halls of Stone): Short Circuit, its self-destruct at 10% health (10 yards around it, a 3 sec
-- cast), went off at once
UPDATE `smart_scripts` SET `action_param2` = `action_param2` & ~2 WHERE `source_type` = 0 AND `entryorguid` = 27971 AND `id` IN (6, 7) AND `action_type` = 11;

-- Azure Ley-Whelp (the Oculus, heroic): its Arcane Bolt skipped the 1.5 sec cast the normal mode's has
UPDATE `smart_scripts` SET `action_param2` = `action_param2` & ~2 WHERE `source_type` = 0 AND `entryorguid` = 27636 AND `id` = 1 AND `action_type` = 11;
