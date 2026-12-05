-- NikoCraft: skill experience that hired NPCBots earn with their owner (skill progression casual -> gladiator)
CREATE TABLE IF NOT EXISTS `nikocraft_npcbot_progress` (
  `entry` INT UNSIGNED NOT NULL COMMENT 'npcbot creature entry',
  `experience` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'skill experience x100',
  PRIMARY KEY (`entry`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='NikoCraft bot skill progression';
