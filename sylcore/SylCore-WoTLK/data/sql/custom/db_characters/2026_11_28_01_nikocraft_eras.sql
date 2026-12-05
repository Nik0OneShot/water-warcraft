-- NikoCraft: each character's era - individual progression (src/server/game/AI/NpcBots/nikocraft_eras.h, docs/ERAS.md).
-- A character without a row is from before eras: it gets a grandfathered row (every era open) at its next login;
-- a new character's first login writes a Vanilla row. The row goes when the character is deleted.
CREATE TABLE IF NOT EXISTS `character_nikocraft_eras` (
  `guid` INT UNSIGNED NOT NULL COMMENT 'characters.guid',
  `era` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0 Vanilla, 1 The Burning Crusade, 2 Wrath of the Lich King',
  `tier` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'raid tier inside the era (NikoCraft.Eras.Phases), 0 = the first - worked out from kills',
  `kills` SMALLINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'the era''s raid last bosses killed, a bit each (nikocraft_eras.cpp TIERS)',
  `flags` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '1 grandfathered (every era open), 2 finished every era (the Lich King), 4 opted in',
  `changedAt` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'unix time of the last change',
  PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft: each character''s era (individual progression)';
