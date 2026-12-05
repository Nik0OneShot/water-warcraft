-- NikoCraft: challenge - instances scaled to you or under a Mythic+ keystone, keystones, finished runs
-- (src/server/game/AI/NpcBots/nikocraft_challenge.cpp)
CREATE TABLE IF NOT EXISTS `nikocraft_challenge_instances` (
  `instance` INT UNSIGNED NOT NULL COMMENT 'instance id',
  `map` SMALLINT UNSIGNED NOT NULL,
  `level` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'scaled to this level (0: not scaled)',
  `key_level` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'Mythic+ level (0: none)',
  `affixes` INT UNSIGNED NOT NULL DEFAULT 0,
  `started` BIGINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'unix time the keystone started',
  `time_limit` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'seconds',
  `deaths` INT UNSIGNED NOT NULL DEFAULT 0,
  `done` TINYINT UNSIGNED NOT NULL DEFAULT 0,
  `owner` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'the keystone holder (characters.guid)',
  PRIMARY KEY (`instance`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft challenge instances';

CREATE TABLE IF NOT EXISTS `nikocraft_keystones` (
  `guid` INT UNSIGNED NOT NULL COMMENT 'characters.guid',
  `map` SMALLINT UNSIGNED NOT NULL,
  `level` TINYINT UNSIGNED NOT NULL,
  PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft Mythic+ keystones';

CREATE TABLE IF NOT EXISTS `nikocraft_mythic_runs` (
  `id` INT UNSIGNED NOT NULL AUTO_INCREMENT,
  `guid` INT UNSIGNED NOT NULL COMMENT 'characters.guid',
  `map` SMALLINT UNSIGNED NOT NULL,
  `level` TINYINT UNSIGNED NOT NULL,
  `time_ms` INT UNSIGNED NOT NULL,
  `in_time` TINYINT UNSIGNED NOT NULL,
  `deaths` INT UNSIGNED NOT NULL DEFAULT 0,
  `affixes` INT UNSIGNED NOT NULL DEFAULT 0,
  `finished` BIGINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'unix time',
  PRIMARY KEY (`id`),
  KEY `guid` (`guid`),
  KEY `map_level` (`map`, `level`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft Mythic+ runs';
