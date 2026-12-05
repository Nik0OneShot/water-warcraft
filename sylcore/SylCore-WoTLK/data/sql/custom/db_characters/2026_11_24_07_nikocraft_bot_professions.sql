-- NikoCraft: professions of hired bots (nikocraft_professions.cpp)
CREATE TABLE IF NOT EXISTS `nikocraft_bot_professions` (
  `bot` INT UNSIGNED NOT NULL COMMENT 'bot entry',
  `gather_skill` SMALLINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'SkillLine id: 186 mining, 182 herbalism, 393 skinning',
  `gather_value` SMALLINT UNSIGNED NOT NULL DEFAULT 0,
  `craft_skill` SMALLINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'SkillLine id of the crafting profession',
  `craft_value` SMALLINT UNSIGNED NOT NULL DEFAULT 0,
  `gather_on` TINYINT UNSIGNED NOT NULL DEFAULT 1,
  PRIMARY KEY (`bot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft: hired bots professions';

CREATE TABLE IF NOT EXISTS `nikocraft_bot_recipes` (
  `bot` INT UNSIGNED NOT NULL COMMENT 'bot entry',
  `spell` INT UNSIGNED NOT NULL COMMENT 'recipe spell taught from a recipe item',
  PRIMARY KEY (`bot`, `spell`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft: recipes taught to hired bots';
