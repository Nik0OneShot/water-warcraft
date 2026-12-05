/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The server side of the NikoCraft addon panel (addon/NikoCraft in the repack repo).
 *
 * The addon whispers itself addon messages with the prefix "NikoCraft"; ChatHandler.cpp hands them here
 * before anything else looks at them, and the answers go back the same way (CHAT_MSG_WHISPER, LANG_ADDON).
 * Fields are separated by tabs, one record per message.
 *
 *   client -> server                      server -> client
 *   H                hello                H  protocol  enabled
 *   L                your bots            b (list starts), B rows ..., E B
 *   D<entry>         one bot              D detail, Q gear ..., S specs ..., E D
 *   T                formation/tactics    T  formation  tactic  flags
 *   P<entry>\t<find> its professions      P header, R recipes ..., E P
 *   C<entry>\t<cmd>  a chat command run with that bot selected (0: yourself selected = all bots);
 *                    only bot / NikoCraft commands      M output lines ..., O 1|0
 *   A<entry>\t<what>\t<arg>  role <bit> | spec <id>     M ..., O 1|0
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_PANEL_H
#define NIKOCRAFT_PANEL_H

#include "Define.h"

#include <string>

class WorldSession;

namespace NikoCraftPanel
{
    void LoadConfig();
    bool Enabled();

    // ChatHandler.cpp, world thread: true if msg was one of the panel's addon messages (handled)
    bool HandleAddonMessage(WorldSession* session, std::string const& msg);
}

#endif
