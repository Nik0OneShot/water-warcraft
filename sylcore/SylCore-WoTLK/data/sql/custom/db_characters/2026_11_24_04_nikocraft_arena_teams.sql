-- NikoCraft: persistent bot arena teams, skirmish ratings and seasons
CREATE TABLE IF NOT EXISTS `nikocraft_arena_team` (
  `team_id` INT UNSIGNED NOT NULL,
  `bracket` TINYINT UNSIGNED NOT NULL COMMENT '2, 3 or 5',
  `side` TINYINT UNSIGNED NOT NULL COMMENT '0 Alliance, 1 Horde',
  `name` VARCHAR(64) NOT NULL DEFAULT '',
  `rating` FLOAT NOT NULL DEFAULT 1500,
  `wins` INT UNSIGNED NOT NULL DEFAULT 0,
  `losses` INT UNSIGNED NOT NULL DEFAULT 0,
  `season_wins` INT UNSIGNED NOT NULL DEFAULT 0,
  `season_losses` INT UNSIGNED NOT NULL DEFAULT 0,
  `created` INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`team_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='NikoCraft bot arena teams';

CREATE TABLE IF NOT EXISTS `nikocraft_arena_member` (
  `team_id` INT UNSIGNED NOT NULL,
  `slot` TINYINT UNSIGNED NOT NULL,
  `entry` INT UNSIGNED NOT NULL COMMENT 'permanent bot entry of this member',
  `orig_entry` INT UNSIGNED NOT NULL COMMENT 'spare npcbot it is cloned from (look)',
  `class` TINYINT UNSIGNED NOT NULL,
  `race` TINYINT UNSIGNED NOT NULL,
  `name` VARCHAR(32) NOT NULL DEFAULT '',
  `spec` TINYINT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`team_id`, `slot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='NikoCraft bot arena team members';

CREATE TABLE IF NOT EXISTS `nikocraft_arena_player` (
  `guid` INT UNSIGNED NOT NULL,
  `bracket` TINYINT UNSIGNED NOT NULL,
  `rating` FLOAT NOT NULL DEFAULT 1500,
  `best` FLOAT NOT NULL DEFAULT 1500 COMMENT 'season best',
  `wins` INT UNSIGNED NOT NULL DEFAULT 0,
  `losses` INT UNSIGNED NOT NULL DEFAULT 0,
  `season_wins` INT UNSIGNED NOT NULL DEFAULT 0,
  `season_losses` INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`guid`, `bracket`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='NikoCraft skirmish ratings';

CREATE TABLE IF NOT EXISTS `nikocraft_arena_record` (
  `guid` INT UNSIGNED NOT NULL,
  `team_id` INT UNSIGNED NOT NULL,
  `wins` INT UNSIGNED NOT NULL DEFAULT 0,
  `losses` INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`guid`, `team_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='NikoCraft player record against bot teams';

CREATE TABLE IF NOT EXISTS `nikocraft_arena_season` (
  `season` INT UNSIGNED NOT NULL,
  `started` INT UNSIGNED NOT NULL DEFAULT 0,
  `ends` INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`season`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='NikoCraft arena seasons';

CREATE TABLE IF NOT EXISTS `nikocraft_arena_history` (
  `id` INT UNSIGNED NOT NULL AUTO_INCREMENT,
  `season` INT UNSIGNED NOT NULL,
  `guid` INT UNSIGNED NOT NULL,
  `bracket` TINYINT UNSIGNED NOT NULL,
  `rating` INT UNSIGNED NOT NULL DEFAULT 0,
  `rank` INT UNSIGNED NOT NULL DEFAULT 0,
  `title` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'CharTitles id, 0 = none',
  `awarded` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'player has been told / got the title',
  PRIMARY KEY (`id`),
  KEY `guid` (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='NikoCraft final standings per season';
