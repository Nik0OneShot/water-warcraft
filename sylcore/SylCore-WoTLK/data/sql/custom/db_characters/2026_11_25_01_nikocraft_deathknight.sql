-- NikoCraft: characters that went through the Death Knight conversion (game/AI/NpcBots/nikocraft_deathknight.h).
-- welcomed: the first login as a Death Knight has been greeted (and given Death Gate and Runeforging).
CREATE TABLE IF NOT EXISTS `character_nikocraft_deathknight` (
  `guid` INT UNSIGNED NOT NULL,
  `convertedAt` INT UNSIGNED NOT NULL DEFAULT 0,
  `welcomed` TINYINT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft: the Death Knight conversion';
