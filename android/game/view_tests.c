/* Small geometry functions that the engine and the renderer call thousands of times a frame, by hand: whether a box or a
 * ball is in view, whether an object is to be drawn at all, products of matrices, and the renderer's copies and array
 * set-up. The same operations in the same order as the original code, so the answers are the same.
 * tests/test_view_tests.py compares them with the lifted originals on random numbers.
 *
 * POSTAL2_VIEW_TESTS in userdata/env.txt, for tests: "original" leaves everything to the lifted code, "check" does both
 * and logs what differs. */
#include "host.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define WRAPPED(name) extern void __real_##name(void); void __wrap_##name(void); void __wrap_##name(void)

enum { BY_HAND, ORIGINAL, CHECK };
static int mode(void)
{
    static int known = -1;
    int now = __atomic_load_n(&known, __ATOMIC_RELAXED);
    if (__builtin_expect(now < 0, 0)) {
        const char *text = getenv("POSTAL2_VIEW_TESTS");
        now = !text ? BY_HAND : !strcmp(text, "original") ? ORIGINAL : !strcmp(text, "check") ? CHECK : BY_HAND;
        if (now != BY_HAND) void_log("[game] view tests: %s", text);
        __atomic_store_n(&known, now, __ATOMIC_RELAXED);
    }
    return now;
}

enum { BOX, BALL, HIDDEN, PRODUCT, PRODUCT_HERE, KINDS };
static void compared(int kind, int same)
{
    static const char *const names[KINDS] = {"box", "ball", "hidden", "matrix *", "matrix *="};
    static uint32_t checked[KINDS], wrong[KINDS];
    const uint32_t bad = same ? __atomic_load_n(&wrong[kind], __ATOMIC_RELAXED) : __atomic_add_fetch(&wrong[kind], 1, __ATOMIC_RELAXED);
    const uint32_t all = __atomic_add_fetch(&checked[kind], 1, __ATOMIC_RELAXED);
    if ((!same && bad <= 20) || !(all & 0xFFFFF)) void_log("[game] view tests: %s: %u compared, %u different", names[kind], all, bad);
}

/* ------------------------------------------------------------ what is in view */
#define PLANE_COUNT 0x200u                  /* FConvexVolume: room for 32 planes (x, y, z, w), then their number */

static inline float plane_dot(const float *plane, const float *place)
{
    return place[1] * plane[1] + place[0] * plane[0] + place[2] * plane[2] - plane[3];
}

/* The answers of both: bit 0, not wholly outside of a plane; bit 1, a plane goes through it, or it is outside. */
static uint32_t box_in_view(const float *plane, int32_t count, const float *centre, const float *half)
{
    uint32_t result = 1;
    for (int32_t i = 0; i < count; ++i, plane += 4) {
        const float distance = plane_dot(plane, centre);
        const float reach = fabsf(plane[1] * half[1]) + fabsf(half[0] * plane[0]) + fabsf(plane[2] * half[2]);
        if (distance > -reach) {
            result |= 2;
            if (distance > reach) return result & ~1u;
        }
    }
    return result;
}

static uint32_t ball_in_view(const float *plane, int32_t count, const float *centre, float radius)
{
    uint32_t result = 1;
    for (int32_t i = 0; i < count; ++i, plane += 4) {
        const float distance = plane_dot(plane, centre);
        if (distance > -radius) {
            result |= 2;
            if (distance > radius) return result & ~1u;
        }
    }
    return result;
}

/* A yes or no in al, with the arguments off the stack */
static inline void answer_byte(uint32_t value, uint32_t arguments)
{
    g_eax = (g_eax & ~0xFFu) | value;
    g_esp += 4u + arguments;
}

/* FConvexVolume::BoxCheck(centre, half size) */
WRAPPED(sub_984705D0)
{
    const int how = mode();
    if (how == ORIGINAL) { __real_sub_984705D0(); return; }
    const float *box = (const float *)GPTR(g_esp + 4u);
    const uint32_t result = box_in_view((const float *)GPTR(g_ecx), (int32_t)MEM32(g_ecx + PLANE_COUNT), box, box + 3);
    if (how == CHECK) { __real_sub_984705D0(); compared(BOX, (g_eax & 0xFFu) == result); return; }
    answer_byte(result, 24u);
}

/* FConvexVolume::SphereCheck(centre, radius) */
WRAPPED(sub_98474500)
{
    const int how = mode();
    if (how == ORIGINAL) { __real_sub_98474500(); return; }
    const float *ball = (const float *)GPTR(g_esp + 4u);
    const uint32_t result = ball_in_view((const float *)GPTR(g_ecx), (int32_t)MEM32(g_ecx + PLANE_COUNT), ball, ball[3]);
    if (how == CHECK) { __real_sub_98474500(); compared(BALL, (g_eax & 0xFFu) == result); return; }
    answer_byte(result, 16u);
}

/* FLevelSceneNode::FilterActor(actor): whether to draw it. The game asks this of every object of the level in every frame,
 * and compares each one's class up to eight times before it looks whether it is hidden, as most are (triggers, path nodes).
 * Outside the editor a hidden one without the flag that comes first gets a no, whatever its class. */
#define IS_EDITOR 0x9886B2F4u               /* Engine's import: GIsEditor */
#define ACTOR_FLAGS 0x28u
#define ACTOR_HIDDEN 2u
#define ACTOR_ALWAYS 0x1DCu
#define ALWAYS 4u
WRAPPED(sub_9845BD30)
{
    const uint32_t actor = ARG(0);
    const int how = mode();
    const int no = how != ORIGINAL && (MEM8(actor + ACTOR_FLAGS) & ACTOR_HIDDEN) && !(MEM8(actor + ACTOR_ALWAYS) & ALWAYS) &&
                   !MEM32(MEM32(IS_EDITOR));
    if (!no || how == CHECK) {
        __real_sub_9845BD30();
        if (no) compared(HIDDEN, g_eax == 0);
        return;
    }
    g_eax = 0;
    g_esp += 8u;
}

/* ------------------------------------------------------------ matrices */
static void product(float *to, const float *a, const float *b)
{
    for (int row = 0; row < 4; ++row, a += 4, to += 4)
        for (int column = 0; column < 4; ++column)
            to[column] = a[0] * b[column] + a[1] * b[4 + column] + a[2] * b[8 + column] + a[3] * b[12 + column];
}

/* FMatrix::operator*(FMatrix): the first argument is where the result goes, and is returned. */
WRAPPED(sub_980201A0)
{
    const int how = mode();
    if (how == ORIGINAL) { __real_sub_980201A0(); return; }
    const uint32_t to = ARG(0);
    float result[16];
    product(result, (const float *)GPTR(g_ecx), (const float *)GPTR(g_esp + 8u));
    if (how == CHECK) { __real_sub_980201A0(); compared(PRODUCT, g_eax == to && !memcmp(result, GPTR(to), sizeof result)); return; }
    memcpy(GPTR(to), result, sizeof result);
    g_eax = to;
    g_esp += 4u + 68u;
}

/* FMatrix::operator*=(FMatrix) */
WRAPPED(sub_98023C80)
{
    const int how = mode();
    if (how == ORIGINAL) { __real_sub_98023C80(); return; }
    const uint32_t to = g_ecx;
    float result[16];
    product(result, (const float *)GPTR(to), (const float *)GPTR(g_esp + 4u));
    if (how == CHECK) { __real_sub_98023C80(); compared(PRODUCT_HERE, !memcmp(result, GPTR(to), sizeof result)); return; }
    memcpy(GPTR(to), result, sizeof result);
    g_esp += 4u + 64u;
}

/* ------------------------------------------------------------ the renderer */
/* D3DDrv sets up arrays by calling a function for each element (array, size of one, number, function). For every draw it does
 * so 128 times or more with a function that does nothing. */
#define DOES_NOTHING 0x98B8A400u
WRAPPED(sub_98B73510)
{
    if (ARG(3) != DOES_NOTHING || mode() != BY_HAND) { __real_sub_98B73510(); return; }
    g_esp += 4u + 16u;
}

/* appMemcpy(to, from, length), cdecl. Where the end of the source is overwritten before it is read, the original decides. */
WRAPPED(sub_98B735F0)
{
    const uint32_t to = ARG(0), from = ARG(1), length = ARG(2);
    if (mode() != BY_HAND || !recomp_movs_fast(to, from, length, 1u)) { __real_sub_98B735F0(); return; }
    g_esp += 4u;
}
