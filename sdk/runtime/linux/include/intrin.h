#pragma once
#include <cpuid.h>
#include <immintrin.h>

// <cpuid.h> has a macro of the same name with other arguments
#undef __cpuid
inline void __cpuid(int out[4], int leaf) { __cpuid_count(leaf, 0, out[0], out[1], out[2], out[3]); }
#define _ReturnAddress() __builtin_return_address(0)
