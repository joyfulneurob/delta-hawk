// SPDX-License-Identifier: MIT
// delta-hawk / src/core/math.cpp
// 数学层的显式实例化（保持头文件内联 + 提供可链接符号，便于测试与外部调用）。
#include "dh/math.h"

namespace dh {

// 说明：全部实现放在 math.h 内为 inline，本文件只做编译单元占位，
// 用于保证头文件自洽（包含即编译）并承载后续非内联扩展。

constexpr float kMathAbiVersion = 1.0f;

float MathAbiVersion() { return kMathAbiVersion; }

}  // namespace dh
