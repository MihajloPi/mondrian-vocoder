"""Mondrian waveform: numerology, framing, PAPR shaping, receiver.

Everything here works on OFDM symbols in the frequency domain (one complex
value per carrier per symbol). The
sample-level modem (cyclic prefix, windowing, sync) is in modem.py and uses
the same constants and the same estimator.

Numerology (8 kHz modem sample rate):
  carrier spacing 50 Hz, 47 carriers on 350..2650 Hz (2.35 kHz span)
  symbol = 20 ms + 4 ms cyclic prefix = 24 ms
  frame  = 1 pilot symbol + 4 data symbols = 120 ms
  each data symbol carries one 30 ms voice latent (44 carriers) and 3 slow
  data slots; 3 data bits per frame = 25 bit/s, each bit sent 4 times on
  different carriers and symbols.
"""
import functools
import math

import torch

FS = 8000
NFFT = 160
NCP = 32
NSYM = NFFT + NCP  # 192 samples = 24 ms
DF = FS / NFFT  # 50 Hz
K0 = 7  # first carrier bin (350 Hz)
NC = 47  # carriers (prime: Zadoff-Chu pilot)
ND = 4  # data symbols per frame
NF = ND + 1  # symbols per frame
NSLOT = 3  # slow-data slots per data symbol
NV = NC - NSLOT  # voice carriers per data symbol (44)
NBITS = 3  # slow-data bits per frame
OS = 4  # oversampling used when clipping
CLIP_DB = 1.0  # envelope clip level above RMS
CLIP_ITERS = 4  # clip-and-filter passes
# Es/N0 per carrier = SNR(3 kHz) * 3000 Hz * 20 ms / NC
SNR3K_TO_ESN0 = 3000.0 * (NFFT / FS) / NC

SLOTS = [[5 + 3 * j + 15 * i for i in range(NSLOT)] for j in range(ND)]
VOICE = [[k for k in range(NC) if k not in SLOTS[j]] for j in range(ND)]


def _cis(x):
    return torch.complex(torch.cos(x), torch.sin(x))


def pilot(root=1):
    """Zadoff-Chu sequence, length 47: flat spectrum, low PAPR. Root +1 and
    root -1 are chirps in opposite directions."""
    k = torch.arange(NC, dtype=torch.float64)
    ph = -root * math.pi * k * (k + 1) / NC
    return torch.polar(torch.ones(NC, dtype=torch.float64),
                       ph).to(torch.complex64)


def pilots(n, start=0):
    """(n, NC) pilot symbols for frames start, start+1, ...: even frames use
    root +1, odd frames root -1. A frequency offset moves the correlation
    peaks of the two in opposite directions, which lets the receiver tell a
    frequency error from a timing error."""
    odd = ((torch.arange(n) + start) % 2 == 1)[:, None]
    return torch.where(odd, pilot(-1)[None], pilot(1)[None])


def end_marker():
    """Symbol sent twice after the closing pilot (Zadoff-Chu root 2): tells
    receivers the transmission is over so they mute at once."""
    return pilot(2)


def carrier_freqs():
    return (K0 + torch.arange(NC, dtype=torch.float32)) * DF


def assemble(v, bits):
    """v: (B, T, NV) complex voice symbols, T a multiple of 4.
    bits: (B, T/4, NBITS) in +-1. Returns (B, T, NC) data symbols."""
    B, T, _ = v.shape
    v = v / _rms(v)  # fixed voice power, so the data slots keep their share
    X = torch.zeros(B, T, NC, dtype=v.dtype, device=v.device)
    for j in range(ND):
        X[:, j::ND, VOICE[j]] = v[:, j::ND]
        for i in range(NSLOT):
            X[:, j::ND, SLOTS[j][i]] = bits[:, :, (i + j) % NBITS].to(v.dtype)
    return X


def split(Z):
    """Inverse of assemble for any per-carrier tensor (B, T, NC).
    Returns voice (B, T, NV) and slots (B, T/4, ND, NSLOT) ordered by bit."""
    B, T = Z.shape[:2]
    v = torch.stack([Z[:, j::ND][..., VOICE[j]] for j in range(ND)],
                    2).reshape(B, T, NV)
    s = torch.stack([
        torch.stack(
            [Z[:, j::ND, SLOTS[j][(b - j) % NSLOT]]
             for b in range(NBITS)], -1)
        for j in range(ND)
    ], 2)
    return v, s


def _rms(X):
    return (X.real**2 + X.imag**2).mean(-1, keepdim=True).clamp_min(1e-9).sqrt()


def to_time(X, os=OS):
    """(.., NC) carriers -> (.., os*NFFT) complex envelope.

    The envelope has rms 1 if mean|X|^2 = 1.
    """
    F = torch.zeros(*X.shape[:-1], os * NFFT, dtype=X.dtype, device=X.device)
    F[..., K0:K0 + NC] = X
    return torch.fft.ifft(F) * (os * NFFT / math.sqrt(NC))


def from_time(x, os=OS):
    return torch.fft.fft(x)[..., K0:K0 + NC] * (math.sqrt(NC) / (os * NFFT))


def shape(X, clip_db=CLIP_DB, iters=CLIP_ITERS):
    """Unit power per symbol, then clip the envelope and remove the splatter
    (clip in time, keep only our carriers), repeated. The same routine runs
    in the transmitter.
    A lower clip level gives a lower peak-to-average ratio (more average
    power from a peak-limited transmitter) and more distortion of the symbols:
    1 dB -> about 2.9 dB PAPR, 3 dB -> about 4 dB, 6 dB -> about 6 dB.
    Returns shaped symbols and the PAPR in dB of each symbol."""
    X = X / _rms(X)
    A = 10**(clip_db / 20
            )  # a number, or a tensor (B, 1, 1): one level per signal
    for _ in range(iters):
        x = to_time(X)
        mag = x.abs().clamp_min(1e-9)
        x = x * (A / mag).clamp(max=1.0)
        X = from_time(x)
        X = X / _rms(X)
    with torch.no_grad():
        p = to_time(X).abs()**2
        papr = 10 * torch.log10(p.amax(-1) / p.mean(-1))
    return X, papr


def insert_pilots(X):
    """(B, T, NC) data symbols -> (B, T/4*5 + 1, NC) with a pilot before each
    group of 4 and one closing pilot."""
    B, T, _ = X.shape
    F = T // ND
    P = pilots(F + 1).to(X.device).expand(B, F + 1, NC)
    S = torch.cat([P[:, :F, None], X.reshape(B, F, ND, NC)],
                  2).reshape(B, -1, NC)
    return torch.cat([S, P[:, F:]], 1)


# --------------------------------------------------------------- receiver


def smoother(max_delay=5.25e-3, min_delay=-1.0e-3, esn0_db=6.0):
    """Wiener filter across carriers for a pilot channel estimate: assumes the
    delay profile is uniform on [min_delay, max_delay]."""
    k = torch.arange(NC, dtype=torch.float64)
    d = (k[:, None] - k[None, :]) * DF
    span, mid = max_delay - min_delay, (max_delay + min_delay) / 2
    R = torch.sinc(d * span) * torch.exp(-2j * math.pi * d * mid)
    W = R @ torch.linalg.inv(R +
                             10**(-esn0_db / 10) * torch.eye(NC, dtype=R.dtype))
    return W.to(torch.complex64)


_BANK_DB = (0.0, 8.0, 16.0, 26.0)


@functools.lru_cache(maxsize=None)
def _bank():
    """The smoothers, one per entry of _BANK_DB, made on first use."""
    return torch.stack([smoother(esn0_db=d) for d in _BANK_DB])


def estimate(Yp, start=0):
    """Yp: (B, F+1, NC) received pilot symbols. Returns the smoothed channel
    estimate at each pilot and a noise variance estimate (B,). The smoother
    is picked per signal from a small bank according to the measured SNR."""
    bank = _bank()
    Hls = Yp * pilots(Yp.shape[1], start).conj()
    W0 = bank[1]
    res = Hls - Hls @ W0.T
    lost = 1 - (W0.diagonal().real.sum() / NC)
    s2 = ((res.real**2 + res.imag**2).mean((1, 2)) / lost).clamp_min(1e-6)
    sig = (Hls.real**2 + Hls.imag**2).mean((1, 2))
    snr_db = 10 * torch.log10(((sig - s2) / s2).clamp_min(1e-3))
    idx = torch.bucketize(snr_db, torch.tensor([4.0, 12.0, 21.0]))
    Hs = torch.einsum('bpk,bjk->bpj', Hls, bank[idx])
    return Hs, s2


def interpolate(Hp):
    """Pilot estimates (B, F+1, NC) -> data symbol estimates (B, F, ND, NC).
    Linear in time after taking out the common phase rotation between the
    two pilots, so a small frequency offset costs nothing."""
    a, b = Hp[:, :-1, None], Hp[:, 1:, None]
    rot = (b * a.conj()).sum(-1, keepdim=True)
    phi = torch.atan2(rot.imag, rot.real)
    w = (torch.arange(1, NF, dtype=torch.float32) / NF)[None, None, :, None]
    return a * _cis(phi * w) * (1 - w) + b * _cis(-phi * (1 - w)) * w


def receive(Y, start=0):
    """Y: (B, F*5 + 1, NC) received symbols. Returns per data symbol:
    Z (B, T, NC) MMSE-equalized symbols, csi (B, T, NC) log10 SNR estimate,
    and llr (B, F, NBITS) soft slow-data bits."""
    B = Y.shape[0]
    F = (Y.shape[1] - 1) // NF
    Yp = Y[:, ::NF]
    Yd = Y[:, :F * NF].reshape(B, F, NF, NC)[:, :, 1:]
    Hp, s2 = estimate(Yp, start)
    Hd = interpolate(Hp)
    s2 = s2[:, None, None, None]
    p = Hd.real**2 + Hd.imag**2
    Z = (Yd * Hd.conj() / (p + s2)).reshape(B, F * ND, NC)
    snr = (p / s2).reshape(B, F * ND, NC)
    csi = torch.log10(snr.clamp(1e-2, 1e4))
    _, sl = split((Yd * Hd.conj() / s2).reshape(B, F * ND, NC).real)
    return Z, csi, sl.sum(2)
