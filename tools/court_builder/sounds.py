#!/usr/bin/env python3
"""Smashketball's and Soccer's sounds: Smash Remix's AIFC files (N64 ADPCM) into the sound bank Melee's audio reads
(hoops.ssm, DSP-ADPCM), in the order mu_hoops.c's scripts name them.

    python tools/court_builder/sounds.py <folder of the .aifc files> <out .ssm>
"""
import os
import struct
import sys

import numpy as np

FIRST = 0x620       # the first sample's number (mu_hoops.c, hoops_scripts)
NAMES = ['bounce', 'fire_bounce', 'spawn_buzz', 'end_buzzer']


def read_aifc(path):
    """(rate, samples) of a mono VADPCM file."""
    b = open(path, 'rb').read()
    assert b[:4] == b'FORM' and b[8:12] == b'AIFC', path
    i, rate, count, book, data = 12, 0, 0, None, None
    while i + 8 <= len(b):
        tag, n = b[i:i + 4], struct.unpack('>I', b[i + 4:i + 8])[0]
        c = b[i + 8:i + 8 + n]
        if tag == b'COMM':
            count = struct.unpack('>I', c[2:6])[0]
            rate = struct.unpack('>I', c[10:14])[0] >> (31 - (struct.unpack('>H', c[8:10])[0] - 16383))
        elif tag == b'APPL' and c[4:16] == b'\x0bVADPCMCODES':
            _, order, preds = struct.unpack('>3H', c[16:22])
            assert order == 2
            book = np.frombuffer(c[22:22 + 32 * preds], '>i2').reshape(preds, 2, 8).astype(int).tolist()
        elif tag == b'SSND':
            data = c[8:]
        i += 8 + n + (n & 1)
    out, last = [], [0, 0]
    for f in range(0, len(data) - 8, 9):
        shift, pred = data[f] >> 4, book[data[f] & 15]
        nib = [x for v in data[f + 1:f + 9] for x in (v >> 4, v & 15)]
        nib = [(x - 16 if x > 7 else x) << shift for x in nib]
        for half in (nib[:8], nib[8:]):
            r = []
            for k in range(8):
                s = pred[0][k] * last[0] + pred[1][k] * last[1] + (half[k] << 11)
                s += sum(pred[1][k - 1 - j] * half[j] for j in range(k))
                r.append(max(-32768, min(32767, s >> 11)))
            out += r
            last = r[-2:]
    return rate, np.array(out[:count] if count else out)


def predictors(x):
    """Eight pairs of coefficients that fit the sound's frames (least squares, then k-means)."""
    n = len(x) // 14
    h = np.concatenate([[0, 0], x[:n * 14]]).astype(float)
    y, a, b = (h[k:k + n * 14].reshape(n, 14) for k in (2, 1, 0))
    R = np.stack([(a * a).sum(1), (a * b).sum(1), (b * b).sum(1), (a * y).sum(1), (b * y).sum(1), (y * y).sum(1)], 1)

    def solve(r):
        A = np.array([[r[0], r[1]], [r[1], r[2]]]) + np.eye(2) * (1e-3 * (r[0] + r[2]) + 1)
        return np.linalg.solve(A, r[3:5])
    loud = R[R[:, 5] > 14 * 100]
    loud = loud if len(loud) >= 8 else R
    each = np.array([solve(r) for r in loud])
    c = each[np.argsort(each[:, 0])][np.linspace(0, len(each) - 1, 8).astype(int)]
    w = loud / (loud[:, 5:6] + 1)
    for _ in range(20):
        e = (c[:, 0:1] ** 2 * w[:, 0] + 2 * c[:, 0:1] * c[:, 1:2] * w[:, 1] + c[:, 1:2] ** 2 * w[:, 2]
             - 2 * c[:, 0:1] * w[:, 3] - 2 * c[:, 1:2] * w[:, 4])
        of = e.argmin(0)
        for k in range(8):
            if (of == k).any():
                c[k] = solve(w[of == k].sum(0))
    return np.clip(np.round(c * 2048), -32768, 32767).astype(int)


def encode(x):
    """(coefficients, DSP-ADPCM bytes, nibble address of the last sample): every predictor and scale tried on each frame."""
    c = predictors(x)
    x = np.concatenate([x, np.zeros(-len(x) % 14, int)])
    P, S = (g.ravel() for g in np.meshgrid(np.arange(8), np.arange(12), indexing='ij'))
    c1, c2, unit = c[P, 0], c[P, 1], 1 << S
    out, y1, y2 = bytearray(), 0, 0
    for f in range(0, len(x), 14):
        a, b = np.full(96, y1), np.full(96, y2)
        err, nibs = np.zeros(96), []
        for s in x[f:f + 14]:
            guess = c1 * a + c2 * b
            q = np.clip(np.round((s * 2048 - guess) / (unit * 2048)).astype(int), -8, 7)
            y = np.clip((q * unit * 2048 + guess + 1024) >> 11, -32768, 32767)
            err += (s - y) ** 2.0
            nibs.append(q)
            a, b = y, a
        k = int(err.argmin())
        y1, y2 = int(a[k]), int(b[k])
        n = [int(q[k]) & 15 for q in nibs]
        out.append(int(P[k]) << 4 | int(S[k]))
        out += bytes(n[i] << 4 | n[i + 1] for i in range(0, 14, 2))
    return c, bytes(out), len(out) * 2 - 1


def decode(c, d):
    """Back again, to measure what the encoding costs."""
    out, y1, y2 = [], 0, 0
    for f in range(0, len(d), 8):
        p, s = c[d[f] >> 4], d[f] & 15
        for v in d[f + 1:f + 8]:
            for q in (v >> 4, v & 15):
                y = ((q - 16 if q > 7 else q) * (1 << s) * 2048 + int(p[0]) * y1 + int(p[1]) * y2 + 1024) >> 11
                y1, y2 = max(-32768, min(32767, y)), y1
                out.append(y1)
    return np.array(out)


def main():
    folder, out = sys.argv[1:]
    heads, data = b'', b''
    for name in NAMES:
        rate, x = read_aifc(os.path.join(folder, name + '.aifc'))
        c, d, last = encode(x)
        err = decode(c, d)[:len(x)] - x
        print(f'{name}: {rate} Hz, {len(x) / rate:.2f} s, peak {abs(x).max()}, '
              f'{10 * np.log10((x ** 2.0).mean() / max((err ** 2.0).mean(), 1e-9)):.0f} dB over the encoding\'s noise')
        at = len(data) * 2
        heads += struct.pack('>II', 1, rate) + struct.pack('>HHIII', 0, 0, at + 2, at + last, at + 2)
        heads += c.astype('>i2').tobytes() + struct.pack('>8H', 0, d[0], 0, 0, d[0], 0, 0, 0)
        data += d + bytes(-len(d) % 32)
    heads += bytes(-(len(heads) + 16) % 32)
    b = struct.pack('>4I', len(heads), len(data), len(NAMES), FIRST) + heads + data
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    open(out, 'wb').write(b)
    print(f'{out}: {len(b)} bytes')


if __name__ == '__main__':
    main()
