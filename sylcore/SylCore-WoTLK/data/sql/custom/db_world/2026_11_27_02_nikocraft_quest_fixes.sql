-- NikoCraft: quests made for one class, fixed for a classless character (scripts/Custom/nikocraft_classless_script.cpp).

-- Help Tavara (9586, the Draenei priest's first quest): any heal on Tavara counts, not only Lesser Heal, Renew and
-- Gift of the Naaru - her SmartAI listed those four; a script of her own now
DELETE FROM `smart_scripts` WHERE `entryorguid` = 17551 AND `source_type` = 0;
UPDATE `creature_template` SET `AIName` = '', `ScriptName` = 'npc_nikocraft_tavara' WHERE `entry` = 17551;
