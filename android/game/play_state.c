/* Whether the player walks about, or looks at a menu, the map or a film: the on-screen controls ask (port_game_state).
 *
 * The engine's own objects say it. Their addresses follow from config/modules.json and belong to this version of the game;
 * where a script variable lies is looked up by its name. Read on the game's thread, once a frame. */
#include "host.h"
#include "input.h"
#include <jni.h>
#include <string.h>
#include <strings.h>

#define GOBJECTS 0x981E776Cu                /* UObject::GObjObjects: address, count */
#define FNAMES 0x981E15F0u                  /* FName::Names */
#define OWNER(object) MEM32((object) + 0x18)
#define NAME(object) MEM32((object) + 0x20)
#define CLASS(object) MEM32((object) + 0x24)
#define PARENT(class) MEM32((class) + 0x28)
#define VIEWPORTS 0x2Cu                     /* UClient: address, count */
#define ACTOR 0x30u                         /* UViewport: the player's controller */
#define PAWN 0x268u                         /* AController */
#define PLACE 0x48u                         /* UProperty: where the variable lies in its object, */
#define BIT 0x6Cu                           /* and the bit of one that is only true or false */

static int state = PORT_STATE_UNKNOWN;

static void name_of(char out[64], uint32_t object)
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

/* ---- where things are */
enum { CONTROLLER_PAWN, SCREEN, PAUSER, LEVEL_INFO, INTERPOLATING, WANTED, CURSOR_X = WANTED, CURSOR_Y, ALL };
static const struct { const char *class, *name; } wanted[ALL] = {
    {"Controller", "Pawn"}, {"P2Player", "CurrentScreen"}, {"LevelInfo", "Pauser"}, {"Actor", "Level"}, {"Actor", "bInterpolating"},
    {"UWindowRootWindow", "MouseX"}, {"UWindowRootWindow", "MouseY"},
};
static uint32_t property[ALL];

static uint32_t place(int i) { return MEM32(property[i] + PLACE); }

/* Looks up the descriptions of the variables from first to before end; returns how many are missing. */
static int find(int first, int end)
{
    const uint32_t list = MEM32(GOBJECTS), count = MEM32(GOBJECTS + 4);
    int missing = end - first;
    for (uint32_t k = 0; k < count && missing; ++k) {
        const uint32_t object = MEM32(list + 4 * k);
        char name[64], class[64], kind[64];
        if (!object || !OWNER(object) || !CLASS(object)) continue;
        name_of(name, object);
        for (int i = first; i < end; ++i) {
            if (property[i] || strcasecmp(name, wanted[i].name)) continue;
            name_of(class, OWNER(object));
            name_of(kind, CLASS(object));
            const size_t length = strlen(kind);
            if (strcasecmp(class, wanted[i].class) || length < 8 || strcmp(kind + length - 8, "Property")) continue;
            property[i] = object;
            --missing;
        }
    }
    return missing;
}

/* Once the player's class is there; 0 if this is another version of the game. */
static int find_variables(void)
{
    static int known;                       /* 1 yes, 2 no */
    if (known) return known == 1;
    const int missing = find(0, WANTED);
    known = !missing && place(CONTROLLER_PAWN) == PAWN && MEM32(property[INTERPOLATING] + BIT) ? 1 : 2;
    void_log("[state] variables: %d missing, Pawn at %X, CurrentScreen at %X, Pauser at %X, Level at %X%s", missing,
             property[CONTROLLER_PAWN] ? place(CONTROLLER_PAWN) : 0, property[SCREEN] ? place(SCREEN) : 0,
             property[PAUSER] ? place(PAUSER) : 0, property[LEVEL_INFO] ? place(LEVEL_INFO) : 0, known == 1 ? "" : ": NOT USED");
    return known == 1;
}

/* The controller of the player, through the game's only client and its only window. */
static uint32_t find_player(void)
{
    static uint32_t client, wait;
    if (!client) {
        if (wait) { --wait; return 0; }
        wait = 30;
        const uint32_t list = MEM32(GOBJECTS), count = MEM32(GOBJECTS + 4);
        for (uint32_t k = 0; list && k < count && !client; ++k) {
            const uint32_t object = MEM32(list + 4 * k);
            char name[64];
            if (!object || !CLASS(object)) continue;
            name_of(name, CLASS(object));
            if (!strcmp(name, "WindowsClient")) client = object;
        }
        if (!client) return 0;
    }
    const uint32_t list = MEM32(client + VIEWPORTS), window = list && MEM32(client + VIEWPORTS + 4) ? MEM32(list) : 0;
    return window ? MEM32(window + ACTOR) : 0;
}

/* ---- a finger in a menu */
/* The menus' cursor belongs to the game: their root window adds the mouse's movement, scaled by a setting, and never asks Windows
 * where the pointer is. So a finger's place goes straight into that window's own variables. */
static uint64_t finger;                     /* 1 << 32 | y << 16 | x, in pixels of the picture; 0 none */

static void place_cursor(void)
{
    static uint32_t menus;
    static int unknown;
    const uint64_t at = __atomic_exchange_n(&finger, 0, __ATOMIC_ACQ_REL);
    if (!at || unknown) return;
    if (!menus) {
        const int missing = find(CURSOR_X, ALL);
        const uint32_t list = MEM32(GOBJECTS), count = MEM32(GOBJECTS + 4), wanted_class = missing ? 0 : OWNER(property[CURSOR_X]);
        for (uint32_t k = 0; wanted_class && k < count && !menus; ++k) {
            const uint32_t object = MEM32(list + 4 * k);
            uint32_t class = object ? CLASS(object) : 0;
            for (int depth = 0; class && class != wanted_class && depth < 32; ++depth) class = PARENT(class);
            if (class == wanted_class) menus = object;
        }
        void_log("[state] menu cursor: menus %08X, %d missing", menus, missing);
        if (!menus) { unknown = 1; return; }
    }
    const float x = (float)(at & 0xFFFF), y = (float)(at >> 16 & 0xFFFF);
    memcpy(GPTR(menus + place(CURSOR_X)), &x, 4);
    memcpy(GPTR(menus + place(CURSOR_Y)), &y, 4);
}

/* GameActivity: the cursor to a fraction of the picture. */
JNIEXPORT void JNICALL PORT_JNI(GameActivity, nativeMenuPointer)(JNIEnv *env, jclass type, jfloat x, jfloat y)
{
    (void)env; (void)type;
    int w, h;
    void_input_screen_size(&w, &h);
    if (!(x >= 0 && x <= 1 && y >= 0 && y <= 1) || w <= 0 || h <= 0) return;
    __atomic_store_n(&finger, 1ull << 32 | (uint64_t)(uint32_t)(y * (float)(h - 1)) << 16 | (uint32_t)(x * (float)(w - 1)), __ATOMIC_RELEASE);
}

/* ---- what they say */
/* Levels that are a menu or a film from start to end. */
static int only_shown(const char *level)
{
    static const char *const starts[] = {"Startup", "AWStartup", "Entry", "Index", "Intro", "Movie", "Credits"};
    for (size_t i = 0; i < sizeof starts / sizeof *starts; ++i) if (!strncasecmp(level, starts[i], strlen(starts[i]))) return 1;
    return 0;
}

static int look(void)
{
    static char was[96];
    const uint32_t player = find_player();
    if (!player) return PORT_STATE_UNKNOWN;
    uint32_t package = player;
    while (OWNER(package)) package = OWNER(package);
    char level[64], now[96];
    name_of(level, package);
    int result, pawn = MEM32(player + PAWN) != 0, screen = 0, paused = 0, film = 0;
    if (only_shown(level)) result = PORT_STATE_MENU;
    else if (!find_variables()) result = PORT_STATE_GAMEPLAY;       /* better buttons over a menu than none in the game */
    else {
        const uint32_t info = MEM32(player + place(LEVEL_INFO));
        screen = MEM32(player + place(SCREEN)) != 0;
        paused = info && MEM32(info + place(PAUSER));
        film = (MEM32(player + place(INTERPOLATING)) & MEM32(property[INTERPOLATING] + BIT)) != 0;
        result = screen || film || !pawn ? PORT_STATE_MENU : paused ? PORT_STATE_PAUSED : PORT_STATE_GAMEPLAY;
    }
    snprintf(now, sizeof now, "%s: pawn %d screen %d paused %d film %d", level, pawn, screen, paused, film);
    if (strcmp(now, was)) { strcpy(was, now); void_log("[state] %s: %d", now, result); }
    return result;
}

/* The game thread, once a frame. */
void port_game_frame(void)
{
    __atomic_store_n(&state, look(), __ATOMIC_RELEASE);
    place_cursor();
}

/* PORT_STATE_* bits, from any thread. */
int port_game_state(void) { return __atomic_load_n(&state, __ATOMIC_ACQUIRE); }
