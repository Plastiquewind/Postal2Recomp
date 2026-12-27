/* The processor the game sees: an Intel one with SSE2 and nothing newer.
 *
 * The host reports an AMD Ryzen. With that, D3DDrv.dll takes its 3DNow! code and msvcr120.dll its SSE4.2 string
 * functions (pcmpistri), and neither is lifted. */
#include "host.h"

void __wrap_void_cpuid(uint32_t leaf, uint32_t subleaf);
void __wrap_void_cpuid(uint32_t leaf, uint32_t subleaf)
{
    (void)subleaf;
    g_eax = g_ebx = g_ecx = g_edx = 0;
    if (leaf == 0) {                                       /* "GenuineIntel", leaf 1 is the last */
        g_eax = 1; g_ebx = 0x756E6547u; g_edx = 0x49656E69u; g_ecx = 0x6C65746Eu;
    } else if (leaf == 1) {                                /* Pentium III family; FPU, TSC, CMOV, MMX, SSE, SSE2 */
        g_eax = 0x000006B1u; g_ebx = 0x00010000u; g_edx = 0x0783A97Fu;
    } else if (leaf == 0x80000000u) g_eax = 0x80000000u;   /* no extended leaves */
}
