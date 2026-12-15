// The parts of newlib's <reent.h> that the Switch's allocator uses, so that
// tests/switch_fast_alloc.cpp can build it on a PC.
#pragma once

struct _reent
{
    int error;
};

extern struct _reent g_reent;
#define _REENT (&g_reent)
