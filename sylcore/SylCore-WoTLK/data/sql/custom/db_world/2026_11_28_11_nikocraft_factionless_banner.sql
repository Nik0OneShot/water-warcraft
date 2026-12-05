-- NikoCraft: factionless - the creation screen's Factionless banner (tools/client-patch/build.py GLUE_ADDITIONS): a character
-- with no faction arrives at Booty Bay with no people and joins one by talking to its envoy on the dock.
DELETE FROM `npc_text` WHERE `ID` = 930534;
INSERT INTO `npc_text` (`ID`, `text0_0`, `text0_1`, `BroadcastTextID0`, `lang0`, `Probability0`) VALUES
(930534, 'The envoy looks you over: new boots, salt still in your hair, no colours on your back.$B$B"Come a long way, have you? Everyone on this dock came from somewhere. If you would stand with us, say so - we look after our own."', '', 0, 0, 1);
