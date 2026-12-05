-- NikoCraft: loot made at your level (sylcore game/AI/NpcBots/nikocraft_loot.h). Each piece of equipment that can drop or
-- be a quest reward gets a slot; its copy for level L is 2000000 + slot * 80 + L - 1. The server adds new items at
-- startup and never changes a slot (copies in bags, banks and mail keep meaning the same item).
CREATE TABLE IF NOT EXISTS `nikocraft_item_copies` (
  `base` INT UNSIGNED NOT NULL COMMENT 'the item copied',
  `slot` INT UNSIGNED NOT NULL COMMENT 'its copies: 2000000 + slot * 80 + level - 1',
  PRIMARY KEY (`base`),
  UNIQUE KEY `slot` (`slot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft: loot made at your level';
