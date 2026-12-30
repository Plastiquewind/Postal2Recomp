/* The search for references to removed objects, by hand. After every 128 removed objects or so the engine goes through all
 * variables of all objects of the level, structures and lists included, and empties those that name a removed one, in one go
 * (ULevel::CleanupDestroyed). In a fight in Highlands on a Retroid Pocket 5 (2026-12-31) that took 46 to 49 ms of a frame,
 * every few seconds; at least 40% of it went into the exception frames that each of the original's small functions sets up.
 *
 * This is UStruct::CleanupDestroyed with the property classes it calls, the same steps in the same order. Whatever is not
 * one of the engine's own classes, or looks wrong, goes to the original function. tests/test_clean_up.py compares both.
 * Off unless userdata/env.txt says POSTAL2_CLEAN_UP=hand, since 2026-12-31: a test build that had it on crashed with a null call
 * in AActor::execCollidingActors in Highlands, and until the cause is known the original does all of it. */
#include "objects.h"
#include <stdlib.h>
#include <string.h>

#define WRAPPED(name) extern void __real_##name(void); void __wrap_##name(void); void __wrap_##name(void)

#define IS_EDITOR_CORE 0x980F7EE8u          /* GIsEditor */
#define FIRST_REFERENCE 0x60u               /* UStruct: its first variable that can name an object, */
#define NEXT_REFERENCE 0x58u                /* UProperty: and the one after it */
#define ALIKE 0x34u                         /* UProperty: how many of them in a row (a plain array), */
#define BYTES 0x38u                         /* the size of one, */
#define PLACE 0x48u                         /* where the first lies in its object, */
#define INSIDE 0x6Cu                        /* what a list or a structure consists of, */
#define FIXED_COUNT 0x70u                   /* and how many a list of fixed length has */
#define ACTOR_BITS 0x28u
#define ACTOR_REMOVED 0x10u

enum { MODIFY = 0x24, IS_PENDING_KILL = 0x34, PROPERTY_CLEAN_UP = 0x7C, STRUCT_CLEAN_UP = 0x8C };     /* places in the classes' tables */
enum {
    STRUCT = 0x9803FF20, LIST = 0x9807BBA0, DELEGATE = 0x9807BCE0, FIXED_LIST = 0x9807BE50, OBJECT = 0x9807BF70, NOTHING = 0x9807C0D0,
    STRUCTURE = 0x9807C0E0, NEVER_REMOVED = 0x98031460, ACTOR = 0x982F6C80,
};

/* The function a virtual call of this object ends in, past the jumps of the import tables. Remembered by the class's table. */
static uint32_t virtual_of(uint32_t object, uint32_t slot)
{
    static struct { uint32_t place, function; } known[512];
    const uint32_t place = MEM32(object) + slot;
    const uint32_t i = place * 0x9E3779B1u >> 23;
    if (__builtin_expect(known[i].place == place, 1)) return known[i].function;
    uint32_t function = MEM32(place);
    for (int jumps = 0; jumps < 4; ++jumps) {
        if (MEM8(function) == 0xE9) function += 5u + MEM32(function + 1u);
        else if (MEM8(function) == 0xFF && MEM8(function + 1u) == 0x25) function = MEM32(MEM32(function + 2u));
        else break;
    }
    known[i].place = place;
    known[i].function = function;
    return function;
}

static void ask(uint32_t object, uint32_t slot, uint32_t data)
{
    void_call_guest_this(MEM32(MEM32(object) + slot), object, 1, &data);
}

/* Whether the reference at this place names a removed object; -1 if the original has to look. */
static int removed(uint32_t place)
{
    const uint32_t object = MEM32(place);
    if (!object) return 0;
    const uint32_t index = INDEX(object);
    if (index >= MEM32(GOBJECTS + 4) || (int32_t)index < 0 || MEM32(MEM32(GOBJECTS) + 4 * index) != object) return -1;
    const uint32_t how = virtual_of(object, IS_PENDING_KILL);
    if (how == NEVER_REMOVED) return 0;
    if (how == ACTOR) return (MEM32(object + ACTOR_BITS) & ACTOR_REMOVED) != 0;
    return -1;
}

static void clean_struct(uint32_t structure, uint32_t data);

static void clean_property(uint32_t property, uint32_t data)
{
    const uint32_t kind = virtual_of(property, PROPERTY_CLEAN_UP);
    const int32_t alike = (int32_t)MEM32(property + ALIKE);
    const uint32_t bytes = MEM32(property + BYTES);
    switch (kind) {
    case NOTHING: return;
    case OBJECT: case DELEGATE:
        for (int32_t i = 0; i < alike; ++i) {
            const uint32_t place = data + bytes * (uint32_t)i;
            const int answer = removed(place);
            if (!answer) continue;
            if (answer < 0) { ask(property, PROPERTY_CLEAN_UP, data); return; }     /* starts over; what is done stays done */
            void_call_guest_this(MEM32(MEM32(MEM32(place)) + MODIFY), MEM32(place), 0, NULL);
            MEM32(place) = 0;
            if (kind == DELEGATE) MEM32(place + 4u) = 0;
        }
        return;
    case STRUCTURE: {
        const uint32_t inside = MEM32(property + INSIDE);
        const int known = alike > 0 && virtual_of(inside, STRUCT_CLEAN_UP) == STRUCT;
        for (int32_t i = 0; i < alike; ++i) {
            if (known) clean_struct(inside, data + bytes * (uint32_t)i);
            else ask(inside, STRUCT_CLEAN_UP, data + bytes * (uint32_t)i);
        }
        return;
    }
    case LIST: {
        const uint32_t inside = MEM32(property + INSIDE);
        for (int32_t i = 0; i < alike; ++i) {
            const uint32_t list = data + bytes * (uint32_t)i;                       /* address, count */
            if ((int32_t)MEM32(list + 4u) <= 0) continue;
            const uint32_t step = MEM32(inside + BYTES) * MEM32(inside + ALIKE);
            for (int32_t k = 0; k < (int32_t)MEM32(list + 4u); ++k) clean_property(inside, MEM32(list) + step * (uint32_t)k);
        }
        return;
    }
    case FIXED_LIST: {
        const uint32_t inside = MEM32(property + INSIDE), step = bytes * (uint32_t)alike;
        for (int32_t k = 0; k < (int32_t)MEM32(property + FIXED_COUNT); ++k) clean_property(inside, data + step * (uint32_t)k);
        return;
    }
    default: ask(property, PROPERTY_CLEAN_UP, data);
    }
}

static void clean_struct(uint32_t structure, uint32_t data)
{
    for (uint32_t property = MEM32(structure + FIRST_REFERENCE); property; property = MEM32(property + NEXT_REFERENCE))
        clean_property(property, data + MEM32(property + PLACE));
}

static int left_to_the_original(void)
{
    static int known = -1;
    if (known < 0) {
        const char *text = getenv("POSTAL2_CLEAN_UP");
        known = !text || strcmp(text, "hand");
        if (!known) void_log("[game] references to removed objects: searched by hand");
    }
    return known;
}

/* UStruct::CleanupDestroyed(data), for a class or a structure */
WRAPPED(sub_9803FF20)
{
    if (left_to_the_original() || MEM32(IS_EDITOR_CORE)) { __real_sub_9803FF20(); return; }
    clean_struct(g_ecx, MEM32(g_esp + 4u));
    g_esp += 4u + 4u;
}
