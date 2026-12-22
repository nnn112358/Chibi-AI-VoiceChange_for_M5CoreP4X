# Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
# Author: @nnn112358 (https://github.com/nnn112358)
# SPDX-License-Identifier: Apache-2.0
"""Q4_1 per-row の器（4 ビット）に、2〜16 段階で丸めた重みを入れる。

段階を減らすほど rANS で小さくなる。実機の計算カーネルは 4 ビットのままなので変わらない。
"""
import numpy as np

MANTISSA_BITS = 11  # 残す仮数部。相対誤差は最大 2^-12 で、3〜4 ビットの丸めに比べて無視できる


def align16(n: int) -> int:
    return (n + 15) & ~15


def round_mantissa(x: np.ndarray, bits: int = MANTISSA_BITS) -> np.ndarray:
    """float32 の仮数部の下位を 0 にする（圧縮のため）"""
    m, e = np.frexp(np.asarray(x, dtype=np.float64))
    return np.ldexp(np.rint(m * (1 << (bits + 1))) / (1 << (bits + 1)), e).astype(np.float32)


def pack_q4_row(w: np.ndarray, levels: int) -> tuple[np.ndarray, np.ndarray, int, int, int]:
    """2D float32 [N, K] → uint8[N_pad/16, K_pad/2, 16] + float32[2, N_pad]（倍率, 最小値）。

    行ごとに、二乗誤差が最小になるところまで範囲を縮めてから丸める（外れ値は端に張り付く）。
    """
    assert w.ndim == 2 and 2 <= levels <= 16
    n, k = w.shape
    n_pad, k_pad = align16(n), align16(k)
    wp = np.zeros((n_pad, k_pad), dtype=np.float32)
    wp[:n, :k] = w
    lo, hi = wp.min(axis=1), wp.max(axis=1)
    lo[n:] = hi[n:] = 0.0
    top = levels - 1

    def codes(mn, sc):
        safe = np.where(sc > 0, sc, 1.0)[:, None]
        return np.where(sc[:, None] > 0, np.clip(np.rint((wp - mn[:, None]) / safe), 0, top), 0)

    best = np.full(n_pad, np.inf)
    mn_b, sc_b = np.zeros(n_pad, np.float32), np.zeros(n_pad, np.float32)
    for c in np.arange(1.0, 0.44, -0.05):
        mn = round_mantissa(lo * c)
        sc = round_mantissa((hi - lo) * c / top)
        err = ((codes(mn, sc) * sc[:, None] + mn[:, None] - wp) ** 2)[:, :k].sum(axis=1)
        better = err < best
        best[better], mn_b[better], sc_b[better] = err[better], mn[better], sc[better]
    q = codes(mn_b, sc_b).astype(np.uint8).reshape(n_pad // 16, 16, k_pad // 2, 2)
    packed = np.ascontiguousarray((q[..., 0] | (q[..., 1] << 4)).transpose(0, 2, 1))
    return packed, np.concatenate([sc_b, mn_b]).astype(np.float32), n_pad, k_pad, k_pad
