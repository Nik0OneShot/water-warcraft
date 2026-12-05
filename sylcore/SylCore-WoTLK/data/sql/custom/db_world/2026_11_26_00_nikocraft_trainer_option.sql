-- NikoCraft: Champion Cyssa Dawnrose, the Undercity's paladin trainer, greeted you but had no "train me" option
-- (gossip menu 61025 had text only). The same option and condition as the other paladin trainers' menus.
DELETE FROM `gossip_menu_option` WHERE `MenuID` = 61025 AND `OptionID` = 0;
INSERT INTO `gossip_menu_option` (`MenuID`, `OptionID`, `OptionIcon`, `OptionText`, `OptionBroadcastTextID`, `OptionType`, `OptionNpcFlag`, `ActionMenuID`, `ActionPoiID`, `BoxCoded`, `BoxMoney`, `BoxText`, `BoxBroadcastTextID`, `VerifiedBuild`) VALUES
(61025, 0, 3, 'I would like to train further in the ways of the Light.', 5299, 5, 16, 0, 0, 0, 0, '', 0, 0);

DELETE FROM `conditions` WHERE `SourceTypeOrReferenceId` = 15 AND `SourceGroup` = 61025 AND `SourceEntry` = 0;
INSERT INTO `conditions` (`SourceTypeOrReferenceId`, `SourceGroup`, `SourceEntry`, `SourceId`, `ElseGroup`, `ConditionTypeOrReference`, `ConditionTarget`, `ConditionValue1`, `ConditionValue2`, `ConditionValue3`, `NegativeCondition`, `ErrorType`, `ErrorTextId`, `ScriptName`, `Comment`) VALUES
(15, 61025, 0, 0, 0, 15, 0, 2, 0, 0, 0, 0, 0, '', 'NikoCraft: show the training option if the player is a Paladin');
