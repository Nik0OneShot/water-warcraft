-- NikoCraft: names of the roaming regulars trading at the auction house (nikocraft_auction.cpp).
-- Their auctions use player-style guids 0x7E000000 + bot entry, name queries are answered from here.
CREATE TABLE IF NOT EXISTS `nikocraft_ah_seller` (
  `guid` INT UNSIGNED NOT NULL COMMENT 'seller guid counter (0x7E000000 + bot entry)',
  `name` VARCHAR(32) NOT NULL DEFAULT '',
  `race` TINYINT UNSIGNED NOT NULL DEFAULT 0,
  `gender` TINYINT UNSIGNED NOT NULL DEFAULT 0,
  `class` TINYINT UNSIGNED NOT NULL DEFAULT 0,
  PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft: bot traders at the auction house';
