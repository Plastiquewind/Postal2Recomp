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
