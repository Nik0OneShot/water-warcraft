# NikoCraft

A singleplayer World of Warcraft: Wrath of the Lich King (3.3.5a, build 12340) server for one player, on your own PC:
hire bots as your party (NPCBots), play the classless Adventurer, a level cap of 60 with the content above it brought
down, enemy attacks you can see coming, treasure to find, Mythic+ keys and more. Everything runs on your PC and
listens on 127.0.0.1 only.

**To play, you don't need anything from this page's code:** download the ready-to-run package from the
[Releases](../../releases) page and follow its `README.txt`. You bring your own WoW 3.3.5a client; nothing of
Blizzard's is included here or in the package.

This repository is NikoCraft's source code: the server and everything that builds and packages it.

## What's here

```
sylcore\SylCore-WoTLK\     the server's source (SylCore, an AzerothCore fork, with NPCBots and NikoCraft's changes)
  modules\                 Eluna (Lua scripting), discovered inn hearthstones, the reagent bank
addon\                     NikoCraft's in-game addons (the bot panel, the talent window, telegraphs, ...)
repack\                    the launcher (Start/Stop-NikoCraft.bat), MySQL's settings, NikoCraft's Lua scripts
                           (NikoCraft's server settings are in the config templates, sylcore\...\worldserver\*.conf.dist)
sql\                       the bots to hire, added to a new database
tools\                     build and deploy scripts; Patch-WoW, the client patch builder and the data it reads
```

## Building it (Windows)

What it needs, at these places (the scripts look for them there):

- Visual Studio 2022 Build Tools with the C++ workload (MSVC v143) - CMake comes with it
- Boost 1.86.0 built for MSVC v143, in `deps\boost_1_86_0`
- OpenSSL 3 for Windows (64-bit), in `C:\Program Files\OpenSSL-Win64`
- MySQL 8.4 LTS (the ZIP archive), unpacked into `repack\mysql` - the build uses its headers and library, the
  launcher runs it
- Python 3.10 or newer, with numpy and Pillow (the deploy writes SQL and the client patch with it)
- AzerothCore's client data v16 (`data.zip`) unpacked into `repack\data` (dbc, maps, mmaps, vmaps)
- your WoW 3.3.5a client in `game\World Of Warcraft 3.3.5a` - only if the deploy should patch it (optional)

Then:

```
powershell -ExecutionPolicy Bypass -File tools\build.ps1          # compile (build\)
powershell -ExecutionPolicy Bypass -File tools\deploy.ps1         # into repack\ (and the client patch into the client)
repack\Start-NikoCraft.bat                                        # the first start imports every database
```

In the worldserver window: `account create <name> <password>`.

## Built on

- [AzerothCore](https://github.com/azerothcore/azerothcore-wotlk) and [SylCore](https://github.com/SylCore/SylCore-WoTLK)
- [NPCBots](https://github.com/trickerer/AzerothCore-wotlk-with-NPCBots) by trickerer
- [sylcore-eluna-mod](https://github.com/SylCore/sylcore-eluna-mod) (Eluna)
- mod-discovered-inn-hearthstone and mod-reagent-bank-account (their own licenses in their folders)

## License

GNU Affero General Public License v3.0 - see [LICENSE](LICENSE). World of Warcraft is a trademark of Blizzard
Entertainment; NikoCraft is not made or endorsed by Blizzard.
