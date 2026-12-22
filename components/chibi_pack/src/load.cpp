// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "chibi_pack/chibi_pack.h"

#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>

#ifdef ESP_PLATFORM
#include <esp_log.h>
#include <esp_partition.h>
#include <esp_timer.h>
#else
#include <fstream>
#include <iterator>
#endif

namespace chibi_pack {

namespace {

struct OuterHeader {
    uint32_t magic, flags, uncompressed_size, compressed_size, payload_crc32;
    uint32_t inner_magic;  // models.bin だけ。0 なら単独の無圧縮 model.bin
    uint32_t reserved[2];
};
constexpr uint32_t OUTER_MAGIC = 0x31424843u;  // "CHB1"

Loaded load_from(const uint8_t *base, size_t size, uint32_t inner_magic, void *(*alloc)(size_t)) {
    for (size_t at = 0; at + sizeof(OuterHeader) <= size;) {
        OuterHeader h;
        std::memcpy(&h, base + at, sizeof(h));
        if (h.magic != OUTER_MAGIC) break;
        const uint8_t *body = base + at + sizeof(h);
        if (h.compressed_size > size - at - sizeof(h)) throw std::runtime_error("models.bin が途中で切れている");
        if (h.inner_magic != inner_magic && h.inner_magic != 0) {
            at = (at + sizeof(h) + h.compressed_size + 15) & ~size_t(15);
            continue;
        }
        std::unique_ptr<uint32_t[]> table(new uint32_t[1u << PROB_BITS]);
        std::vector<uint8_t> inflator(inflator_bytes());
        Loaded out{static_cast<uint8_t *>(alloc(h.uncompressed_size)), h.uncompressed_size};
        if (!out.data) throw std::runtime_error("モデル用のメモリを確保できない");
        bool ok;
        if (h.flags == FLAG_SECTIONS) {
            ok = unpack(body, h.compressed_size, out.data, out.size, {table.get(), inflator.data()});
        } else {
            ok = h.flags == 0 && h.compressed_size == h.uncompressed_size;
            if (ok) std::memcpy(out.data, body, out.size);
        }
        if (!ok) throw std::runtime_error("モデルの展開に失敗");
        if (crc32(out.data, out.size) != h.payload_crc32) throw std::runtime_error("モデルの CRC32 が一致しない");
        return out;
    }
    throw std::runtime_error("モデルが見つからない（models.bin 未書き込み？）");
}

}  // namespace

#ifdef ESP_PLATFORM

Loaded load(const std::string &source, uint32_t inner_magic, void *(*alloc)(size_t)) {
    const esp_partition_t *part =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, source.c_str());
    if (!part) throw std::runtime_error("パーティションがない: " + source);
    const void *map = nullptr;
    esp_partition_mmap_handle_t handle;
    if (esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA, &map, &handle) != ESP_OK)
        throw std::runtime_error("モデル領域を mmap できない");
    std::unique_ptr<void, void (*)(void *)> unmap(&handle, [](void *h) {
        esp_partition_munmap(*static_cast<esp_partition_mmap_handle_t *>(h));
    });
    const int64_t t0 = esp_timer_get_time();
    const Loaded r = load_from(static_cast<const uint8_t *>(map), part->size, inner_magic, alloc);
    ESP_LOGI("chibi_pack", "%u B in %.2f s", (unsigned)r.size, (esp_timer_get_time() - t0) / 1e6);
    return r;
}

#else

Loaded load(const std::string &source, uint32_t inner_magic, void *(*alloc)(size_t)) {
    std::ifstream f(source, std::ios::binary);
    if (!f) throw std::runtime_error("開けない: " + source);
    const std::vector<uint8_t> all((std::istreambuf_iterator<char>(f)), {});
    return load_from(all.data(), all.size(), inner_magic, alloc);
}

#endif

}  // namespace chibi_pack
