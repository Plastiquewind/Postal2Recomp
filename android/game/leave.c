/* The end of the game, told to GameActivity. The game leaves through ExitProcess, where the host ends the whole Android process
 * at once: the launcher never came back, and nobody could start Paradise Lost (program.c). A clean end now waits for the
 * activity, which looks twice a second, opens the launcher and ends the process itself. */
#include "host.h"
#include <jni.h>
#include <unistd.h>

static int ended;

JNIEXPORT jboolean JNICALL PORT_JNI(GameActivity, nativeEnded)(JNIEnv *env, jclass type)
{
    (void)env; (void)type;
    return __atomic_load_n(&ended, __ATOMIC_ACQUIRE) != 0;
}

extern void void_crash_exit(uint32_t code);
extern void __real_void_process_exit(uint32_t code, int run_detach);
void __wrap_void_process_exit(uint32_t code, int run_detach);
void __wrap_void_process_exit(uint32_t code, int run_detach)
{
    if (!code) {
        if (run_detach) void_modules_detach_all(1);
        run_detach = 0;
        void_log("[game] the game ended");
        void_log_flush();
        void_crash_exit(0);
        __atomic_store_n(&ended, 1, __ATOMIC_RELEASE);
        sleep(3);                                           /* no activity on the screen: end as before */
    }
    __real_void_process_exit(code, run_detach);
}
