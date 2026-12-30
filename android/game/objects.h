/* The engine's own objects as they lie in memory. Their addresses follow from the places of the modules in
 * config/modules.json. For the game's thread only. */
#ifndef POSTAL2_OBJECTS_H
#define POSTAL2_OBJECTS_H
#include "host.h"

#define GOBJECTS 0x981E776Cu                /* UObject::GObjObjects: address, count */
#define FNAMES 0x981E15F0u                  /* FName::Names */
#define INDEX(object) MEM32((object) + 4)   /* its place in GObjObjects */
#define OWNER(object) MEM32((object) + 0x18)
#define NAME(object) MEM32((object) + 0x20)
#define CLASS(object) MEM32((object) + 0x24)

static inline void name_of(char out[64], uint32_t object)
{
    const uint32_t entry = MEM32(MEM32(FNAMES) + 4 * NAME(object));
    size_t n = 0;
    for (; entry && n < 63; ++n) {
        const uint16_t c = MEM16(entry + 12 + 2 * (uint32_t)n);
        if (!c) break;
        out[n] = c < 128 ? (char)c : '?';
    }
    out[n] = 0;
}

#endif
