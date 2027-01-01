// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Tommy McLeroy. Part of MARE.
//
// Verilator's saved states don't cover unpacked structures: written as they lie in memory (they are plain numbers).
#pragma once
#ifdef __cplusplus
#include "verilated.h"
#include "verilated_save.h"

#include <type_traits>

template <class T>
concept PlainStruct = std::is_class_v<T> && std::is_trivially_copyable_v<T> && !requires(T t) { t.m_storage; } && !std::is_base_of_v<VerilatedSerialize, T>;
template <PlainStruct T>
VerilatedSerialize &operator<<(VerilatedSerialize &os, T &value) {
    return os.write(&value, sizeof value);
}
template <PlainStruct T>
VerilatedDeserialize &operator>>(VerilatedDeserialize &is, T &value) {
    return is.read(&value, sizeof value);
}
#endif
