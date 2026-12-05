-- NikoCraft: the bot mechanics fight recorder (nikocraft_mechanics.cpp, .botmech log on)
CREATE TABLE IF NOT EXISTS `nikocraft_bot_mech_log` (
  `map` INT UNSIGNED NOT NULL,
  `spell` INT UNSIGNED NOT NULL COMMENT '0 = melee',
  `caster` INT UNSIGNED NOT NULL COMMENT 'creature entry (summons count under their owner)',
  `hits` INT UNSIGNED NOT NULL DEFAULT 0,
  `damage` BIGINT UNSIGNED NOT NULL DEFAULT 0,
  `auras` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'debuff applications',
  `deaths` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'times it was the last thing to hit someone who died',
  `bot_hits` INT UNSIGNED NOT NULL DEFAULT 0,
  `player_hits` INT UNSIGNED NOT NULL DEFAULT 0,
  `last_seen` INT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`map`, `spell`, `caster`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft: what hit groups with bots';
