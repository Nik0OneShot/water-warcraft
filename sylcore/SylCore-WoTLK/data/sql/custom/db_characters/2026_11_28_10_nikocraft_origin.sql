-- NikoCraft: factionless (docs/FACTIONLESS.md) - each character's chosen path: the window at its first login
-- (src/server/game/AI/NpcBots/nikocraft_factionless.cpp). A character without a row keeps its race's side.
CREATE TABLE IF NOT EXISTS `nikocraft_origin` (
  `guid` INT UNSIGNED NOT NULL COMMENT 'characters.guid',
  `path` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0 still choosing (the window), 1 the Alliance, 2 the Horde, 3 factionless',
  `origin` SMALLINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'factionless: its people (Faction.dbc id), 0 none',
  `flags` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '1 the free passage used, 2 its people''s home reached (the hearth moved there)',
  PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft factionless: chosen paths';
