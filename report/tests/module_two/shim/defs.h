#pragma once
#include_next <defs.h>
/* The teaching framework's &((type *)0)->member offsetof idiom trips UBSan.
 * Use the compiler intrinsic only in this host harness. */
#undef offsetof
#define offsetof(type, member) __builtin_offsetof(type, member)
