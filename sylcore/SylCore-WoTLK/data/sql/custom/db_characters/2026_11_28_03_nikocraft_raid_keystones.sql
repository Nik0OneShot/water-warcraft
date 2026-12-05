-- NikoCraft: raid keystones (src/server/game/AI/NpcBots/nikocraft_challenge.cpp) - beside the dungeon keystone, one per
-- character for a raid and a level
CREATE TABLE IF NOT EXISTS `nikocraft_raid_keystones` (
  `guid` INT UNSIGNED NOT NULL COMMENT 'characters.guid',
  `map` SMALLINT UNSIGNED NOT NULL,
  `level` TINYINT UNSIGNED NOT NULL,
  PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft Mythic+ raid keystones';
