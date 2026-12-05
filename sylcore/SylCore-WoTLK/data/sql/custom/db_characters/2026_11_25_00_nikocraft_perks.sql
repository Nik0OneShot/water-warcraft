-- NikoCraft: the perk ranks of classless characters (perk points - src/server/game/AI/NpcBots/nikocraft_perks.cpp)
CREATE TABLE IF NOT EXISTS `character_nikocraft_perks` (
  `guid` INT UNSIGNED NOT NULL COMMENT 'characters.guid',
  `perk` SMALLINT UNSIGNED NOT NULL COMMENT 'perk id (nikocraft_perks.cpp PERKS)',
  `perkRank` TINYINT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`guid`, `perk`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft perk ranks';
