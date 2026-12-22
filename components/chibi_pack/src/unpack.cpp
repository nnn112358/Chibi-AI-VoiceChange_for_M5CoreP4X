// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "chibi_pack/chibi_pack.h"

#include <cstring>

#ifdef ESP_PLATFORM
#include <miniz.h>
#else
#include <zlib.h>
#endif

namespace chibi_pack {

namespace {

inline uint16_t rd16(const uint8_t *p) {
    uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}
inline uint32_t rd32(const uint8_t *p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

// out[0], out[stride], out[2 * stride], ... に n 記号を書く。読んだバイト数を返す（失敗は 0）
size_t rans_decode(const uint8_t *in, size_t size, uint8_t *out, size_t n, size_t stride, uint32_t *table) {
    if (size < 2) return 0;
    const size_t used = rd16(in);
    size_t pos = 2 + used * 4;
    if (used == 0 || used > 256 || pos + 8 > size) return 0;
    uint32_t cum = 0;
    for (size_t i = 0; i < used; i++) {
        const uint8_t sym = in[2 + i * 4];
        const uint32_t freq = rd16(in + 4 + i * 4);
        if (freq == 0 || cum + freq > (1u << PROB_BITS)) return 0;
        for (uint32_t k = 0; k < freq; k++) table[cum + k] = ((freq - 1) << 20) | (k << 8) | sym;
        cum += freq;
    }
    if (cum != (1u << PROB_BITS)) return 0;

    uint32_t a = rd32(in + pos), b = rd32(in + pos + 4);
    pos += 8;
    constexpr uint32_t MASK = (1u << PROB_BITS) - 1;
    auto step = [&](uint32_t &x) -> uint8_t {
        const uint32_t e = table[x & MASK];
        x = ((e >> 20) + 1) * (x >> PROB_BITS) + ((e >> 8) & MASK);
        return (uint8_t)e;
    };
    size_t i = 0;
    // 1 記号で読むのは最大 2 バイト: 残りが十分ある間は範囲検査を省く
    for (; i + 2 <= n && pos + 4 <= size; i += 2) {
        out[0] = step(a);
        if (a < 65536u) { a = (a << 16) | rd16(in + pos); pos += 2; }
        out[stride] = step(b);
        if (b < 65536u) { b = (b << 16) | rd16(in + pos); pos += 2; }
        out += 2 * stride;
    }
    for (; i < n; i++) {
        uint32_t &x = (i & 1) ? b : a;
        *out = step(x);
        out += stride;
        if (x < 65536u) {
            if (pos + 2 > size) return 0;
            x = (x << 16) | rd16(in + pos);
            pos += 2;
        }
    }
    return a == 65536u && b == 65536u ? pos : 0;  // 符号化の初期状態に戻れば正しい
}

bool inflate_section(const uint8_t *in, size_t size, uint8_t *out, size_t n, void *work) {
#ifdef ESP_PLATFORM
    auto *d = static_cast<tinfl_decompressor *>(work);
    tinfl_init(d);
    size_t in_n = size, out_n = n;
    const tinfl_status s = tinfl_decompress(d, in, &in_n, out, out, &out_n,
                                            TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    return s == TINFL_STATUS_DONE && out_n == n;
#else
    (void)work;
    uLongf out_n = n;
    return uncompress(out, &out_n, in, size) == Z_OK && out_n == n;
#endif
}

}  // namespace

size_t inflator_bytes() {
#ifdef ESP_PLATFORM
    return sizeof(tinfl_decompressor);
#else
    return 0;
#endif
}

bool unpack(const uint8_t *comp, size_t size, uint8_t *out, size_t out_size, const Workspace &ws) {
    if (size < 4) return false;
    const uint32_t count = rd32(comp);
    if (count > (size - 4) / sizeof(SectionHeader)) return false;
    size_t pos = 4 + (size_t)count * sizeof(SectionHeader), done = 0;
    for (uint32_t i = 0; i < count; i++) {
        SectionHeader h;
        std::memcpy(&h, comp + 4 + i * sizeof(h), sizeof(h));
        if (h.comp_size > size - pos || h.raw_size > out_size - done) return false;
        const uint8_t *in = comp + pos;
        uint8_t *o = out + done;
        switch (h.method) {
            case RAW:
                if (h.comp_size != h.raw_size) return false;
                std::memcpy(o, in, h.raw_size);
                break;
            case ZLIB:
                if (!inflate_section(in, h.comp_size, o, h.raw_size, ws.inflator)) return false;
                break;
            case RANS:
                if (rans_decode(in, h.comp_size, o, h.raw_size, 1, ws.table) != h.comp_size) return false;
                break;
            case PLANES4:
            case PLANES2: {
                const size_t planes = h.method == PLANES4 ? 4 : 2;
                if (h.raw_size % planes) return false;
                size_t at = 0;
                for (size_t p = 0; p < planes; p++) {
                    const size_t r = rans_decode(in + at, h.comp_size - at, o + p, h.raw_size / planes, planes, ws.table);
                    if (!r) return false;
                    at += r;
                }
                if (at != h.comp_size) return false;
                break;
            }
            default:
                return false;
        }
        pos += h.comp_size;
        done += h.raw_size;
    }
    return pos == size && done == out_size;
}

uint32_t crc32(const uint8_t *data, size_t len) {
    static uint32_t t[4][256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1u));
            t[0][i] = c;
        }
        for (uint32_t i = 0; i < 256; i++)
            for (int k = 1; k < 4; k++) t[k][i] = (t[k - 1][i] >> 8) ^ t[0][t[k - 1][i] & 255];
        ready = true;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (; len >= 4; len -= 4, data += 4) {
        c ^= rd32(data);
        c = t[3][c & 255] ^ t[2][(c >> 8) & 255] ^ t[1][(c >> 16) & 255] ^ t[0][c >> 24];
    }
    for (; len; len--) c = (c >> 8) ^ t[0][(c ^ *data++) & 255];
    return ~c;
}

}  // namespace chibi_pack
