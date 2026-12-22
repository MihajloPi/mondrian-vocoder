#!/usr/bin/env python3
"""Streaming latency of the C library, measured. Runs latency_test on a
speech file and reports the delay from a sound going into the transmitter to
the same sound coming out of the receiver, with nothing in between.
usage: scripts/latency.py WEIGHTS.bin speech16k.wav [BLOCK ...]
Looks for latency_test in build/bin (CMake) or build (make), or set
MONDRIAN_BIN to its folder.
"""
import os
import subprocess
import sys
import tempfile
import wave

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))


def latency_test():
    exe = "latency_test.exe" if os.name == "nt" else "latency_test"
    dirs = [
        os.environ.get("MONDRIAN_BIN", ""),
        os.path.join(HERE, "../build/bin"),
        os.path.join(HERE, "../build/bin/Release"),
        os.path.join(HERE, "../build"),  # make
    ]
    for d in dirs:
        if d and os.path.isfile(os.path.join(d, exe)):
            return os.path.join(d, exe)
    sys.exit("latency_test not found: build with cmake -B build && "
             "cmake --build build, or make, or set MONDRIAN_BIN")


def envelope(x, hop=16):
    n = len(x) // hop
    return np.log(1e-5 + np.sqrt((x[:n * hop].reshape(n, hop)**2).mean(1)))


def content_shift(x, y):
    """How many samples later a sound sits in y than in x.

    Compares envelopes, in 1 ms steps.
    """
    a, b = envelope(x), envelope(y)
    n = min(len(a), len(b))
    a, b = a[:n] - a[:n].mean(), b[:n] - b[:n].mean()
    best, lag = -1, 0
    for d in range(-4000, 4001):
        u, v = (a[:n - d], b[d:]) if d >= 0 else (a[-d:], b[:n + d])
        c = float(
            (u * v).sum() / (np.linalg.norm(u) * np.linalg.norm(v) + 1e-9))
        if c > best:
            best, lag = c, d
    return lag * 16, best


def main():
    weights, wav = sys.argv[1], sys.argv[2]
    blocks = [int(b) for b in sys.argv[3:]] or [160, 480, 1920]
    w = wave.open(wav)
    assert w.getframerate() == 16000 and w.getnchannels() == 1
    x = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(
        np.float32) / 32768
    tmp = tempfile.mkdtemp()
    x.tofile(os.path.join(tmp, "in.raw"))
    for block in blocks:
        subprocess.check_call([
            latency_test(), weights,
            os.path.join(tmp, "in.raw"),
            str(block),
            os.path.join(tmp, "out.raw"),
            os.path.join(tmp, "counts.txt")
        ])
        y = np.fromfile(os.path.join(tmp, "out.raw"), np.float32)
        cnt = np.loadtxt(os.path.join(tmp, "counts.txt"), dtype=np.int64)
        first = cnt[cnt[:, 2] > 0][0, 0]  # input time of the first speech out
        # Output sample j was available at input time avail[j].
        avail = np.repeat(cnt[:, 0], np.diff(np.concatenate([[0], cnt[:, 2]])))
        # Line the output stream up with the input by content.
        yy = np.concatenate([np.zeros(first, np.float32), y])
        shift, corr = content_shift(x, yy)  # yy[j + shift] is x[j]
        j = np.arange(len(y))
        src = j + first - shift  # input sample that output sample j reproduces
        wait = (avail - src)[len(y) // 10:]  # skip the start
        mid = cnt[len(cnt) // 2:]
        steps = np.diff(mid[:, 2])
        steps = steps[steps > 0]
        print("block %5.1f ms | first speech out after %.2f s | "
              "latency %3.0f ms if played without gaps "
              "(%3.0f ms for the earliest sample of each burst) | "
              "speech arrives %d samples at a time | match %.2f" %
              (block / 16, first / 16000, wait.max() / 16, wait.min() / 16,
               int(np.median(steps)), corr))


if __name__ == "__main__":
    main()
