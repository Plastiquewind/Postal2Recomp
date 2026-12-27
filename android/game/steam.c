/* steam_api.dll as Engine.dll sees it without Steam: SteamAPI_Init fails, and the engine then leaves out achievements,
 * the Workshop and the overlay. The other functions are here because the engine also calls some of them without Steam,
 * at exit for one. */
#include "host.h"

#define STEAM(name, result) \
    CDECL_EXPORT("steam_api.dll", name) { \
        static int seen; \
        if (!seen++) void_log("[steam] " #name); \
        return (result); \
    }

STEAM(SteamAPI_Init, 0)
STEAM(SteamAPI_Shutdown, 0)
STEAM(SteamAPI_RunCallbacks, 0)
STEAM(SteamAPI_RegisterCallback, 0)
STEAM(SteamAPI_UnregisterCallback, 0)
STEAM(SteamAPI_RegisterCallResult, 0)
STEAM(SteamAPI_UnregisterCallResult, 0)
STEAM(SteamAPI_GetHSteamUser, 0)
STEAM(SteamInternal_FindOrCreateUserInterface, 0)
/* The argument is {initializer, counter, interface pointer}; the result is the address of the pointer, which stays 0. */
STEAM(SteamInternal_ContextInit, ARG(0) + 8)

/* LevelInfo.IsSteamBuild, which this version of the game always answers with yes. Its scripts then ask Steam at each start
 * which achievements are unlocked, get no answer, and forget what the player had, although they also keep it in the settings
 * (AchievementManager.StatsReady). As a build without Steam they read it from there. The Options menu also loses "Purge
 * Workshop", and the lists of maps say "custom" instead of "Workshop". */
extern void __real_sub_98486620(void);
void __wrap_sub_98486620(void);
void __wrap_sub_98486620(void)
{
    const uint32_t result = MEM32(g_esp + 8u);
    __real_sub_98486620();                                  /* steps the script on */
    MEM32(result) = 0;
}
