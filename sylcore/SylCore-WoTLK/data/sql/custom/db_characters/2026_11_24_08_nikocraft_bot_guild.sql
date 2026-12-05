-- NikoCraft: roaming regulars in players' guilds (nikocraft_bot_guild.cpp)
CREATE TABLE IF NOT EXISTS `nikocraft_bot_guild_member` (
  `bot` INT UNSIGNED NOT NULL COMMENT 'bot entry',
  `guild` INT UNSIGNED NOT NULL COMMENT 'guild.guildid',
  `rank` TINYINT UNSIGNED NOT NULL DEFAULT 3 COMMENT 'guild rank: 1 officer, 2 veteran, 3 member, 4 initiate',
  `joined` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'unix time',
  PRIMARY KEY (`bot`),
  KEY `idx_guild` (`guild`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft: bot guild members';
