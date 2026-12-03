#pragma once
#include <windows.h>
#include <unknwn.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
#include <cstdint>
#include <cstddef>
#define ZPAUDVIZ_CONSTANT inline constexpr
#define ZPAUDVIZ_ASSERT(expr) static_assert((expr), #expr)
#else
#define ZPAUDVIZ_CONSTANT static const
#define ZPAUDVIZ_ASSERT(expr) _Static_assert((expr), #expr)
#endif
