/* setjmp and longjmp of the game (guest_setjmp.h). Only Engine.dll uses them, in the Karma physics: its error handler
 * leaves a simulation step it cannot finish. Both ends are always in one thread. */
#include "host.h"
#include "guest_setjmp.h"

/* The host's list of lifted functions with an exception frame (eh.c). */
extern VOID_HIDDEN RECOMP_TLS recomp_ehframe_t *g_eh_frames;

typedef struct {
    uint32_t buffer, ebx, ebp, esi, edi, esp, seh;
    int fp_top;
    recomp_ehframe_t *frames;
    jmp_buf pad;
} pad_t;

/* The game has two buffers, both static. A buffer that is set again takes its pad over. */
#define PADS 4
static __thread pad_t pads[PADS];
static __thread unsigned next_pad;

jmp_buf *game_setjmp_pad(uint32_t buffer)
{
    pad_t *p = NULL;
    for (unsigned i = 0; i < PADS && !p; ++i)
        if (pads[i].buffer == buffer) p = &pads[i];
    if (!p) p = &pads[next_pad++ % PADS];
    p->buffer = buffer;
    p->ebx = g_ebx; p->ebp = g_ebp; p->esi = g_esi; p->edi = g_edi; p->esp = g_esp;
    p->seh = MEM32(g_fs_base);
    p->fp_top = RECOMP_FP_TOP_GET();
    p->frames = g_eh_frames;
    return &p->pad;
}

/* msvcr120.dll!longjmp(buffer, value), cdecl. */
void __wrap_sub_98D28E94(void);
void __wrap_sub_98D28E94(void)
{
    uint32_t buffer = ARG(0), value = ARG(1);
    for (unsigned i = 0; i < PADS; ++i) {
        pad_t *p = &pads[i];
        if (!buffer || p->buffer != buffer) continue;
        static int seen;
        if (!seen++) void_log("[game] longjmp %08X value %u", buffer, value);
        /* The CRT would run the destructors of the frames in between; the physics code has none. */
        if (MEM32(g_fs_base) != p->seh) void_log("[game] longjmp %08X skips exception frames", buffer);
        g_ebx = p->ebx; g_ebp = p->ebp; g_esi = p->esi; g_edi = p->edi; g_esp = p->esp;
        MEM32(g_fs_base) = p->seh;
        RECOMP_FP_TOP_SET(p->fp_top);
        g_eh_frames = p->frames;
        g_eax = value ? value : 1;
        _longjmp(p->pad, 1);
    }
    void_fatal("longjmp to %08X, which no setjmp of this thread has set", buffer);
}
