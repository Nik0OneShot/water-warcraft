-- NikoCraft: the roguelike (src/server/game/AI/NpcBots/nikocraft_roguelike.cpp) - runs under way, meta progression, past runs
CREATE TABLE IF NOT EXISTS `nikocraft_rogue_runs` (
  `guid` INT UNSIGNED NOT NULL COMMENT 'characters.guid',
  `seed` INT UNSIGNED NOT NULL,
  `floor` INT UNSIGNED NOT NULL DEFAULT 1 COMMENT 'the floor under way',
  `boons` TEXT NOT NULL COMMENT 'spell ids, space separated',
  `map` SMALLINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'this floor''s dungeon',
  `ret_map` SMALLINT UNSIGNED NOT NULL DEFAULT 0,
  `ret_x` FLOAT NOT NULL DEFAULT 0,
  `ret_y` FLOAT NOT NULL DEFAULT 0,
  `ret_z` FLOAT NOT NULL DEFAULT 0,
  `ret_o` FLOAT NOT NULL DEFAULT 0,
  `difficulty` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'dungeon difficulty before the run',
  PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft roguelike runs under way';

CREATE TABLE IF NOT EXISTS `nikocraft_rogue_meta` (
  `guid` INT UNSIGNED NOT NULL COMMENT 'characters.guid',
  `marks` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'floors cleared, all runs',
  `best_floor` INT UNSIGNED NOT NULL DEFAULT 0,
  `best_seed` INT UNSIGNED NOT NULL DEFAULT 0,
  `runs` INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft roguelike meta progression';

CREATE TABLE IF NOT EXISTS `nikocraft_rogue_history` (
  `id` INT UNSIGNED NOT NULL AUTO_INCREMENT,
  `guid` INT UNSIGNED NOT NULL,
  `seed` INT UNSIGNED NOT NULL,
  `floors` INT UNSIGNED NOT NULL,
  `boons` TEXT NOT NULL,
  `ended` BIGINT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`id`),
  KEY `guid` (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft roguelike past runs';
