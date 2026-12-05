-- NikoCraft: persistent roaming bots (the same "regulars" come back after every restart)
CREATE TABLE IF NOT EXISTS `nikocraft_wanderer_roster` (
  `entry` INT UNSIGNED NOT NULL COMMENT 'generated bot entry (kept across restarts)',
  `orig_entry` INT UNSIGNED NOT NULL COMMENT 'spare npcbot it is cloned from (race, class, look)',
  `class` TINYINT UNSIGNED NOT NULL DEFAULT 0,
  `race` TINYINT UNSIGNED NOT NULL DEFAULT 0,
  `name` VARCHAR(32) NOT NULL DEFAULT '',
  `guild` VARCHAR(64) NOT NULL DEFAULT '',
  `spec` TINYINT UNSIGNED NOT NULL DEFAULT 0,
  `base_level` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'level it started at',
  `level` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'level when last saved',
  `kills` INT UNSIGNED NOT NULL DEFAULT 0,
  `pvp_kills` INT UNSIGNED NOT NULL DEFAULT 0,
  `player_kills` INT UNSIGNED NOT NULL DEFAULT 0,
  `deaths` INT UNSIGNED NOT NULL DEFAULT 0,
  `skill_tier` TINYINT UNSIGNED NOT NULL DEFAULT 0,
  `node_id` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'wander node it was heading to',
  `gear` VARCHAR(255) NOT NULL DEFAULT '' COMMENT 'item entries per bot slot',
  `gear_level` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'level the gear was made for',
  `first_seen` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'unix time',
  `last_seen` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'unix time',
  PRIMARY KEY (`entry`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='NikoCraft persistent roaming bots';
