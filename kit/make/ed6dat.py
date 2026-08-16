# -*- coding: utf-8 -*-
"""
ED6（空の軌跡 PC 版）の .dir/.dat を読んで、中のファイルを伸長して取り出す。

.dir: 'LB DIR\\x1a\\0' + u32 count + 4B pad、以後 36 バイトのエントリ
      char name[12] / u32 0 / u32 compressed_size / u32 0x4000 / u32 0x4000 / u32 time / u32 offset
.dat: 各エントリは「u16 チャンク長（自身の2Bを含む）＋圧縮チャンク＋u8 続きフラグ」の繰り返し。
      圧縮は Falcom の BZ（先頭バイト 0 なら mode2、それ以外は mode1）。

アルゴリズムは Aureole-Suite/Falcompress（Kyuuhachi, MIT/Apache）の
src/bzip/decompress.rs と src/ed6.rs を Python に写したもの。
"""
import os, struct

MAGIC = b'LB DIR\x1a\x00'


class Bits:
    __slots__ = ('data', 'pos', 'bits', 'nextbit')

    def __init__(self, data, pos):
        self.data, self.pos, self.bits, self.nextbit = data, pos, 0, 0

    def u8(self):
        v = self.data[self.pos]
        self.pos += 1
        return v

    def u16(self):
        v = self.data[self.pos] | (self.data[self.pos + 1] << 8)
        self.pos += 2
        return v

    def renew(self):
        self.bits = self.u16()
        self.nextbit = 1

    def bit(self):
        if self.nextbit == 0:
            self.renew()
        v = (self.bits & self.nextbit) != 0
        self.nextbit = (self.nextbit << 1) & 0xFFFF
        return v

    def nbits(self, n):
        x = 0
        for _ in range(n % 8):
            x = (x << 1) | (1 if self.bit() else 0)
        for _ in range(n // 8):
            x = (x << 8) | self.u8()
        return x

    def read_count(self):
        if self.bit():
            return 2
        if self.bit():
            return 3
        if self.bit():
            return 4
        if self.bit():
            return 5
        if self.bit():
            return 6 + self.nbits(3)
        return 14 + self.nbits(8)


def _repeat(out, n, o, start):
    if not (1 <= o <= len(out) - start):
        raise ValueError(f"bad repeat n={n} o={o} len={len(out)} start={start}")
    for _ in range(n):
        out.append(out[-o])


def _decompress_mode2(data, out):
    b = Bits(data, 0)
    b.renew()
    b.nextbit = (b.nextbit << 8) & 0xFFFF
    start = len(out)
    while True:
        if not b.bit():
            out.append(b.u8())
        elif not b.bit():
            o = b.nbits(8)
            n = b.read_count()
            _repeat(out, n, o, start)
        else:
            v = b.nbits(13)
            if v == 0:
                break
            if v == 1:
                n = b.nbits(12) if b.bit() else b.nbits(4)
                c = b.u8()
                out.extend([c] * (14 + n))
            else:
                n = b.read_count()
                _repeat(out, n, v, start)
    return b.pos


def _decompress_mode1(data, out):
    pos, L = 0, len(data)
    last_o = 0
    start = len(out)
    while pos < L:
        c = data[pos]
        pos += 1
        if c & 0xC0 == 0x00:                     # 00xnnnnn: literal run
            x, n = (c >> 5) & 1, c & 0x1F
            if x:
                n = (n << 8) | data[pos]
                pos += 1
            out.extend(data[pos:pos + n])
            pos += n
        elif c & 0xE0 == 0x40:                   # 010xnnnn: constant run
            x, n = (c >> 4) & 1, c & 0x0F
            if x:
                n = (n << 8) | data[pos]
                pos += 1
            v = data[pos]
            pos += 1
            out.extend([v] * (4 + n))
        elif c & 0xE0 == 0x60:                   # 011nnnnn: repeat with last offset
            _repeat(out, c & 0x1F, last_o, start)
        else:                                    # 1nnooooo + u8: new offset
            n, o = (c >> 5) & 3, c & 0x1F
            last_o = (o << 8) | data[pos]
            pos += 1
            _repeat(out, 4 + n, last_o, start)
    return pos


def bz_decompress(data, out):
    if data[:1] == b'\x00':
        return _decompress_mode2(data, out)
    return _decompress_mode1(data, out)


def ed6_decompress(data):
    """エントリの生バイト列（チャンク枠つき）→ 伸長済み bytes。"""
    out = bytearray()
    pos = 0
    while True:
        chunklen = data[pos] | (data[pos + 1] << 8)
        end = pos + chunklen
        used = bz_decompress(data[pos + 2:end], out)
        if pos + 2 + used != end:
            raise ValueError(f"chunk length mismatch: expected end {end}, got {pos + 2 + used}")
        pos = end
        flag = data[pos]
        pos += 1
        if flag == 0:
            break
    return bytes(out), pos


def read_dir(path):
    """.dir → [(name12, comp_size, offset)]（無効エントリ除く）"""
    b = open(path, 'rb').read()
    if b[:8] != MAGIC:
        raise ValueError("not an LB DIR: " + path)
    cnt = struct.unpack_from('<I', b, 8)[0]
    ents = []
    for i in range(cnt):
        e = b[16 + 36 * i:16 + 36 * (i + 1)]
        name = e[:12]
        z, csize, a1, a2, t, off = struct.unpack_from('<6I', e, 12)
        if name.startswith(b'/_______') or csize == 0:
            continue
        ents.append((name, csize, off))
    return ents


def name12(n):
    """'T0001' + '._SN' → b'T0001   ._SN'（8.3 を空白詰め）"""
    base, ext = n, '._SN'
    if '.' in n:
        base, ext = n.rsplit('.', 1)
        ext = '.' + ext
    return (base.ljust(8) + ext).encode('ascii')


class Archive:
    def __init__(self, gamedir, stem):
        self.stem = stem
        self.ents = {n: (c, o) for n, c, o in read_dir(os.path.join(gamedir, stem + '.dir'))}
        self.dat = open(os.path.join(gamedir, stem + '.dat'), 'rb')

    def raw(self, name):
        c, o = self.ents[name]
        self.dat.seek(o)
        return self.dat.read(c)

    def extract(self, name):
        data = self.raw(name)
        out, used = ed6_decompress(data)
        return out


def find_archives(gamedir):
    return sorted(x[:-4] for x in os.listdir(gamedir) if x.lower().endswith('.dir'))
