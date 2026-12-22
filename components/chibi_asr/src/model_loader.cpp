// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
#include "chibi_asr/chibi_asr.h"
#include "chibi_asr/kernels.h"
#include "chibi_pack/chibi_pack.h"

namespace chibi_asr {

ModelBuffer::~ModelBuffer() {
    if (data) free_aligned(data);
}

ModelBuffer &ModelBuffer::operator=(ModelBuffer &&o) noexcept {
    if (this != &o) {
        if (data) free_aligned(data);
        data = o.data;
        size = o.size;
        o.data = nullptr;
        o.size = 0;
    }
    return *this;
}

ModelBuffer load_model(const std::string &source) {
    const auto r = chibi_pack::load(source, INNER_MAGIC, [](size_t n) { return alloc_aligned(n, false); });
    ModelBuffer out;
    out.data = r.data;
    out.size = r.size;
    return out;
}

}  // namespace chibi_asr
