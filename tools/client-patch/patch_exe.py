"""
Lets the WoW 3.3.5a client (build 12340) load NikoCraft's changed interface files, show combo points to a classless
character, and send the creation screen's factionless choices with a new character.

The client checks its interface files before it uses them: a .toc against its signature (the .toc.sig - missing /
corrupt / modified), then a hash of the files the .toc lists against the one in the signature. Either failing ends
the game. Two sets of files, two checks, each turned off here by a group of patches:

  login - the login screens (Interface\\GlueXML), for NikoCraft's character creation screen (the Adventurer alone,
          centred, with its own description - see build.py):
    0x4DA7E5  cmp eax,3 / ja / jmp [switch]  ->  jmp 0x4DA835   (whatever the signature check said: the "OK" path)
    0x4DA8EB  jne 0x4DA81E (hash mismatch)    ->  6 x nop        (the file hash is not compared)

  interface - the in-game interface (Interface\\FrameXML), for the spell book's class tabs (build.py):
    0x52ABD9  cmp eax,3 / ja / jmp [switch]  ->  jmp 0x52AC1C   (the "OK" path; the bytes from 0x52ABDC on - the
                                                                 server's Warden check 47 reads 5 of them - stay)
    0x52AD43  je 0x52AD4F (hashes match)      ->  jmp 0x52AD4F   (the file hash is not compared)

  combo - combo points on the target frame: GetComboPoints answers 0 for the player unless its class is a Rogue (4)
          or a Druid (11) - the classless Adventurer is class 1, and builds them with a rogue's moves and in cat form:
    0x611718  jne 0x61175C (not a rogue or druid: 0)  ->  2 x nop   (the server only ever gives combo points to
                                                                    whoever uses a combo move)

  cvar - the login screens can make a setting of their own (RegisterCVar), which only the game's screens could: the
         character creation screen keeps a factionless character's people and start in a setting, nikocraftCreate
         (docs/FACTIONLESS.md). The login screens' table of Lua functions gets the game's RegisterCVar in the place of
         IsLinuxClient, which no login screen calls (the game's RegisterCVar only reads its two arguments and registers
         the setting - nothing of the world):
    0xAC4078  {"IsLinuxClient", 0x510B90}  ->  {"RegisterCVar" (0x9FE33C), 0x50FF30}   (in .data; no Warden check
                                                                                    reads there)

  create - the character creation packet (CMSG_CHAR_CREATE, written at 0x6B1620) carries 4 more bytes after its own:
         the first 4 characters of the setting nikocraftCreate (0 when there is no such setting). The server reads
         them as a factionless character's people and start (sylcore CharacterHandler.cpp, nikocraft_factionless.cpp
         OnCreatePacket), and makes the character where it starts. The code goes in .text's slack - the 77 bytes the
         file holds past the section's VirtualSize, which is raised to its raw size to map them:
    0x400210  .text VirtualSize 0x5DD3B3  ->  0x5DD400
    0x6B173F  movzx eax,[esi+38]; push eax; lea ecx,[ebp-18]; call PutUInt8 (the outfit byte)  ->  call 0x9DE3B4; 8 x nop
    0x9DE3B4  (zeros)  ->  the outfit byte as before (PutUInt8), CVar::Lookup("nikocraftCreate") (0x767460), its text
                           (+0x28) read as a dword (0: none), PutUInt32 (0x47B0A0), ret; the string "nikocraftCreate"

Wow.exe is backed up first as Wow.exe.nikocraft-original; a group is only applied to the exact 3.3.5a 12340 file it
was worked out on (checked by hashing the file with every group put back as it was), and applying it twice changes
nothing.

  python tools\\client-patch\\patch_exe.py [client folder]            patch (deploy.ps1 runs this)
  python tools\\client-patch\\patch_exe.py [client folder] --restore  put the original Wow.exe back
"""
import hashlib
import os
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ORIGINAL_SHA1 = '178f78380affd260cb775d44397ba6b33ac05fdb'   # Wow.exe 3.3.5a (12340) as the repack ships it
BACKUP = 'Wow.exe.nikocraft-original'

TEXT_VA, TEXT_RAW, IMAGE_BASE = 0x1000, 0x400, 0x400000
DATA_VA, DATA_RAW = 0x6B6000, 0x6B4000          # .data (the Lua function tables)
GROUPS = {
    # group -> [(address, original bytes, new bytes)]
    'login': [
        (0x4DA7E5, bytes.fromhex('83f803'), bytes.fromhex('eb4e90')),      # jmp short 0x4DA835 (+ a nop)
        (0x4DA8EB, bytes.fromhex('0f852dffffff'), bytes.fromhex('909090909090')),
    ],
    'interface': [
        (0x52ABD9, bytes.fromhex('83f803'), bytes.fromhex('eb4190')),      # jmp short 0x52AC1C (+ a nop)
        (0x52AD43, bytes.fromhex('740a'), bytes.fromhex('eb0a')),          # jmp short 0x52AD4F
    ],
    'combo': [
        (0x611718, bytes.fromhex('7542'), bytes.fromhex('9090')),          # every class reads its combo points
    ],
    'cvar': [
        (0xAC4078, bytes.fromhex('74489f00900b5100'), bytes.fromhex('3ce39f0030ff5000')),   # IsLinuxClient -> RegisterCVar
    ],
    'create': [
        (0x400210, bytes.fromhex('b3d35d00'), bytes.fromhex('00d45d00')),  # .text VirtualSize: its raw size
        (0x9DE3B4, bytes(65), bytes.fromhex(
            '0fb64638508d4de8e81fcca9ff68e5e39d00e89590d8ff5931d285c074098b402885c074028b10528d4de8e8bccca9ffc36e696b6f637261667443726561746500')),
        (0x6B173F, bytes.fromhex('0fb64638508d4de8e89498dcff'), bytes.fromhex('e870cc32009090909090909090')),
    ],
}
WHAT = {'login': 'it loads NikoCraft\'s login screen files', 'interface': 'it loads NikoCraft\'s interface files',
        'combo': 'it shows combo points to every class',
        'cvar': 'its login screens can keep a setting (the creation screen\'s people and start)',
        'create': 'its character creation sends the people and start along'}


def offset(va):
    if va < IMAGE_BASE + TEXT_VA:                   # the headers (mapped as the file holds them)
        return va - IMAGE_BASE
    if va >= IMAGE_BASE + DATA_VA:
        return va - IMAGE_BASE - DATA_VA + DATA_RAW
    return va - IMAGE_BASE - TEXT_VA + TEXT_RAW


def group_state(data, group):
    """'original', 'patched' or None (the bytes are neither)."""
    patches = GROUPS[group]
    if all(data[offset(a):offset(a) + len(old)] == old for a, old, _ in patches):
        return 'original'
    if all(data[offset(a):offset(a) + len(new)] == new for a, _, new in patches):
        return 'patched'
    return None


def known(data):
    """Is this the 3.3.5a 12340 exe the patches were worked out on (whatever groups are applied)?"""
    states = {g: group_state(data, g) for g in GROUPS}
    if None in states.values():
        return False
    plain = bytearray(data)
    for g, st in states.items():
        if st == 'patched':
            for a, old, _ in GROUPS[g]:
                plain[offset(a):offset(a) + len(old)] = old
    return hashlib.sha1(plain).hexdigest() == ORIGINAL_SHA1


def unlocked(data, group):
    """Does this Wow.exe load changed files of the group ('login' / 'interface')?"""
    return known(data) and group_state(data, group) == 'patched'


def state(data):
    """'original', 'patched' (every group), 'partly' or None (a Wow.exe this script doesn't know)."""
    if not known(data):
        return None
    states = {group_state(data, g) for g in GROUPS}
    return states.pop() if len(states) == 1 else 'partly'


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    client = args[0] if args else os.path.join(ROOT, 'game', 'World Of Warcraft 3.3.5a')
    exe = os.path.join(client, 'Wow.exe')
    backup = os.path.join(client, BACKUP)
    if not os.path.isfile(exe):
        print('No Wow.exe at %s - skipped' % client)
        return 0

    if '--restore' in sys.argv:
        if not os.path.isfile(backup):
            print('No %s to restore' % backup)
            return 1
        shutil.copy2(backup, exe)
        print('Wow.exe restored from %s' % BACKUP)
        return 0

    with open(exe, 'rb') as f:
        data = bytearray(f.read())
    if not known(data):
        print('Wow.exe is not the 3.3.5a (12340) file this patch was made for - left alone')
        return 1
    todo = [g for g in GROUPS if group_state(data, g) == 'original']
    if not todo:
        print('Wow.exe already has every NikoCraft patch (login screen and interface files, combo points)')
        return 0

    if not os.path.isfile(backup):
        shutil.copy2(exe, backup)
    for g in todo:
        for address, old, new in GROUPS[g]:
            data[offset(address):offset(address) + len(new)] = new
    try:
        with open(exe, 'wb') as f:
            f.write(data)
    except PermissionError:
        print('Could not write Wow.exe - is WoW running? Close it and run this again.')
        return 1
    with open(exe, 'rb') as f:
        if state(f.read()) != 'patched':
            raise RuntimeError('Wow.exe did not read back patched')
    print('Wow.exe patched: %s now (original kept as %s)' % ('; '.join(WHAT[g] for g in todo), BACKUP))
    return 0


if __name__ == '__main__':
    sys.exit(main())
