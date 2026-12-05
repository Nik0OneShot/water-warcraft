"""
A small reader / writer for Blizzard MPQ archives, enough for WoW 3.3.5a client patches.

Reading: MPQ format v1 / v2 headers, files stored raw, single-unit or in sectors, compressed with zlib or bzip2,
encrypted or not (what the 3.3.5a client's own archives use for DBFilesClient). Writing: a format v1 archive
with uncompressed, unencrypted files and a (listfile) - the client reads that like any patch.

    python mpq.py list    <archive.MPQ>
    python mpq.py extract <archive.MPQ> <name in archive> <out file>
    python mpq.py find    <client folder> <name in archive>     (which of the client's archives hold it)
"""
import bz2
import mmap
import os
import struct
import sys
import zlib

MPQ_FILE_IMPLODE = 0x00000100
MPQ_FILE_COMPRESS = 0x00000200
MPQ_FILE_ENCRYPTED = 0x00010000
MPQ_FILE_FIX_KEY = 0x00020000
MPQ_FILE_SINGLE_UNIT = 0x01000000
MPQ_FILE_DELETE_MARKER = 0x02000000
MPQ_FILE_SECTOR_CRC = 0x04000000
MPQ_FILE_EXISTS = 0x80000000

HASH_EMPTY = 0xFFFFFFFF
HASH_DELETED = 0xFFFFFFFE
M32 = 0xFFFFFFFF


def _crypt_table():
    table = [0] * 0x500
    seed = 0x00100001
    for i1 in range(0x100):
        i2 = i1
        for _ in range(5):
            seed = (seed * 125 + 3) % 0x2AAAAB
            t1 = (seed & 0xFFFF) << 0x10
            seed = (seed * 125 + 3) % 0x2AAAAB
            t2 = seed & 0xFFFF
            table[i2] = t1 | t2
            i2 += 0x100
    return table


CRYPT = _crypt_table()


def hash_string(name, kind):
    """kind: 0 = hash table index, 1 = name A, 2 = name B, 3 = file key"""
    seed1, seed2 = 0x7FED7FED, 0xEEEEEEEE
    for ch in name.replace('/', '\\').upper().encode('ascii'):
        seed1 = (CRYPT[(kind << 8) + ch] ^ ((seed1 + seed2) & M32)) & M32
        seed2 = (ch + seed1 + seed2 + (seed2 << 5) + 3) & M32
    return seed1


def decrypt(data, key):
    n = len(data) // 4
    vals = struct.unpack('<%dI' % n, data[:n * 4])
    out = []
    seed = 0xEEEEEEEE
    for v in vals:
        seed = (seed + CRYPT[0x400 + (key & 0xFF)]) & M32
        ch = v ^ ((key + seed) & M32)
        key = ((((~key) << 0x15) + 0x11111111) & M32) | (key >> 0x0B)
        seed = (ch + seed + (seed << 5) + 3) & M32
        out.append(ch)
    return struct.pack('<%dI' % n, *out) + data[n * 4:]


def encrypt(data, key):
    n = len(data) // 4
    vals = struct.unpack('<%dI' % n, data[:n * 4])
    out = []
    seed = 0xEEEEEEEE
    for v in vals:
        seed = (seed + CRYPT[0x400 + (key & 0xFF)]) & M32
        out.append(v ^ ((key + seed) & M32))
        key = ((((~key) << 0x15) + 0x11111111) & M32) | (key >> 0x0B)
        seed = (v + seed + (seed << 5) + 3) & M32
    return struct.pack('<%dI' % n, *out) + data[n * 4:]


HASH_TABLE_KEY = hash_string('(hash table)', 3)
BLOCK_TABLE_KEY = hash_string('(block table)', 3)


class Archive:
    def __init__(self, path):
        self.path = path
        # mapped, not read: the client's archives are gigabytes each (common.MPQ 2.9 GB, patch.MPQ 4 GB) - read whole,
        # a few of them took all the memory. close() (or a with block) lets go of the file before it is rewritten.
        with open(path, 'rb') as f:
            if os.fstat(f.fileno()).st_size < 32:
                raise ValueError('%s: not an MPQ archive' % path)
            self.data = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        # the header can sit at any 512-byte boundary
        off = 0
        while True:
            if self.data[off:off + 4] == b'MPQ\x1a':
                break
            if self.data[off:off + 4] == b'MPQ\x1b':  # user data block pointing at the real header
                off += struct.unpack_from('<I', self.data, off + 8)[0]
                continue
            off += 0x200
            if off >= len(self.data):
                raise ValueError('%s: not an MPQ archive' % path)
        self.base = off
        (hsize, self.archive_size, self.version, shift, hpos, bpos, hcount, bcount) = struct.unpack_from('<IIHHIIII', self.data, off + 4)
        self.sector_size = 512 << shift
        hpos_hi = bpos_hi = 0
        if self.version >= 1 and hsize >= 44:
            _hi_block, hpos_hi, bpos_hi = struct.unpack_from('<QHH', self.data, off + 32)
        hpos |= hpos_hi << 32
        bpos |= bpos_hi << 32
        raw = decrypt(self.data[off + hpos: off + hpos + hcount * 16], HASH_TABLE_KEY)
        self.hashes = [struct.unpack_from('<IIHHI', raw, i * 16) for i in range(hcount)]
        raw = decrypt(self.data[off + bpos: off + bpos + bcount * 16], BLOCK_TABLE_KEY)
        self.blocks = [struct.unpack_from('<IIII', raw, i * 16) for i in range(bcount)]

    def _entry(self, name):
        n = len(self.hashes)
        if not n:
            return None
        start = hash_string(name, 0) & (n - 1)
        a, b = hash_string(name, 1), hash_string(name, 2)
        best = None
        for k in range(n):
            na, nb, locale, platform, block = self.hashes[(start + k) % n]
            if block == HASH_EMPTY:
                break
            if block != HASH_DELETED and na == a and nb == b:
                if locale == 0 or best is None:
                    best = block
        return best

    def close(self):
        if self.data is not None:
            self.data.close()
            self.data = None

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def has(self, name):
        block = self._entry(name)
        return block is not None and block < len(self.blocks) and (self.blocks[block][3] & MPQ_FILE_EXISTS) and not (self.blocks[block][3] & MPQ_FILE_DELETE_MARKER)

    def read(self, name):
        block = self._entry(name)
        if block is None or block >= len(self.blocks):
            raise KeyError(name)
        pos, csize, fsize, flags = self.blocks[block]
        if not (flags & MPQ_FILE_EXISTS) or (flags & MPQ_FILE_DELETE_MARKER):
            raise KeyError(name)
        start = self.base + pos
        key = 0
        if flags & MPQ_FILE_ENCRYPTED:
            key = hash_string(name.replace('/', '\\').split('\\')[-1], 3)
            if flags & MPQ_FILE_FIX_KEY:
                key = ((key + pos) ^ fsize) & M32
        if flags & MPQ_FILE_IMPLODE:
            raise NotImplementedError('%s: PKWARE implode is not supported' % name)
        if flags & MPQ_FILE_SINGLE_UNIT:
            chunk = self.data[start:start + csize]
            if flags & MPQ_FILE_ENCRYPTED:
                chunk = decrypt(chunk, key)
            if (flags & MPQ_FILE_COMPRESS) and csize < fsize:
                chunk = self._decompress(chunk, fsize)
            return chunk[:fsize]
        nsec = (fsize + self.sector_size - 1) // self.sector_size
        if not (flags & MPQ_FILE_COMPRESS):
            out = bytearray()
            for i in range(nsec):
                chunk = self.data[start + i * self.sector_size: start + min((i + 1) * self.sector_size, fsize)]
                if flags & MPQ_FILE_ENCRYPTED:
                    chunk = decrypt(chunk, (key + i) & M32)
                out += chunk
            return bytes(out[:fsize])
        nofs = nsec + 1 + (1 if flags & MPQ_FILE_SECTOR_CRC else 0)
        table = self.data[start:start + nofs * 4]
        if flags & MPQ_FILE_ENCRYPTED:
            table = decrypt(table, (key - 1) & M32)
        offsets = struct.unpack('<%dI' % nofs, table)
        out = bytearray()
        for i in range(nsec):
            chunk = self.data[start + offsets[i]: start + offsets[i + 1]]
            if flags & MPQ_FILE_ENCRYPTED:
                chunk = decrypt(chunk, (key + i) & M32)
            want = min(self.sector_size, fsize - i * self.sector_size)
            if len(chunk) < want:
                chunk = self._decompress(chunk, want)
            out += chunk[:want]
        return bytes(out)

    @staticmethod
    def _decompress(chunk, size):
        mask, body = chunk[0], chunk[1:]
        if mask == 0x02:
            return zlib.decompress(body)
        if mask == 0x10:
            return bz2.decompress(body)
        raise NotImplementedError('compression 0x%02x is not supported' % mask)

    def names(self):
        if not self.has('(listfile)'):
            return []
        return [l for l in self.read('(listfile)').decode('utf8', 'replace').replace(';', '\n').splitlines() if l.strip()]


def _sectors(data, sector_size):
    """A file as compressed sectors: the sector offset table, then each sector zlib-compressed (a 0x02 mask byte in
    front) - or as it is, where compressing doesn't make it smaller."""
    n = (len(data) + sector_size - 1) // sector_size
    parts = []
    for i in range(n):
        raw = data[i * sector_size:(i + 1) * sector_size]
        packed = b'\x02' + zlib.compress(raw, 9)
        parts.append(packed if len(packed) < len(raw) else raw)
    offsets = [(n + 1) * 4]
    for p in parts:
        offsets.append(offsets[-1] + len(p))
    return struct.pack('<%dI' % (n + 1), *offsets) + b''.join(parts)


def write(path, files):
    """files: {name in archive: bytes}. Writes a format v1 archive, files zlib-compressed by sector (Spell.dbc is
    49 MB as it is), with a (listfile)."""
    files = dict(files)
    files['(listfile)'] = ('\r\n'.join(sorted(n for n in files if n != '(listfile)')) + '\r\n').encode('ascii')
    names = list(files)
    hcount = 16
    while hcount < len(names) * 2:
        hcount *= 2
    header_size = 32
    shift = 3  # 4096-byte sectors
    body = bytearray()
    blocks = []
    for name in names:
        pos = header_size + len(body)
        data = files[name]
        if data:
            packed = _sectors(data, 512 << shift)
            body += packed
            blocks.append((pos, len(packed), len(data), MPQ_FILE_EXISTS | MPQ_FILE_COMPRESS))
        else:
            blocks.append((pos, 0, 0, MPQ_FILE_EXISTS))
    hashes = [(HASH_EMPTY, HASH_EMPTY, 0xFFFF, 0xFFFF, HASH_EMPTY)] * hcount
    for i, name in enumerate(names):
        k = hash_string(name, 0) & (hcount - 1)
        while hashes[k][4] != HASH_EMPTY:
            k = (k + 1) % hcount
        hashes[k] = (hash_string(name, 1), hash_string(name, 2), 0, 0, i)
    htable = encrypt(b''.join(struct.pack('<IIHHI', *h) for h in hashes), HASH_TABLE_KEY)
    btable = encrypt(b''.join(struct.pack('<IIII', *b) for b in blocks), BLOCK_TABLE_KEY)
    hpos = header_size + len(body)
    bpos = hpos + len(htable)
    total = bpos + len(btable)
    header = b'MPQ\x1a' + struct.pack('<IIHHIIII', header_size, total, 0, shift, hpos, bpos, hcount, len(blocks))
    tmp = path + '.tmp'
    with open(tmp, 'wb') as f:
        f.write(header + bytes(body) + htable + btable)
    os.replace(tmp, path)


def client_archives(client):
    """the client's archives, Data and Data/<locale>, in name order"""
    data = os.path.join(client, 'Data')
    out = []
    for root in [data] + [os.path.join(data, d) for d in sorted(os.listdir(data)) if os.path.isdir(os.path.join(data, d))]:
        out += [os.path.join(root, f) for f in sorted(os.listdir(root)) if f.lower().endswith('.mpq')]
    return out


if __name__ == '__main__':
    cmd = sys.argv[1] if len(sys.argv) > 1 else ''
    if cmd == 'list':
        for n in Archive(sys.argv[2]).names():
            print(n)
    elif cmd == 'extract':
        with open(sys.argv[4], 'wb') as f:
            f.write(Archive(sys.argv[2]).read(sys.argv[3]))
    elif cmd == 'find':
        for p in client_archives(sys.argv[2]):
            try:
                if Archive(p).has(sys.argv[3]):
                    print(p)
            except Exception as e:  # noqa: BLE001 - report and go on
                print('%s: %s' % (p, e))
    else:
        print(__doc__)
