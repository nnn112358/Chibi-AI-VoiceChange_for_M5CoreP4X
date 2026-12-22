// Chibi-AI-VoiceChange for M5Stack CoreP4X (ESP32-P4)
// Author: @nnn112358 (https://github.com/nnn112358)
// SPDX-License-Identifier: Apache-2.0
// LP RAM の扱いと、メモリ残量の記録。
// LP RAM（約 31 KB）は PIE の 128 ビット命令で書けない。普通の malloc が推論用のバッファやスタックに使わないよう、
// 起動直後にまとめて押さえ、推論をしないタスクのスタックに割り当てる
#pragma once
#include <cstddef>

namespace corep4x {

void reserve_lp_ram();  // 最初に呼ぶ
// 推論をしない（PIE を使わない）タスクを、LP RAM のスタックで作る
bool create_lp_task(void (*fn)(void *), const char *name, size_t stack, int priority, int core);
void log_heap(const char *where);

}  // namespace corep4x
