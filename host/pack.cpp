// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
// 無圧縮の model.bin を区間ごとに圧縮し、1 つの models.bin にまとめる
//   pack asr_raw.bin tts_raw.bin models.bin
// models.bin は model.bin を 16 バイト境界で並べたもの（先頭から順に OuterHeader をたどれば位置がわかる）
#include "chibi_asr/model_format.h"
#include "chibi_pack/chibi_pack.h"

#include <zlib.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <vector>

using namespace chibi_pack;
using Bytes = std::vector<uint8_t>;

namespace {

void put16(Bytes &b, uint16_t v) { b.push_back(v & 255); b.push_back(v >> 8); }
void put32(Bytes &b, uint32_t v) { put16(b, v & 65535); put16(b, v >> 16); }

void rans_encode(const uint8_t *in, size_t n, size_t stride, Bytes &out) {
    constexpr uint32_t TOTAL = 1u << PROB_BITS;
    std::vector<uint64_t> count(256, 0);
    for (size_t i = 0; i < n; i++) count[in[i * stride]]++;
    std::vector<uint32_t> freq(256, 0), cum(257, 0);
    int64_t left = TOTAL;
    for (int s = 0; s < 256; s++) {
        if (!count[s]) continue;
        freq[s] = std::max<uint32_t>(1, (uint32_t)((double)count[s] * TOTAL / n + 0.5));
        left -= freq[s];
    }
    // 端数は、符号長の損が一番小さい記号で合わせる
    while (left != 0) {
        int best = -1;
        double cost = 1e300;
        for (int s = 0; s < 256; s++) {
            if (!count[s] || (left < 0 && freq[s] < 2)) continue;
            const double c = (double)count[s] * (left < 0 ? 1.0 / (freq[s] - 0.5) : -1.0 / (freq[s] + 0.5));
            if (c < cost) { cost = c; best = s; }
        }
        freq[best] += left < 0 ? -1 : 1;
        left += left < 0 ? 1 : -1;
    }
    size_t used = 0;
    for (int s = 0; s < 256; s++) { cum[s + 1] = cum[s] + freq[s]; used += freq[s] != 0; }
    put16(out, (uint16_t)used);
    for (int s = 0; s < 256; s++) if (freq[s]) { out.push_back(s); out.push_back(0); put16(out, freq[s]); }

    uint32_t st[2] = {65536u, 65536u};
    std::vector<uint16_t> words;
    for (size_t i = n; i-- > 0;) {
        uint32_t &x = st[i & 1];
        const uint32_t s = in[i * stride], f = freq[s];
        if ((uint64_t)x >= ((uint64_t)f << (32 - PROB_BITS))) { words.push_back(x & 65535); x >>= 16; }
        x = ((x / f) << PROB_BITS) + (x % f) + cum[s];
    }
    put32(out, st[0]);
    put32(out, st[1]);
    for (size_t i = words.size(); i-- > 0;) put16(out, words[i]);
}

Bytes deflate_section(const uint8_t *in, size_t n) {
    uLongf m = compressBound(n);
    Bytes b(m);
    if (compress2(b.data(), &m, in, n, 9) != Z_OK) throw std::runtime_error("zlib");
    b.resize(m);
    return b;
}

Bytes pack_payload(const Bytes &p) {
    chibi_asr::InnerHeader h;
    std::memcpy(&h, p.data(), sizeof(h));
    std::set<size_t> cuts{0, p.size(), h.config_offset};
    for (uint32_t i = 0; i < h.num_tensors; i++) {
        chibi_asr::TensorRecord r;
        std::memcpy(&r, p.data() + h.toc_offset + i * sizeof(r), sizeof(r));
        cuts.insert(r.data_offset);
        if (r.scale_offset) cuts.insert(r.scale_offset);
    }
    // 小さな区間は、頻度表の分だけ損をするので隣とまとめる
    std::vector<size_t> at;
    for (size_t c : cuts) if (at.empty() || c - at.back() >= 1024 || c == p.size() || c == h.config_offset) at.push_back(c);
    std::vector<SectionHeader> heads;
    Bytes body;
    size_t by[5] = {}, raw[5] = {};
    for (size_t i = 0; i + 1 < at.size(); i++) {
        const uint8_t *in = p.data() + at[i];
        const size_t n = at[i + 1] - at[i];
        Bytes best(in, in + n);
        uint32_t method = RAW;
        auto offer = [&](Bytes b, uint32_t m) { if (b.size() < best.size()) { best = std::move(b); method = m; } };
        offer(deflate_section(in, n), ZLIB);
        Bytes b;
        rans_encode(in, n, 1, b);
        offer(std::move(b), RANS);
        for (size_t planes : {4, 2}) {
            if (n % planes) continue;
            Bytes q;
            for (size_t k = 0; k < planes; k++) rans_encode(in + k, n / planes, planes, q);
            offer(std::move(q), planes == 4 ? PLANES4 : PLANES2);
        }
        heads.push_back({method, (uint32_t)n, (uint32_t)best.size()});
        by[method] += best.size();
        raw[method] += n;
        body.insert(body.end(), best.begin(), best.end());
    }
    const char *names[] = {"raw", "zlib", "rans", "planes4", "planes2"};
    for (int m = 0; m < 5; m++) if (raw[m]) std::printf("    %-8s %9zu -> %9zu\n", names[m], raw[m], by[m]);
    Bytes out;
    put32(out, (uint32_t)heads.size());
    const auto *hp = reinterpret_cast<const uint8_t *>(heads.data());
    out.insert(out.end(), hp, hp + heads.size() * sizeof(SectionHeader));
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

}  // namespace

int main(int argc, char **argv) {
    if (argc < 3) {
        std::fprintf(stderr, "Usage: %s <raw model.bin>... <out.bin>\n", argv[0]);
        return 1;
    }
    try {
        Bytes out;
        for (int i = 1; i < argc - 1; i++) {
            std::ifstream f(argv[i], std::ios::binary);
            Bytes in((std::istreambuf_iterator<char>(f)), {});
            chibi_asr::OuterHeader h;
            if (in.size() < sizeof(h)) throw std::runtime_error(std::string("cannot read ") + argv[i]);
            std::memcpy(&h, in.data(), sizeof(h));
            if (h.flags != 0) throw std::runtime_error("input must be uncompressed (--level 0)");
            const Bytes payload(in.begin() + sizeof(h), in.end());
            const Bytes packed = pack_payload(payload);
            std::vector<uint32_t> table(1u << PROB_BITS);
            Bytes back(payload.size());
            if (!unpack(packed.data(), packed.size(), back.data(), back.size(), {table.data(), nullptr}) || back != payload)
                throw std::runtime_error("round trip failed");
            if (crc32(back.data(), back.size()) != h.payload_crc32) throw std::runtime_error("crc mismatch");
            h.flags = FLAG_SECTIONS;
            std::memcpy(&h.reserved[0], payload.data(), 4);  // どのモデルかを展開前に見分ける
            h.compressed_size = (uint32_t)packed.size();
            const auto *hp = reinterpret_cast<const uint8_t *>(&h);
            out.insert(out.end(), hp, hp + sizeof(h));
            out.insert(out.end(), packed.begin(), packed.end());
            while (out.size() % 16) out.push_back(0);
            std::printf("  %s: %zu -> %zu\n", argv[i], payload.size(), packed.size());
        }
        std::ofstream(argv[argc - 1], std::ios::binary).write(reinterpret_cast<const char *>(out.data()), out.size());
        std::printf("%s: %zu B\n", argv[argc - 1], out.size());
    } catch (const std::exception &e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
