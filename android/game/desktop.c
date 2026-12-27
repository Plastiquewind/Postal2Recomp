/* Windows functions that the game's window code imports and the host does not answer.
 *
 * Window.dll and WinDrv.dll are the engine's own window classes: besides the game's window they hold the editor's and
 * the log window's controls, menus and dialogs, which the game never shows. The answers here let that code run without
 * a desktop: nothing is drawn and no dialog opens. The game runs with these answers. */
#include "host.h"
#include <stdarg.h>
#include <strings.h>

#define U32 "user32.dll"
#define G32 "gdi32.dll"
#define K32 "kernel32.dll"
#define S32 "shell32.dll"
#define CONST(dll, name, count, value) WINAPI_EXPORT(dll, name, count) { return (value); }
#define SOMETHING 0x7001u                                  /* a handle that nothing looks into */
#define E_FAIL_ 0x80004005u

/* Calls a function of the host with these arguments (stdcall). */
static uint32_t ask(const char *dll, const char *name, int count, ...)
{
    const void_shim *shim = void_shim_find(dll, name, 0);
    if (!shim) void_fatal("%s!%s has no host implementation", dll, name);
    uint32_t esp = g_esp;
    va_list list;
    g_esp -= 4u * (uint32_t)count + 4u;
    MEM32(g_esp) = RECOMP_RETADDR;
    va_start(list, count);
    for (int i = 0; i < count; ++i) MEM32(g_esp + 4u + 4u * (uint32_t)i) = va_arg(list, uint32_t);
    va_end(list);
    shim->fn();
    g_esp = esp;
    return g_eax;
}

/* A name argument as text, "#n" for an atom; the caller frees it. */
static char *name_text(uint32_t name, int wide)
{
    if (name < 0x10000u) {
        char number[16];
        snprintf(number, sizeof number, "#%u", name);
        return strdup(number);
    }
    char *text = wide ? void_wstr_utf8(name) : void_astr_utf8(name);
    return text ? text : strdup("");
}

/* ------------------------------------------------------------ properties */
/* Window.dll keeps the C++ object of a window in a property. */
typedef struct { uint32_t window, value; char name[60]; } property;
static property properties[256];
static pthread_mutex_t property_lock = PTHREAD_MUTEX_INITIALIZER;
enum { READ, WRITE, REMOVE };

static uint32_t property_access(int wide, int action)
{
    char *name = name_text(ARG(1), wide);
    property *found = NULL, *empty = NULL;
    uint32_t result = 0;
    pthread_mutex_lock(&property_lock);
    for (size_t i = 0; i < sizeof properties / sizeof *properties && !found; ++i) {
        property *p = &properties[i];
        if (!p->window) { if (!empty) empty = p; }
        else if (p->window == ARG(0) && !strcasecmp(p->name, name)) found = p;
    }
    if (action == WRITE) {
        if (!found && empty && ARG(0)) {
            found = empty;
            found->window = ARG(0);
            snprintf(found->name, sizeof found->name, "%s", name);
        }
        if (found) { found->value = ARG(2); result = 1; }
    } else if (found) {
        result = found->value;
        if (action == REMOVE) found->window = 0;
    }
    pthread_mutex_unlock(&property_lock);
    free(name);
    return result;
}
WINAPI_EXPORT(U32, SetPropA, 3) { return property_access(0, WRITE); }
WINAPI_EXPORT(U32, SetPropW, 3) { return property_access(1, WRITE); }
WINAPI_EXPORT(U32, GetPropA, 2) { return property_access(0, READ); }
WINAPI_EXPORT(U32, GetPropW, 2) { return property_access(1, READ); }
WINAPI_EXPORT(U32, RemovePropA, 2) { return property_access(0, REMOVE); }
WINAPI_EXPORT(U32, RemovePropW, 2) { return property_access(1, REMOVE); }

/* --------------------------------------------------------------- windows */
/* Asked for the system's control classes (EDIT, LISTBOX...), which Window.dll derives its own from. */
static uint32_t class_info(int wide)
{
    static uint32_t procedure;
    if (!procedure) procedure = void_thunk(void_shim_find(U32, "DefWindowProcW", 0)->fn, "DefWindowProcW");
    char *name = name_text(ARG(1), wide);
    if (void_verbose) void_log("[game] GetClassInfoEx %s", name);
    free(name);
    memset(GPTR(ARG(2) + 4), 0, 44);
    MEM32(ARG(2) + 8) = procedure;
    MEM32(ARG(2) + 40) = ARG(1);
    return 1;
}
WINAPI_EXPORT(U32, GetClassInfoExA, 3) { return class_info(0); }
WINAPI_EXPORT(U32, GetClassInfoExW, 3) { return class_info(1); }

WINAPI_EXPORT(U32, RegisterWindowMessageW, 1)
{
    char *name = name_text(ARG(0), 1);
    size_t size = strlen(name) + 1;
    uint32_t room = ((uint32_t)size + 3u) & ~3u, before = g_esp;
    g_esp -= room;
    uint32_t text = g_esp;
    memcpy(GPTR(text), name, size);
    free(name);
    uint32_t id = ask(U32, "RegisterWindowMessageA", 1, text);
    g_esp = before;
    return id;
}
WINAPI_EXPORT(U32, GetParent, 1) { return ask(U32, "GetWindowLongA", 2, ARG(0), (uint32_t)-8); }
WINAPI_EXPORT(U32, SetParent, 2)
{
    uint32_t window = ARG(0), parent = ARG(1);
    return ask(U32, "SetWindowLongA", 3, window, (uint32_t)-8, parent);
}
WINAPI_EXPORT(U32, GetDlgCtrlID, 1) { return ask(U32, "GetWindowLongA", 2, ARG(0), (uint32_t)-12); }
WINAPI_EXPORT(U32, DefMDIChildProcA, 4) { return ask(U32, "DefWindowProcA", 4, ARG(0), ARG(1), ARG(2), ARG(3)); }
WINAPI_EXPORT(U32, DefMDIChildProcW, 4) { return ask(U32, "DefWindowProcW", 4, ARG(0), ARG(1), ARG(2), ARG(3)); }
WINAPI_EXPORT(U32, GetMessageTime, 0) { return ask(K32, "GetTickCount", 0); }
WINAPI_EXPORT(U32, BringWindowToTop, 1) { return ask(U32, "IsWindow", 1, ARG(0)); }
WINAPI_EXPORT(U32, IsWindowEnabled, 1) { return ask(U32, "IsWindow", 1, ARG(0)); }
CONST(U32, EnableWindow, 2, 0)
CONST(U32, BeginDeferWindowPos, 1, 1)
CONST(U32, EndDeferWindowPos, 1, 1)
CONST(U32, EnumChildWindows, 3, 1)
CONST(U32, FindWindowExA, 4, 0)
CONST(U32, FindWindowExW, 4, 0)
CONST(U32, WindowFromPoint, 2, 0)
CONST(U32, AttachThreadInput, 3, 1)
CONST(U32, SendMessageTimeoutW, 7, 0)
CONST(U32, SetKeyboardState, 1, 1)
CONST(U32, MapVirtualKeyW, 2, 0)
CONST(U32, GetKeyNameTextW, 3, 0)
CONST(U32, MessageBeep, 1, 1)

/* ----------------------------------------------------- dialogs and menus */
CONST(U32, CreateDialogIndirectParamA, 5, 0)
CONST(U32, CreateDialogParamA, 5, 0)
CONST(U32, CreateDialogParamW, 5, 0)
CONST(U32, DialogBoxParamA, 5, 0xFFFFFFFFu)
CONST(U32, LoadMenuA, 2, 0)
CONST(U32, LoadMenuW, 2, 0)
CONST(U32, CreatePopupMenu, 0, 0)
CONST(U32, DestroyMenu, 1, 1)
CONST(U32, SetMenu, 2, 1)
CONST(U32, GetSubMenu, 2, 0)
CONST(U32, GetMenuItemCount, 1, 0)
CONST(U32, GetMenuItemInfoA, 4, 0)
CONST(U32, GetMenuItemInfoW, 4, 0)
CONST(U32, SetMenuItemInfoA, 4, 0)
CONST(U32, SetMenuItemInfoW, 4, 0)
CONST(U32, InsertMenuItemA, 4, 0)
CONST(U32, GetMenuState, 3, 0xFFFFFFFFu)
CONST(U32, TrackPopupMenu, 7, 0)
CONST("comdlg32.dll", ChooseColorA, 1, 0)
CONST("comdlg32.dll", GetSaveFileNameA, 1, 0)

/* --------------------------------------------------------------- drawing */
CONST(U32, GetUpdateRect, 3, 0)
CONST(U32, FillRect, 3, 1)
CONST(U32, DrawEdge, 4, 1)
CONST(U32, DrawFocusRect, 2, 1)
CONST(U32, DrawTextW, 5, 0)
CONST(U32, DrawTextExA, 6, 0)
CONST(U32, DrawTextExW, 6, 0)
CONST(G32, CreatePen, 3, SOMETHING)
CONST(G32, CreateCompatibleBitmap, 3, SOMETHING)
CONST(G32, CreateDIBitmap, 6, SOMETHING)
CONST(G32, BitBlt, 9, 1)
CONST(G32, StretchBlt, 11, 1)
CONST(G32, PatBlt, 6, 1)
CONST(G32, LineTo, 3, 1)
CONST(G32, MoveToEx, 4, 1)
CONST(G32, Rectangle, 5, 1)
WINAPI_EXPORT(G32, GetObjectA, 3) { if (ARG(2)) memset(GPTR(ARG(2)), 0, ARG(1)); return ARG(1); }
WINAPI_EXPORT(G32, GetTextExtentPoint32A, 4) { MEM32(ARG(3)) = 8 * ARG(2); MEM32(ARG(3) + 4) = 16; return 1; }

/* ------------------------------------------------------------- controller */
RAW_EXPORT("xinput9_1_0.dll", XInputGetState)
{
    static const void_shim *shim;
    if (!shim) shim = void_shim_find("xinput1_3.dll", "XInputGetState", 0);
    shim->fn();                                            /* takes the arguments and pops them itself */
}

/* ---------------------------------------------------------------- system */
CONST(K32, GetModuleHandleExW, 3, 0)
CONST(K32, GlobalDeleteAtom, 1, 0)
WINAPI_EXPORT(K32, GlobalAddAtomW, 1) { static uint32_t atom = 0xC000; return atom < 0xFFFF ? atom++ : 0; }
WINAPI_EXPORT(K32, GetWindowsDirectoryW, 2) { return void_utf8_to_gw("C:\\Windows", ARG(0), ARG(1)); }
CONST(S32, SHGetSpecialFolderLocation, 3, E_FAIL_)
CONST(S32, SHGetPathFromIDListW, 2, 0)
CONST(S32, SHGetMalloc, 1, E_FAIL_)
CONST(S32, ShellExecuteA, 6, 2)                            /* file not found: no browser is opened */
CONST(S32, Shell_NotifyIconA, 2, 1)
WINAPI_EXPORT(K32, GetProcessWorkingSetSize, 3) { MEM32(ARG(1)) = 0x01F40000; MEM32(ARG(2)) = 0x09B48000; return 1; }
WINAPI_EXPORT(K32, MoveFileExW, 3)
{
    /* The C runtime's rename: MOVEFILE_COPY_ALLOWED, which leaves an existing target alone as MoveFile does. */
    if (ARG(2) & ~2u) void_fatal("MoveFileExW with flags %X", ARG(2));
    return ask(K32, "MoveFileW", 2, ARG(0), ARG(1));
}
WINAPI_EXPORT(K32, SystemTimeToTzSpecificLocalTime, 3)     /* for the time zone the host has */
{
    uint32_t from = ARG(1), to = ARG(2), before = g_esp;
    g_esp -= 16;
    uint32_t utc = g_esp, local = g_esp + 8;
    uint32_t done = ask(K32, "SystemTimeToFileTime", 2, from, utc) && ask(K32, "FileTimeToLocalFileTime", 2, utc, local)
                    && ask(K32, "FileTimeToSystemTime", 2, local, to);
    g_esp = before;
    return done;
}
WINAPI_ORDINAL("comctl32.dll", InitCommonControls, 17, 0) { return 0; }
