-- NikoCraft: personalities and bond history of NPCBots with their owner
CREATE TABLE IF NOT EXISTS `nikocraft_npcbot_bond` (
  `entry` INT UNSIGNED NOT NULL COMMENT 'npcbot creature entry',
  `owner` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'character guid the bond belongs to (0 = none)',
  `personality` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0 = derived from the entry, else packed traits + 1',
  `first_hired` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'unix time the bond started',
  `seconds` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'time spent together',
  `kills` INT UNSIGNED NOT NULL DEFAULT 0,
  `bosses` INT UNSIGNED NOT NULL DEFAULT 0,
  `levels` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'levels the owner gained with the bot',
  `quests` INT UNSIGNED NOT NULL DEFAULT 0,
  `deaths` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'times the bot died',
  `owner_deaths` INT UNSIGNED NOT NULL DEFAULT 0,
  `bg_wins` INT UNSIGNED NOT NULL DEFAULT 0,
  `arena_wins` INT UNSIGNED NOT NULL DEFAULT 0,
  `pvp_kills` INT UNSIGNED NOT NULL DEFAULT 0,
  `first_boss` VARCHAR(100) NOT NULL DEFAULT '',
  `last_boss` VARCHAR(100) NOT NULL DEFAULT '',
  PRIMARY KEY (`entry`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='NikoCraft bot personalities and bond';
