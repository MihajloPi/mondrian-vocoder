"""Mondrian sample-level modem: symbols <-> real 8 kHz audio for an SSB radio.

tx():      OFDM symbols -> audio (cyclic prefix, raised-cosine symbol edges)
acquire(): find frame timing and frequency offset from the pilots
rx():      audio -> symbols, ready for waveform.receive()
hf_channel(): Watterson two-path fading, frequency offset, noise

numpy only; offline (whole buffer) for now.
"""
import numpy as np
import torch

from . import waveform

FS, NFFT, NCP, NSYM = waveform.FS, waveform.NFFT, waveform.NCP, waveform.NSYM
K0, NC, NF = waveform.K0, waveform.NC, waveform.NF
NWIN = 4  # raised-cosine edge, samples (0.5 ms), taken from the prefix
TX_TAPS = 71  # transmit band-pass filter length
TX_EDGES = (235.0, 2765.0)  # its -6 dB points, Hz
FRAME = NF * NSYM  # 960 samples = 120 ms
ADV = 4  # FFT window starts this many samples early (0.5 ms)
KAPPA = (NFFT /
         NC) / waveform.DF  # correlation peak shift, samples per Hz of offset


def _sym_time(X):
    """(L, NC) carriers -> (L, NFFT) complex time samples, rms 1 per symbol
    when mean |X|^2 = 1."""
    F = np.zeros((X.shape[0], NFFT), np.complex128)
    F[:, K0:K0 + NC] = X
    return np.fft.ifft(F, axis=1) * (NFFT / np.sqrt(NC))


def tx_filter(taps=TX_TAPS, edges=TX_EDGES, beta=2.4):
    """Linear-phase band-pass (Kaiser windowed sinc). It removes the OFDM
    side lobes so the occupied bandwidth stays inside 2.8 kHz; its ringing
    only reaches the few carriers next to the band edges."""
    n = np.arange(taps) - (taps - 1) / 2

    def lowpass(fc):
        return 2 * fc / FS * np.sinc(2 * fc / FS * n)

    return (lowpass(edges[1]) - lowpass(edges[0])) * np.kaiser(taps, beta)


def tx(S, filt=True):
    """S: (L, NC) complex symbols (pilots included). Returns the complex
    envelope at 8 kHz, unit power. The audio sent to the radio is its real
    part; its magnitude is the RF envelope of the SSB signal."""
    S = np.asarray(S)
    L = S.shape[0]
    x = _sym_time(S)
    ext = np.concatenate([x[:, -NCP:], x, x[:, :NWIN]],
                         1)  # prefix, body, suffix
    ramp = 0.5 - 0.5 * np.cos(np.pi * (np.arange(NWIN) + 0.5) / NWIN)
    ext[:, :NWIN] *= ramp
    ext[:, -NWIN:] *= ramp[::-1]
    out = np.zeros(L * NSYM + NWIN, np.complex128)
    for l in range(L):
        out[l * NSYM:l * NSYM + NSYM + NWIN] += ext[l]
    if filt:
        out = np.convolve(out,
                          tx_filter())  # adds (TX_TAPS-1)/2 samples of delay
    return out


def analytic(y):
    """Real audio -> complex signal with only the positive frequencies."""
    n = len(y)
    Y = np.fft.fft(y)
    h = np.zeros(n)
    h[0] = 1
    h[1:(n + 1) // 2] = 2
    if n % 2 == 0:
        h[n // 2] = 1
    return np.fft.ifft(Y * h)


def _pilot_time(root):
    return _sym_time(waveform.pilot(root).numpy()[None])[0]


def acquire(ya, max_frames=16):
    """ya: analytic signal. Returns (t0, fo, quality): t0 is the sample index
    where an even frame starts (first sample of its pilot's prefix), fo the
    frequency offset in Hz. quality is peak over mean of the pilot metric."""
    period = 2 * FRAME
    n = min(len(ya) - NFFT, max_frames * FRAME) // period * period
    seg = ya[:n + NFFT]
    M = []
    for root in (1, -1):
        p = _pilot_time(root)
        c = np.abs(np.correlate(seg, p, "valid")[:n])**2
        M.append(c.reshape(-1, period).sum(0))
    # Joint search: the root +1 pilot starts each even frame, the root -1
    # pilot each odd frame, one frame later. A frequency offset f moves the
    # two peaks by +-KAPPA*f samples. Earliest strong path wins.
    # The score multiplies the two metrics, so that with multipath only the
    # shift that lines up every path wins.
    tau = np.arange(period)
    best = None
    for d in range(-14, 15):  # +-14 samples = +-100 Hz
        a, b = M[0][(tau - d) % period], M[1][(tau + FRAME + d) % period]
        score = float(np.dot(a, b))
        if best is None or score > best[0]:
            best = (score, d, a + b)
    _, d, m = best
    i = int(np.argmax(m))
    peak = m[i]
    # Step back to the earliest path within 4.5 ms that is still strong.
    for back in range(36, 0, -1):
        if m[(i - back) % period] > 0.35 * peak:
            i = (i - back) % period
            break
    t0 = (i - NCP) % period
    fo = d / KAPPA
    quality = float(peak / (np.mean(M[0]) + np.mean(M[1])))
    # Fine frequency from the cyclic prefix: every symbol repeats its last
    # 4 ms, 20 ms apart. Unambiguous to +-25 Hz around the coarse value.
    k = np.arange(len(ya))
    yc = ya * np.exp(-2j * np.pi * fo * k / FS)
    acc = 0j
    first = t0 % NSYM
    for s in range(first, len(yc) - NSYM, NSYM):
        a = yc[s + NWIN:s + NCP]
        acc += np.vdot(a, yc[s + NWIN + NFFT:s + NCP + NFFT])
    fo += np.angle(acc) / (2 * np.pi * NFFT / FS)
    return t0, fo, quality


def acquire_all(ya, chunk=16):
    """Acquire on successive chunks and combine: with fading the first path
    can be missing from any one chunk, so take the earliest timing among the
    chunks that agree with the consensus, and the median frequency."""
    period = 2 * FRAME
    step = chunk * FRAME
    res = [
        acquire(ya[o:o + step + NFFT + period], chunk) + (o,)
        for o in range(0, max(1,
                              len(ya) - step - period), step)
    ] or [acquire(ya) + (0,)]
    q = np.array([r[2] for r in res])
    good = [r for r in res if r[2] >= 0.5 * np.median(q)]
    t = np.array([(r[0] + r[3]) % period for r in good
                 ])  # chunks start on frame multiples
    ref = np.median(np.unwrap(t * 2 * np.pi / period) * period /
                    (2 * np.pi)) % period
    d = (t - ref + period / 2) % period - period / 2  # offsets from consensus
    near = np.abs(d) <= 40  # within 5 ms
    t0 = int(round(ref + d[near].min())) % period
    fo = float(np.median([r[1] for r, n in zip(good, near) if n]))
    return t0, fo, float(np.median(q))


def rx(y, t0=None, fo=None):
    """y: real audio at 8 kHz. Returns (Y, info): Y is (n_frames*5 + 1, NC)
    symbols starting at an even frame, as waveform.receive() expects."""
    ya = analytic(np.asarray(y, np.float64))
    q = None
    if t0 is None:
        t0, fo, q = acquire_all(ya)
    k = np.arange(len(ya))
    yc = ya * np.exp(-2j * np.pi * fo * k / FS)
    start = t0 + NCP - ADV
    if start < 0:
        start += 2 * FRAME
    nsym = (len(yc) - start - NFFT) // NSYM + 1
    nfr = (nsym - 1) // NF
    nsym = nfr * NF + 1
    idx = start + NSYM * np.arange(nsym)[:, None] + np.arange(NFFT)[None]
    Y = np.fft.fft(yc[idx], axis=1)[:, K0:K0 + NC] * (np.sqrt(NC) / NFFT)
    return Y, {
        "t0": int(t0),
        "fo": float(fo),
        "quality": q,
        "start": int(start),
        "frames": int(nfr)
    }


def hf_channel(x,
               snr3k_db,
               doppler_hz=0.0,
               delay_ms=0.0,
               fo_hz=0.0,
               seed=0,
               two_path=None):
    """x: complex envelope or real audio at 8 kHz. Watterson model: two
    equal-power paths `delay_ms` apart, each with Gaussian Doppler spread
    `doppler_hz` (two sigma). doppler_hz = 0 gives a static channel (one
    path unless two_path=True). Noise is set against the mean signal power:
    snr3k_db is S/N in a 3 kHz bandwidth. Returns real audio."""
    rng = np.random.default_rng(seed)
    xa = analytic(np.real(x)) if np.isrealobj(x) else np.asarray(x)
    n = len(xa)
    psig = np.mean(np.real(xa)**2)
    d = int(round(delay_ms * 1e-3 * FS))

    def gain():
        if doppler_hz <= 0:
            return np.ones(n)
        m = n // 80 + 8  # 100 Hz gain rate
        f = np.fft.fftfreq(4 * m, d=80 / FS)
        w = np.exp(-f**2 / (2 * (doppler_hz / 2)**2))
        z = (rng.standard_normal(4 * m) +
             1j * rng.standard_normal(4 * m)) * np.sqrt(0.5)
        g = np.fft.ifft(z * np.sqrt(w)) * 4 * m / np.sqrt(w.sum())
        t = np.arange(n) / 80.0
        return np.interp(t, np.arange(m), g[:m].real) + 1j * np.interp(
            t, np.arange(m), g[:m].imag)

    if doppler_hz > 0 or two_path:
        y = gain() * xa * np.sqrt(0.5)
        y[d:] += (gain() * xa)[:n - d] * np.sqrt(0.5)
    else:
        y = xa.copy()
    y = y * np.exp(2j * np.pi * (fo_hz * np.arange(n) / FS + rng.random()))
    pn = psig / 10**(snr3k_db / 10) * (FS / 2) / 3000.0
    return np.real(y) + rng.standard_normal(n) * np.sqrt(pn)


def receive(y, t0=None, fo=None):
    """Audio -> (Z, csi, llr, info) via waveform.receive()."""
    Y, info = rx(y, t0, fo)
    Yt = torch.from_numpy(Y.astype(np.complex64))[None]
    Z, csi, llr = waveform.receive(Yt)
    return Z[0], csi[0], llr[0], info
