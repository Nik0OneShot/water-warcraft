-- NikoCraft: rivalries between players and persistent roaming bots ("regulars")
CREATE TABLE IF NOT EXISTS `nikocraft_rivalry` (
  `bot_entry` INT UNSIGNED NOT NULL COMMENT 'roaming bot entry (nikocraft_wanderer_roster)',
  `player_guid` INT UNSIGNED NOT NULL COMMENT 'character guid',
  `bot_name` VARCHAR(32) NOT NULL DEFAULT '',
  `bot_kills` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'times the bot killed the player',
  `player_kills` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'times the player (or their bots / pets) killed the bot',
  `last_kill` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'unix time',
  `last_winner` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '1 bot, 2 player',
  PRIMARY KEY (`bot_entry`, `player_guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='NikoCraft rivals';
