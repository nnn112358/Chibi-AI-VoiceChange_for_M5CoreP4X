// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
// model.bin の圧縮コンテナ（FLAG_SECTIONS）: テンソルごとの区間を raw / zlib / rANS / バイト面分割 + rANS のうち
// 一番小さい方式で持つ。展開結果は無圧縮のペイロードと 1 バイトも違わない（可逆）。
//
// ペイロード: u32 区間数, SectionHeader[区間数], 各区間のデータ（連続）
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace chibi_pack {

constexpr uint32_t FLAG_SECTIONS = 2u;

enum Method : uint8_t { RAW = 0, ZLIB = 1, RANS = 2, PLANES4 = 3, PLANES2 = 4 };

struct SectionHeader {
    uint32_t method;
    uint32_t raw_size;
    uint32_t comp_size;
};

// rANS: 32 ビット状態を 2 本交互に使い、16 ビット単位で補充する。確率は 12 ビット。
// ストリーム: u16 出現数, (u8 記号, u8 予備, u16 頻度)[出現数], u32 状態 × 2, u16 列
constexpr int PROB_BITS = 12;

// 展開に使う作業領域（PSRAM / 内部 SRAM は呼び出し側が選ぶ）
struct Workspace {
    uint32_t *table;     // uint32_t[1 << PROB_BITS]
    void *inflator;      // inflator_bytes() バイト
};
size_t inflator_bytes();

// 成功なら true。comp は size バイト、out は out_size バイト
bool unpack(const uint8_t *comp, size_t size, uint8_t *out, size_t out_size, const Workspace &ws);

// 表引き 8 ビット単位の CRC32（IEEE）
uint32_t crc32(const uint8_t *data, size_t len);

// models.bin に並んだモデルのうち、内側ヘッダの magic が一致するものを展開する。
// source: ESP32 はパーティション名、PC はファイル名。失敗は std::runtime_error。
// data は alloc で確保する（呼び出し側が解放）
struct Loaded {
    uint8_t *data;
    size_t size;
};
Loaded load(const std::string &source, uint32_t inner_magic, void *(*alloc)(size_t));

}  // namespace chibi_pack
