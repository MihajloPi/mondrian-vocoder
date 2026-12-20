"""Station identification on the slow data channel.

One ID block is 120 channel bits = 40 modem frames = 4.8 s, repeated for as
long as the transmission lasts:

  43 information bits: callsign (28) + 4-character grid locator (15)
  11 CRC bits
  rate 1/2, constraint length 7 convolutional code, tail-biting -> 108 bits
  12-bit sync word
  all 120 bits interleaved, so a fade is spread over the block

The receiver adds up soft bits from every repeat it hears, so the callsign
keeps decoding well below the SNR where voice stops working.
"""
import numpy as np

BLOCK = 120
NINFO, NCRC = 43, 11
SYNC = np.array([1, 1, 1, 0, 0, 0, 1, 0, 0, 1, 0, 1], np.int8)      # low autocorrelation
POLYS = (0o133, 0o171)
K = 7
CRC_POLY = 0x385                                                    # x^11 + x^9 + x^8 + x^7 + x^2 + 1
PERM = (np.arange(BLOCK) * 49) % BLOCK                              # 49 is coprime with 120

A1 = " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"
A2 = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"
A3 = "0123456789"
A4 = " ABCDEFGHIJKLMNOPQRSTUVWXYZ"


def pack_call(call):
    """Standard callsign (up to 2 prefix characters, a digit, up to 3
    suffix letters) -> 28-bit integer."""
    c = call.upper().strip()
    if len(c) >= 3 and c[2].isdigit():
        pass
    elif len(c) >= 2 and c[1].isdigit():
        c = " " + c
    else:
        raise ValueError(f"not a standard callsign: {call}")
    c = c.ljust(6)
    if len(c) != 6:
        raise ValueError(f"callsign too long: {call}")
    try:
        n = A1.index(c[0])
        n = n * 36 + A2.index(c[1])
        n = n * 10 + A3.index(c[2])
        for ch in c[3:]:
            n = n * 27 + A4.index(ch)
    except ValueError:
        raise ValueError(f"not a standard callsign: {call}") from None
    return n


def unpack_call(n):
    s = ""
    for _ in range(3):
        s = A4[n % 27] + s
        n //= 27
    s = A3[n % 10] + s
    n //= 10
    s = A2[n % 36] + s
    n //= 36
    if n >= len(A1):
        return None
    return (A1[n] + s).strip()


def pack_grid(grid):
    g = grid.upper().strip()
    if not g:
        return 32400                       # "no grid"
    return ((ord(g[0]) - 65) * 18 + (ord(g[1]) - 65)) * 100 + int(g[2:4])


def unpack_grid(n):
    if n >= 32400:
        return ""
    return chr(65 + n // 1800) + chr(65 + n // 100 % 18) + f"{n % 100:02d}"


def _bits(n, width):
    return np.array([(n >> (width - 1 - i)) & 1 for i in range(width)], np.int8)


def _int(bits):
    n = 0
    for b in bits:
        n = (n << 1) | int(b)
    return n


def crc(bits):
    r = 0
    for b in bits:
        r ^= int(b) << (NCRC - 1)
        r = ((r << 1) ^ CRC_POLY) if r & (1 << (NCRC - 1)) else (r << 1)
        r &= (1 << NCRC) - 1
    return _bits(r ^ 0x5A5, NCRC)       # so that all zeros (idle) is not a valid block


def _conv(bits):
    """Tail-biting rate 1/2 encoder."""
    n = len(bits)
    state = 0
    for b in bits[-(K - 1):]:
        state = ((state << 1) | int(b)) & 0x3F
    out = np.zeros(2 * n, np.int8)
    for i, b in enumerate(bits):
        reg = (state << 1) | int(b)
        out[2 * i] = bin(reg & POLYS[0]).count("1") & 1
        out[2 * i + 1] = bin(reg & POLYS[1]).count("1") & 1
        state = reg & 0x3F
    return out


def encode(call, grid=""):
    """-> 120 channel symbols in +-1, in transmit order (3 per modem frame)."""
    info = np.concatenate([_bits(pack_call(call), 28), _bits(pack_grid(grid), 15)])
    cw = np.concatenate([SYNC, _conv(np.concatenate([info, crc(info)]))])
    tx = np.zeros(BLOCK, np.int8)
    tx[PERM] = cw
    return 1.0 - 2.0 * tx                  # bit 0 -> +1, bit 1 -> -1


_NEXT = np.array([[((s << 1) | b) & 0x3F for b in (0, 1)] for s in range(64)])
_OUT = np.array([[[bin(((s << 1) | b) & p).count("1") & 1 for p in POLYS] for b in (0, 1)] for s in range(64)])


def _viterbi_tb(llr, wraps=3):
    """Tail-biting Viterbi: run around the block a few times and keep the
    middle pass. llr > 0 means bit 0."""
    n = len(llr) // 2
    l = np.tile(llr.reshape(n, 2), (wraps, 1))
    metric = np.zeros(64)
    back = np.zeros((wraps * n, 64), np.int8)
    sgn = 1.0 - 2.0 * _OUT                                   # (64, 2, 2) expected signs
    for t in range(wraps * n):
        bm = sgn[:, :, 0] * l[t, 0] + sgn[:, :, 1] * l[t, 1]   # (state, input)
        cand = metric[:, None] + bm
        new = np.full(64, -1e18)
        for b in (0, 1):
            ns = _NEXT[:, b]
            # each next state has exactly two predecessors
            for s in range(64):
                if cand[s, b] > new[ns[s]]:
                    new[ns[s]] = cand[s, b]
                    back[t, ns[s]] = s
        metric = new - new.max()
    s = int(np.argmax(metric))
    bits = np.zeros(wraps * n, np.int8)
    for t in range(wraps * n - 1, -1, -1):
        bits[t] = s & 1
        s = back[t, s]
    mid = (wraps // 2) * n
    return bits[mid:mid + n]


class Receiver:
    """Feed soft bits frame by frame (llr > 0 means +1 was sent). It keeps a
    running sum per block position and tries to decode after each block."""

    def __init__(self):
        self.acc = np.zeros(BLOCK)
        self.n = 0
        self.best = None

    def push(self, llr):
        """llr: array of soft bits in receive order. Returns (call, grid)
        once a block passes the CRC, else None."""
        for v in np.asarray(llr, float).ravel():
            self.acc[self.n % BLOCK] += v
            self.n += 1
        return self.decode() if self.n >= BLOCK else None

    def decode(self):
        sync = 1.0 - 2.0 * SYNC
        # Block alignment is unknown: try every 3-bit (one frame) rotation,
        # best sync correlation first.
        cands = []
        for r in range(0, BLOCK, 3):
            cw = np.roll(self.acc, -r)[PERM]
            cands.append((float(np.dot(cw[:12], sync)), r))
        for _, r in sorted(cands, reverse=True)[:6]:
            cw = np.roll(self.acc, -r)[PERM]
            bits = _viterbi_tb(cw[12:])
            if np.array_equal(crc(bits[:NINFO]), bits[NINFO:]):
                call = unpack_call(_int(bits[:28]))
                if call:
                    self.best = (call, unpack_grid(_int(bits[28:43])))
                    return self.best
        return None
