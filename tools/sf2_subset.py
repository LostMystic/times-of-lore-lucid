#!/usr/bin/env python3
"""Cut a SoundFont down to the instruments some MIDI files actually use.

The web build downloads the SoundFont, and GeneralUser GS is 31 MB; the game's twelve tunes use a
few dozen of its 287 presets. This keeps every preset a file selects with a program change (plus
program 0 and the standard drum kit), the instruments and samples those presets use, and nothing
else. The result is an ordinary .sf2 that TinySoundFont plays exactly as before.

With --half, samples recorded above 22.05 kHz are stored at half their rate (pairs of frames
averaged; the sample's rate and loop points halved, so it plays at the same pitch), unless halving
would put its loop out of tune (an odd loop shorter than 400 frames). It roughly halves the download
for a little less sparkle in the highest notes.

usage: sf2_subset.py [--half] IN.sf2 OUT.sf2 FILE.mid [FILE.mid ...]
"""
import struct
import sys


def midi_programs(path):
    """(bank, program) pairs a MIDI file selects; channel 10 (index 9) is drums (bank 128)."""
    data = open(path, 'rb').read()
    used = set()
    pos = 14
    while pos < len(data):
        cid, ln = data[pos:pos + 4], struct.unpack('>I', data[pos + 4:pos + 8])[0]
        pos += 8
        if cid == b'MTrk':
            used |= track_programs(data[pos:pos + ln])
        pos += ln
    return used


def track_programs(t):
    used, i, status = set(), 0, 0
    bank = [0] * 16

    def varlen():
        nonlocal i
        v = 0
        while True:
            b = t[i]; i += 1
            v = (v << 7) | (b & 0x7f)
            if not b & 0x80:
                return v
    while i < len(t):
        varlen()
        b = t[i]
        if b & 0x80:
            status = b; i += 1
        if status == 0xff:
            i += 1; ln = varlen(); i += ln; continue
        if status in (0xf0, 0xf7):
            ln = varlen(); i += ln; continue
        kind, ch = status & 0xf0, status & 0x0f
        if kind in (0xc0, 0xd0):
            if kind == 0xc0:
                used.add((128 if ch == 9 else bank[ch], t[i]))
            i += 1
        else:
            if kind == 0xb0 and t[i] == 0:
                bank[ch] = t[i + 1]
            i += 2
    return used


def chunks(data, pos, end):
    while pos < end:
        cid, ln = data[pos:pos + 4], struct.unpack('<I', data[pos + 4:pos + 8])[0]
        yield cid, pos + 8, ln
        pos += 8 + ln + (ln & 1)


def records(blob, size):
    return [blob[k:k + size] for k in range(0, len(blob), size)]


def halve(frames):
    """16-bit mono frames at half the rate: each pair averaged."""
    import array
    a = array.array('h', frames)
    if len(a) & 1: a.append(a[-1])
    out = array.array('h', ((a[k] + a[k + 1]) >> 1 for k in range(0, len(a), 2)))
    return out.tobytes()


def main():
    args = sys.argv[1:]
    half = '--half' in args
    args = [a for a in args if a != '--half']
    src, dst, mids = args[0], args[1], args[2:]
    want = {(0, 0), (128, 0)}
    for m in mids:
        want |= midi_programs(m)
    data = open(src, 'rb').read()
    lists = {}
    for cid, p, ln in chunks(data, 12, len(data)):
        if cid == b'LIST':
            lists[data[p:p + 4]] = (p + 4, p + ln)
    info = data[lists[b'INFO'][0] - 12:lists[b'INFO'][1]]
    sdta = {cid: data[p:p + ln] for cid, p, ln in chunks(data, *lists[b'sdta'])}
    pd = {cid: data[p:p + ln] for cid, p, ln in chunks(data, *lists[b'pdta'])}
    smpl = sdta[b'smpl']

    phdr, pbag, pgen = records(pd[b'phdr'], 38), records(pd[b'pbag'], 4), records(pd[b'pgen'], 4)
    inst, ibag, igen = records(pd[b'inst'], 22), records(pd[b'ibag'], 4), records(pd[b'igen'], 4)
    shdr = records(pd[b'shdr'], 46)
    pmod, imod = pd[b'pmod'], pd[b'imod']
    # Melodic programs missing from the font fall back to bank 0 in TinySoundFont, so keep those too.
    want |= {(0, p) for b, p in want if b != 128}

    def bag_range(bags, i, gens_or_mods):  # (gen start, gen end) of bag i
        return struct.unpack('<H', bags[i][0:2])[0], struct.unpack('<H', bags[i + 1][0:2])[0]

    keep_p = [k for k in range(len(phdr) - 1)
              if (struct.unpack('<H', phdr[k][22:24])[0], struct.unpack('<H', phdr[k][20:22])[0]) in want]
    # Instruments used by those presets (generator 41).
    used_i = set()
    for k in keep_p:
        b0, b1 = struct.unpack('<H', phdr[k][24:26])[0], struct.unpack('<H', phdr[k + 1][24:26])[0]
        for bi in range(b0, b1):
            g0, g1 = bag_range(pbag, bi, pgen)
            for g in pgen[g0:g1]:
                if struct.unpack('<H', g[0:2])[0] == 41:
                    used_i.add(struct.unpack('<H', g[2:4])[0])
    used_i = sorted(used_i)
    used_s = set()
    for k in used_i:
        b0, b1 = struct.unpack('<H', inst[k][20:22])[0], struct.unpack('<H', inst[k + 1][20:22])[0]
        for bi in range(b0, b1):
            g0, g1 = bag_range(ibag, bi, igen)
            for g in igen[g0:g1]:
                if struct.unpack('<H', g[0:2])[0] == 53:
                    used_s.add(struct.unpack('<H', g[2:4])[0])
    # Stereo samples point at their partner (sample link): keep both halves.
    for s in list(used_s):
        link, stype = struct.unpack('<HH', shdr[s][42:46])
        if stype in (2, 4) and link < len(shdr) - 1:
            used_s.add(link)
    used_s = sorted(used_s)

    # New sample data: each kept sample followed by 46 zero frames, as the format asks.
    new_smpl, new_shdr, smap = bytearray(), [], {}
    for n, s in enumerate(used_s):
        smap[s] = n
    halved = 0
    for s in used_s:
        r = bytearray(shdr[s])
        start, end, ls, le = struct.unpack('<IIII', r[20:36])
        rate = struct.unpack('<I', r[36:40])[0]
        off = len(new_smpl) // 2
        loop = le - ls
        if half and rate > 22050 and (loop % 2 == 0 or loop >= 400) and (ls - start) >= 0:
            frames = halve(smpl[start * 2:end * 2])
            new_smpl += frames + b'\0' * 92
            n = len(frames) // 2
            nls = (ls - start) // 2
            nle = nls + (loop + 1) // 2   # the loop keeps half its length exactly (even), or near enough (long)
            r[20:36] = struct.pack('<IIII', off, off + n, off + min(nls, n), off + min(nle, n))
            r[36:40] = struct.pack('<I', rate // 2)
            halved += 1
        else:
            new_smpl += smpl[start * 2:end * 2] + b'\0' * 92
            r[20:36] = struct.pack('<IIII', off, off + end - start, off + ls - start, off + le - start)
        link, stype = struct.unpack('<HH', r[42:46])
        r[42:44] = struct.pack('<H', smap.get(link, 0))
        new_shdr.append(bytes(r))
    new_shdr.append(shdr[-1])

    # Instruments: copy bags, generators and modulators, remapping sample ids.
    imap = {k: n for n, k in enumerate(used_i)}
    n_inst, n_ibag, n_igen, n_imod = [], [], [], bytearray()
    for k in used_i:
        r = bytearray(inst[k]); r[20:22] = struct.pack('<H', len(n_ibag)); n_inst.append(bytes(r))
        b0, b1 = struct.unpack('<H', inst[k][20:22])[0], struct.unpack('<H', inst[k + 1][20:22])[0]
        for bi in range(b0, b1):
            g0, g1 = bag_range(ibag, bi, igen)
            m0, m1 = struct.unpack('<H', ibag[bi][2:4])[0], struct.unpack('<H', ibag[bi + 1][2:4])[0]
            n_ibag.append(struct.pack('<HH', len(n_igen), len(n_imod) // 10))
            n_imod += imod[m0 * 10:m1 * 10]
            for g in igen[g0:g1]:
                op = struct.unpack('<H', g[0:2])[0]
                if op == 53:
                    g = g[0:2] + struct.pack('<H', smap[struct.unpack('<H', g[2:4])[0]])
                n_igen.append(g)
    n_inst.append(b'EOI'.ljust(20, b'\0') + struct.pack('<H', len(n_ibag)))
    n_ibag.append(struct.pack('<HH', len(n_igen), len(n_imod) // 10))
    n_igen.append(b'\0' * 4)
    n_imod += b'\0' * 10

    n_phdr, n_pbag, n_pgen, n_pmod = [], [], [], bytearray()
    for k in keep_p:
        r = bytearray(phdr[k]); r[24:26] = struct.pack('<H', len(n_pbag)); n_phdr.append(bytes(r))
        b0, b1 = struct.unpack('<H', phdr[k][24:26])[0], struct.unpack('<H', phdr[k + 1][24:26])[0]
        for bi in range(b0, b1):
            g0, g1 = bag_range(pbag, bi, pgen)
            m0, m1 = struct.unpack('<H', pbag[bi][2:4])[0], struct.unpack('<H', pbag[bi + 1][2:4])[0]
            n_pbag.append(struct.pack('<HH', len(n_pgen), len(n_pmod) // 10))
            n_pmod += pmod[m0 * 10:m1 * 10]
            for g in pgen[g0:g1]:
                if struct.unpack('<H', g[0:2])[0] == 41:
                    g = g[0:2] + struct.pack('<H', imap[struct.unpack('<H', g[2:4])[0]])
                n_pgen.append(g)
    n_phdr.append(b'EOP'.ljust(24, b'\0') + struct.pack('<H', len(n_pbag)) + b'\0' * 12)
    n_pbag.append(struct.pack('<HH', len(n_pgen), len(n_pmod) // 10))
    n_pgen.append(b'\0' * 4)
    n_pmod += b'\0' * 10

    def ck(cid, body):
        body = bytes(body)
        return cid + struct.pack('<I', len(body)) + body + (b'\0' if len(body) & 1 else b'')

    def lst(kind, body):
        return ck(b'LIST', kind + body)
    pdta = b''.join([ck(b'phdr', b''.join(n_phdr)), ck(b'pbag', b''.join(n_pbag)), ck(b'pmod', n_pmod),
                     ck(b'pgen', b''.join(n_pgen)), ck(b'inst', b''.join(n_inst)), ck(b'ibag', b''.join(n_ibag)),
                     ck(b'imod', n_imod), ck(b'igen', b''.join(n_igen)), ck(b'shdr', b''.join(new_shdr))])
    body = b'sfbk' + info + lst(b'sdta', ck(b'smpl', new_smpl)) + lst(b'pdta', pdta)
    open(dst, 'wb').write(b'RIFF' + struct.pack('<I', len(body)) + body)
    print(f'{len(keep_p)} presets, {len(used_i)} instruments, {len(used_s)} samples ({halved} at half rate): '
          f'{len(data) / 1e6:.1f} MB -> {(len(body) + 8) / 1e6:.1f} MB')
    print('presets:', sorted(want))


if __name__ == '__main__':
    main()
