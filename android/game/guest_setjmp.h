/* Included by the lifted functions that call _setjmp3 (tools/lift_postal2.py puts RECOMP_GUEST_SETJMP there in place of
 * the call).
 *
 * The lifted CRT cannot do setjmp by itself: longjmp continues at the saved return address, and a C function cannot be
 * entered in the middle. So the function that calls _setjmp3 sets a host landing pad of its own, and longjmp
 * (guest_setjmp.c) jumps there with the registers of the first return. _setjmp, as in RECOMP_EH_ENTER: bionic's setjmp
 * also saves the signal mask. */
#ifndef GUEST_SETJMP_H
#define GUEST_SETJMP_H
#include <setjmp.h>

/* Remembers the guest registers for `buffer` (the guest's jmp_buf) and returns the pad to set. */
jmp_buf *game_setjmp_pad(uint32_t buffer);

/* The arguments are on the guest stack and stay there: _setjmp3 is cdecl. */
#define RECOMP_GUEST_SETJMP() do {                                      \
    RECOMP_FLAGS_OUT();                                                 \
    RECOMP_REGS_OUT();                                                  \
    if (!_setjmp(*game_setjmp_pad(MEM32(g_esp)))) g_eax = 0;            \
    RECOMP_REGS_IN();                                                   \
} while (0)
#endif
