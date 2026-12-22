#!/usr/bin/env python3
"""Mondrian from Python, through the shared library and ctypes.

Build the shared library first:
    cmake -B build -DMONDRIAN_SHARED=ON && cmake --build build --config Release
which gives build/lib/libmondrian.so (Linux), build/lib/libmondrian.dylib
(macOS) or build/bin/mondrian.dll (Windows; libmondrian.dll with MinGW).

Then, on a 16 kHz 16-bit mono WAV file:
    python examples/mondrian_ctypes.py LIBRARY weights/mondrian.bin \
        examples/speech.wav out.wav

It sends the speech through the transmitter and straight into the receiver,
and writes what the receiver decodes. Needs NumPy.
"""
import ctypes as C
import sys
import wave

import numpy as np

SPEECH_RATE, MODEM_RATE = 16000, 8000
SCOPE_POINTS, CARRIERS = 188, 47


class Status(C.Structure):
    """MondrianStatus"""
    _fields_ = [("sync", C.c_int), ("snr_db", C.c_float),
                ("freq_offset", C.c_float), ("callsign", C.c_char * 12),
                ("grid", C.c_char * 8)]


class Mondrian:
    """One Mondrian. Use it from one thread at a time."""

    def __init__(self, library, weights):
        lib = self.lib = C.CDLL(library)
        f32 = C.POINTER(C.c_float)
        lib.MondrianOpen.restype, lib.MondrianOpen.argtypes = C.c_void_p, [
            C.c_char_p
        ]
        lib.MondrianClose.argtypes = [C.c_void_p]
        lib.MondrianTxSetId.restype, lib.MondrianTxSetId.argtypes = C.c_int, [
            C.c_void_p, C.c_char_p, C.c_char_p
        ]
        lib.MondrianTxReset.argtypes = [C.c_void_p]
        lib.MondrianTx.restype, lib.MondrianTx.argtypes = C.c_int, [
            C.c_void_p, f32, C.c_int, f32
        ]
        lib.MondrianTxEnd.restype, lib.MondrianTxEnd.argtypes = C.c_int, [
            C.c_void_p, f32
        ]
        lib.MondrianRxReset.argtypes = [C.c_void_p]
        lib.MondrianRx.restype, lib.MondrianRx.argtypes = C.c_int, [
            C.c_void_p, f32, C.c_int, f32
        ]
        lib.MondrianRxStatus.argtypes = [C.c_void_p, C.POINTER(Status)]
        lib.MondrianRxScope.restype, lib.MondrianRxScope.argtypes = C.c_int, [
            C.c_void_p, f32, f32
        ]
        self.m = lib.MondrianOpen(weights.encode())
        if not self.m:
            raise OSError("cannot load the weights " + weights)

    def close(self):
        if self.m:
            self.lib.MondrianClose(self.m)
            self.m = None

    @staticmethod
    def _ptr(a):
        return a.ctypes.data_as(C.POINTER(C.c_float))

    def set_id(self, callsign, grid=""):
        if self.lib.MondrianTxSetId(self.m, callsign.encode(),
                                    grid.encode()) != 0:
            raise ValueError("this callsign cannot be sent: " + callsign)

    def tx_reset(self):
        self.lib.MondrianTxReset(self.m)

    def tx(self, speech):
        """16 kHz float speech -> 8 kHz modem audio."""
        x = np.ascontiguousarray(speech, np.float32)
        out = np.empty(len(x) // 2 + 1024, np.float32)
        n = self.lib.MondrianTx(self.m, self._ptr(x), len(x), self._ptr(out))
        return out[:n]

    def tx_end(self):
        out = np.empty(2048, np.float32)
        return out[:self.lib.MondrianTxEnd(self.m, self._ptr(out))]

    def rx_reset(self):
        self.lib.MondrianRxReset(self.m)

    def rx(self, modem):
        """8 kHz modem audio -> 16 kHz speech.

        Empty while there is no signal.
        """
        x = np.ascontiguousarray(modem, np.float32)
        out = np.empty(2 * len(x) + 19200, np.float32)  # MONDRIAN_RX_MAX_OUT
        n = self.lib.MondrianRx(self.m, self._ptr(x), len(x), self._ptr(out))
        return out[:n]

    def status(self):
        st = Status()
        self.lib.MondrianRxStatus(self.m, C.byref(st))
        return {
            "sync": bool(st.sync),
            "snr_db": st.snr_db,
            "freq_offset": st.freq_offset,
            "callsign": st.callsign.decode(),
            "grid": st.grid.decode()
        }

    def scope(self):
        """Returns (complex symbols of the last frame, per-carrier SNR in dB).

        None while unlocked.
        """
        iq = np.empty(2 * SCOPE_POINTS, np.float32)
        snr = np.empty(CARRIERS, np.float32)
        if not self.lib.MondrianRxScope(self.m, self._ptr(iq), self._ptr(snr)):
            return None
        return iq[0::2] + 1j * iq[1::2], snr


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    library, weights, wav_in, wav_out = sys.argv[1:]
    with wave.open(wav_in) as w:
        assert w.getframerate() == SPEECH_RATE and w.getnchannels(
        ) == 1 and w.getsampwidth() == 2, "need 16 kHz 16-bit mono"
        speech = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(
            np.float32) / 32768

    m = Mondrian(library, weights)
    m.set_id("W1AW", "FN31")
    m.tx_reset()
    heard = []
    for i in range(0, len(speech),
                   320):  # 20 ms at a time, as a live program would
        heard.append(m.rx(m.tx(speech[i:i + 320])))
    heard.append(m.rx(m.tx_end()))
    heard.append(m.rx(np.zeros(MODEM_RATE,
                               np.float32)))  # 1 s of silence after the end
    st = m.status()
    m.close()

    y = np.concatenate(heard)
    with wave.open(wav_out, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SPEECH_RATE)
        w.writeframes((np.clip(y, -1, 1) * 32767).astype(np.int16).tobytes())
    print("in %.2f s, out %.2f s, station %s %s, locked at the end: %s" %
          (len(speech) / SPEECH_RATE, len(y) / SPEECH_RATE, st["callsign"] or
           "(none)", st["grid"], st["sync"]))


if __name__ == "__main__":
    main()
