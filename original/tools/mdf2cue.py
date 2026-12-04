"""Convert an Alcohol 120% MDS/MDF image (raw 2448-byte sectors incl. subchannel)
into BIN/CUE (2352-byte sectors) for DOSBox, plus an ISO of the first data track.

usage: python mdf2cue.py AIV.mds OUTDIR [NAME]
"""
import os, struct, sys

def tracks(mds):
    d = open(mds, 'rb').read()
    so = struct.unpack_from('<I', d, 0x50)[0]
    _, _, _, nblocks, _, _, _, _, toff = struct.unpack_from('<iiHBBHHII', d, so)
    out = []
    for i in range(nblocks):
        o = toff + i * 80
        mode, point = d[o], d[o + 4]
        if point > 99:
            continue
        extra, secsize = struct.unpack_from('<IH', d, o + 12)
        start, off = struct.unpack_from('<IQ', d, o + 36)
        pregap, length = struct.unpack_from('<II', d, extra)
        out.append(dict(no=point, audio=(mode == 0xa9), secsize=secsize,
                        start=start, file_sector=off // secsize, pregap=pregap, length=length))
    return out

def msf(n):
    return f'{n // 4500:02d}:{n // 75 % 60:02d}:{n % 75:02d}'

def main():
    mds, outdir = sys.argv[1], sys.argv[2]
    name = sys.argv[3] if len(sys.argv) > 3 else os.path.splitext(os.path.basename(mds))[0]
    mdf = os.path.splitext(mds)[0] + '.mdf'
    tr = tracks(mds)
    os.makedirs(outdir, exist_ok=True)
    ss = tr[0]['secsize']
    total = os.path.getsize(mdf) // ss
    with open(mdf, 'rb') as f, open(os.path.join(outdir, name + '.bin'), 'wb') as b, \
         open(os.path.join(outdir, name + '-track01.iso'), 'wb') as iso:
        for n in range(total):
            s = f.read(ss)[:2352]
            b.write(s)
            if n < tr[0]['length'] and not tr[0]['audio']:
                iso.write(s[16:2064])
    cue = [f'FILE "{name}.bin" BINARY']
    for t in tr:
        cue.append(f'  TRACK {t["no"]:02d} {"AUDIO" if t["audio"] else "MODE1/2352"}')
        if t['pregap'] and t['no'] > 1:
            cue.append(f'    PREGAP {msf(t["pregap"])}')
        cue.append(f'    INDEX 01 {msf(t["file_sector"])}')
    open(os.path.join(outdir, name + '.cue'), 'w', newline='\r\n').write('\n'.join(cue) + '\n')
    print('\n'.join(cue))

if __name__ == '__main__':
    main()
