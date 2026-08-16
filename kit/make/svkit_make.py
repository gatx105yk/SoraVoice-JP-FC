# -*- coding: utf-8 -*-
"""
公開キット用の差分（.svd）と台帳（manifest.txt）を作る。

  python svkit_make.py <クリーンなゲームフォルダ(.dat/.dir)> <タグ入り scena フォルダ> <出力 patch フォルダ>
                       [--exclude 名前,名前,...] [--keep-identical] [--ogg <ogg フォルダ>]

  原本と同一（タグ無し）のファイルは既定で台帳に載せない（voice/scena に無ければゲームは .dat から読む）。
  --ogg を渡すと、そのフォルダの ch*.ogg の名前を patch/ogg_expected.txt に書く（利用者の音声の揃い確認用）。

原本は .dat から伸長して取り出す（ed6dat.py）。差分は「原本から写す(off,len)／新規バイト」の列で、
利用者側の svkit.exe が原本を伸長 → 差分適用 → SHA-256 照合 → voice\\scena に書く。

.svd 形式（全部リトルエンディアン）:
  magic 'SVD1' / u32 orig_len / u32 out_len / ops...
    op 0x00: u32 off, u32 len   … 原本 off から len バイト写す
    op 0x01: u32 len, bytes     … 新規バイト
    op 0xFF                     … 終わり
manifest.txt（タブ区切り、UTF-8、1行1本）:
  name  archive  orig_size  orig_sha256  out_size  out_sha256  svd_file  svd_sha256
"""
import os, re, sys, struct, hashlib, time
from collections import defaultdict

sys.stdout.reconfigure(encoding='utf-8')
sys.stderr.reconfigure(encoding='utf-8')
SP = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, SP)
import ed6dat

MIN_MATCH = 8
SJIS_RUN = re.compile(rb'(?:[\x81-\x9f\xe0-\xef][\x40-\x7e\x80-\xfc]){4,}')   # 日本語 4 文字以上


def make_delta(orig, new):
    """貪欲な最長一致で copy/insert の列を返す。"""
    idx = defaultdict(list)
    for i in range(0, len(orig) - MIN_MATCH + 1):
        idx[orig[i:i + MIN_MATCH]].append(i)
    ops = []
    lit = bytearray()
    i, L = 0, len(new)
    while i < L:
        best_len, best_off = 0, 0
        key = new[i:i + MIN_MATCH]
        cands = idx.get(key)
        if cands:
            for c in cands[-64:]:          # 近い候補（後ろの方）を優先的に少数だけ見る
                m = MIN_MATCH
                mx = min(len(orig) - c, L - i)
                while m < mx and orig[c + m] == new[i + m]:
                    m += 1
                if m > best_len:
                    best_len, best_off = m, c
                    if m == mx:
                        break
        if best_len >= MIN_MATCH:
            if lit:
                ops.append((1, bytes(lit)))
                lit = bytearray()
            ops.append((0, best_off, best_len))
            i += best_len
        else:
            lit.append(new[i])
            i += 1
    if lit:
        ops.append((1, bytes(lit)))
    return ops


def encode(orig_len, out_len, ops):
    b = bytearray(b'SVD1' + struct.pack('<II', orig_len, out_len))
    for op in ops:
        if op[0] == 0:
            b += b'\x00' + struct.pack('<II', op[1], op[2])
        else:
            b += b'\x01' + struct.pack('<I', len(op[1])) + op[1]
    b += b'\xff'
    return bytes(b)


def apply_delta(orig, svd):
    assert svd[:4] == b'SVD1'
    orig_len, out_len = struct.unpack_from('<II', svd, 4)
    assert orig_len == len(orig), (orig_len, len(orig))
    out = bytearray()
    p = 12
    while True:
        op = svd[p]
        p += 1
        if op == 0xFF:
            break
        if op == 0:
            off, ln = struct.unpack_from('<II', svd, p)
            p += 8
            out += orig[off:off + ln]
        elif op == 1:
            ln = struct.unpack_from('<I', svd, p)[0]
            p += 4
            out += svd[p:p + ln]
            p += ln
        else:
            raise ValueError("bad op")
    assert len(out) == out_len
    return bytes(out)


def main():
    if len(sys.argv) < 4:
        print(__doc__)
        return 2
    gamedir, tagged_dir, outdir = sys.argv[1:4]
    exclude = set()
    if '--exclude' in sys.argv:
        exclude = {x.strip() for x in sys.argv[sys.argv.index('--exclude') + 1].split(',')}
    os.makedirs(outdir, exist_ok=True)
    archives = {}
    for stem in ed6dat.find_archives(gamedir):
        a = ed6dat.Archive(gamedir, stem)
        if any(n.endswith(b'._SN') for n in a.ents):
            archives[stem] = a
    files = sorted(x for x in os.listdir(tagged_dir) if x.endswith('._SN'))
    rows, tot_svd, tot_lit, tot_out = [], 0, 0, 0
    jp_hits = []
    keep_identical = '--keep-identical' in sys.argv
    identical = 0
    t0 = time.time()
    for x in files:
        name = x.split('.')[0].strip()
        if name in exclude:
            continue
        n12 = ed6dat.name12(name)
        hit = [(st, a) for st, a in archives.items() if n12 in a.ents]
        if len(hit) != 1:
            print(f"★ {name}: 原本が {len(hit)} 個のアーカイブにある/無い → 飛ばす")
            continue
        stem, a = hit[0]
        orig = a.extract(n12)
        new = open(os.path.join(tagged_dir, x), 'rb').read()
        if new == orig and not keep_identical:
            identical += 1
            continue
        ops = make_delta(orig, new)
        svd = encode(len(orig), len(new), ops)
        back = apply_delta(orig, svd)
        assert back == new, name
        lit = b''.join(op[1] for op in ops if op[0] == 1)
        for m in SJIS_RUN.finditer(lit):
            jp_hits.append((name, m.group(0)[:20]))
        svd_name = name + '.svd'
        open(os.path.join(outdir, svd_name), 'wb').write(svd)
        rows.append((name, stem, len(orig), hashlib.sha256(orig).hexdigest(), len(new),
                     hashlib.sha256(new).hexdigest(), svd_name, hashlib.sha256(svd).hexdigest()))
        tot_svd += len(svd)
        tot_lit += len(lit)
        tot_out += len(new)
    with open(os.path.join(outdir, 'manifest.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('# name\tarchive\torig_size\torig_sha256\tout_size\tout_sha256\tsvd_file\tsvd_sha256\n')
        for r in rows:
            f.write('\t'.join(map(str, r)) + '\n')
    print(f"{len(rows)} 本  差分合計 {tot_svd:,}B（新規バイト {tot_lit:,}B / 出来上がり {tot_out:,}B）  {time.time()-t0:.1f}s")
    print(f"原本と同一で台帳から省いた: {identical} 本")
    if '--ogg' in sys.argv:
        od = sys.argv[sys.argv.index('--ogg') + 1]
        names = sorted(y for y in os.listdir(od) if y.startswith('ch') and y.endswith('.ogg'))
        with open(os.path.join(outdir, 'ogg_expected.txt'), 'w', encoding='ascii', newline='\n') as f:
            f.write('# expected voice files in voice/ogg (names only)\n')
            for y in names:
                f.write(y + '\n')
        print(f"ogg_expected.txt: {len(names):,} 本")
    print(f"差分の新規バイトに日本語 4 文字以上の列: {len(jp_hits)} 箇所")
    for n, s in jp_hits[:10]:
        print("   ", n, s.decode('cp932', 'replace'))
    print("manifest:", os.path.join(outdir, 'manifest.txt'))
    return 1 if jp_hits else 0


if __name__ == '__main__':
    sys.exit(main())
