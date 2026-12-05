-- NikoCraft: formation and tactics presets for hired bots, per character (nikocraft_tactics.cpp)
CREATE TABLE IF NOT EXISTS `nikocraft_bot_tactics` (
  `guid` INT UNSIGNED NOT NULL COMMENT 'player guid',
  `formation` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0 default, 1 line, 2 column, 3 wedge, 4 circle, 5 spread',
  `tactic` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '0 balanced, 1 focus, 2 protect, 3 passive',
  `flags` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT '1 spread in combat, 2 kite',
  PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft: hired bots formation and tactics';
