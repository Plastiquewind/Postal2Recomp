# POSTAL 2 Android port: notes for agents

A native Android ARM64 port of POSTAL 2 (Steam PC build, app id 223470): the game's x86 executable and DLLs are statically recompiled to C, compiled
for ARM64 with a Win32 / Direct3D 9 host, and rendered through DXVK (on the device's Vulkan driver or a bundled Mesa
Turnip, or Mesa PanVK on Mali GPUs) or OpenGL ES. The architecture and pitfalls shared by every port are in
[android-port-devkit](https://github.com/Plastiquewind/android-port-devkit): read its `docs/ARCHITECTURE.md` and
`docs/PITFALLS.md` from a clone next to this repository (`../android-port-devkit/docs/`), or on GitHub where there is
none.

## Layout

`android/game` is the game layer (`port_game.h`, `game.c`, wraps, `build.json`), `android/app` the game's Java,
`android/port.json` the launcher spec, `config/` the pinned inputs, `tools/` this game's tools, `tests/` this game's
tests. `ext/` holds the shared repositories as git submodules (clone with `--recursive`), each with its own
`CLAUDE.md`:

| Folder | Repository |
| --- | --- |
| `ext/android-win32-d3d9-host` | Plastiquewind/android-win32-d3d9-host |
| `ext/android-port-native-libs` | Plastiquewind/android-port-native-libs |
| `ext/x86-recomp-lifter` | Plastiquewind/x86-recomp-lifter |
| `ext/android-port-launcher` | Plastiquewind/android-port-launcher |
| `ext/android-port-app` | Plastiquewind/android-port-app |
| `ext/android-port-build` | Plastiquewind/android-port-build |

The android-port-devkit plugin has procedures for this work (`new-port`, `analyze-and-lift`, `device-loop`,
`triage-crash`, `relift-function`, `implement-win32-api`, `perf-profile`, `release`, `try-changes`).
`.claude/settings.json` enables it for this repository, so Claude Code offers to install it on the first session
here; by hand it is `/plugin marketplace add Plastiquewind/android-port-devkit` and
`/plugin install android-port-devkit@android-port-devkit`.

At the start of port work, load the devkit's `orchestrate` skill and follow it: it says which model each phase
needs (Opus for a first lift and first device run and for crashes the usual causes do not explain, Sonnet for routine
work) and which of the plugin's subagents (`port-scout`, `device-runner`, `port-builder`, `perf-runner`,
`crash-analyst`, `change-reviewer`) takes which piece. A skill cannot change the session's own model: when the phase
needs a stronger one, say so and let the user switch.

## Build

```powershell
python ext/android-port-native-libs/tools/fetch_panvk.py   # once: the PanVK driver for Mali GPUs
python tools/check_toolchain.py                         # an APK without the game
python tools/lift_postal2.py [--module NAME]             # analysis/ and generated/, from the installed Steam game
python ext/android-port-build/tools/make_pe_tables.py   # after any lift
python tools/protocol_plans.py                          # after any lift, about 5 minutes and 2 GB of memory
python ext/android-port-build/tools/build_apk.py        # build/apk/postal2.apk, build/android/libpostal2.so
```

A full build of a large game takes about 15 minutes; run long builds in the background. The analysis inputs and
`generated/` come from the user's own game files; they never go into git.

## Device

Package `com.postal2recomp.port`; userdata in `/sdcard/Android/data/com.postal2recomp.port/files/userdata` (log `postal2.log`, crash journal
`postal2-crash.txt`, logcat tag `Postal2`); game data in `/sdcard/Postal2/game`. Follow the devkit's `device-loop` skill:

- `adb shell df -h /data` before every install; stop when space is short.
- `adb install -r --no-incremental build/apk/postal2.apk`. Never uninstall and never lower the versionCode: both delete the
  player's saves and configuration.
- Do not delete or change anything on the device beyond the install without asking.

## Rules

- **Names are the user's call.** Ask before naming a new repository, package, tag or release, and before creating or
  publishing anything on GitHub. Commit locally; push only when asked.
- **New features are planned first.** Before building something new, or changing how something looks or behaves for
  players, show a short plan and, for anything visible, a mockup, and wait for the user's approval of both: no branch
  and no code before it, also when a ticket describes the feature. Bug fixes, routine work and changes the user has
  already spelled out go ahead. The devkit's `plan-feature` skill has the procedure.
- **Shared repositories stay game-neutral.** Code, comments, tests and docs under `ext/` must not name this game or
  any other port, except the existing credits in READMEs and `THIRD_PARTY_NOTICES.md`. Code about this game goes into
  `android/game`, `android/app`, `tools/` or `tests/` here.
- **Submodule workflow.** `ext/<name>/` is a checkout of its repository. A change to shared code is committed inside
  it (`git -C ext/<name> switch main` first; a submodule starts on a detached HEAD), then the new pin is committed
  here on its own. Pushing the shared repository is the user's decision and comes before pushing a pin that names it.
  Move a pin to the latest main with `git submodule update --remote ext/<name>` and commit it.
- **Shared changes reach the other ports.** A change under `ext/` is picked up by every other port when it moves its
  pin. Before changing shared code for this game, prefer a game-layer hook or setting here; if the shared code must
  change, follow the "Existing ports run on this code" rule in that repository's `CLAUDE.md` (current behaviour
  stays the default, nothing the other ports use is renamed or removed, the change is checked in the other ports).
- **Moving a pin can change this game.** Other ports change the shared repositories too. After moving a pin, read the
  shared repository's log since the old pin, build, and run the game before committing the new pin.
- **`generated/` is output.** Fix the lifter, the inputs or the game layer, then lift again; never edit lifted C.
- **No game content in git**: no executables, DLLs, assets, analysis output or lifted C, and no keys (`keys/`,
  `local.json`).
- Documentation in plain English prose.

## Game specifics

<!-- Facts about this game that the code does not make obvious: crashes and their causes, settings that must keep a
     value, hooks and why they exist. -->

- The game is Unreal Engine 2 and draws through `D3DDrv.dll`, which uses **Direct3D 8**. `"direct3d8": true` in
  `android/game/build.json` brings DXVK's d3d8 library along: `dxvk/bridge8.cpp` in android-port-native-libs and
  `host/d3d8_dxvk.inc` in the host, both on `main` since 2026-12-28. The host's own OpenGL ES
  renderer draws it too (`host/d3d8_*.inc`); `VOID_RENDERER` chooses, and anything but `dxvk` is OpenGL ES.
- `System/*.dll` and `System/Postal2.exe` import `MSVCR120.dll` and `MSVCP120.dll`. Both are lifted, from the copies in
  `C:/Windows/SysWOW64`, pinned by hash like the game's files.
- The modules lie at fixed addresses (`0x98000000` and up, `config/modules.json`). The executable is large-address-aware, so
  addresses above 2 GB are valid.
- `tools/lift_postal2.py` changes one jump in the engine's memcpy (`plain_copies` in `config/modules.json`), which
  otherwise jumps into the middle of a row of instructions.
- The two runtimes keep their read-only data inside `.text` (`merged_rdata` in `config/modules.json`), so some of their
  strings and tables are lifted as if they were code. Those bodies are never called; they are most of the explicit traps
  that `audit_traps.py` counts there.
- Not lifted: `OpenGLDrv.dll`, `Editor.dll`, `UWeb.dll`, `encvag.dll`, `DefOpenAL32.dll`, `steam_api.dll`. The 10 functions
  that `Engine.dll` imports from `steam_api.dll` are answered as without Steam (`android/game/steam.c`).
- The physics code calls `_setjmp3` and `longjmp`. The driver puts a landing pad into the two functions that do
  (`setjmp_calls` in `config/modules.json`, `android/game/guest_setjmp.h`). The macro's name starts with
  `RECOMP_EH_ENTER`, which makes the optimising passes keep those two on the safe path.
- The plans of the optimised build come from `tools/protocol_plans.py`, not from the shared `call_protocol.py`: 13 functions
  of the two Microsoft runtimes jump into the middle of another one's frame, which only this game's tool knows. The
  optimised build decodes all music exactly like the originals (`tests/test_music_decoder.py`); it ran on the Retroid
  on 2026-12-27 in the main menu and four levels without a crash, for less than a minute each. The physics code's `longjmp` was
  not seen in those runs. `--no-call-protocol` builds the plain one, to compare.
- The processor has to be an Intel one with SSE2 and nothing newer (`android/game/cpu.c`): the 3DNow! code of
  `D3DDrv.dll` and the SSE4.2 code of `msvcr120.dll` are not lifted.
- `android/game/desktop.c` answers what the engine's window classes ask of a desktop. Most of it does nothing on purpose.
- State on 2026-12-27: on the Retroid Pocket 5 with Turnip, the main menu and the start of `suburbs-3` draw correctly by eye
  at 60 frames a second in 1920 x 1080; OpenGL ES gives the same pictures there and in `forest`, `ngt-suburbs-1` and
  `EastMall`. The controller works there in the main menu, the pause menu and play (sticks, right trigger, RB, Start, A, B,
  D-pad). Sound reaches Android's mixer without
  gaps, stops on Home and resumes on return, by Android's own counters, and the user found it good by ear.
  The start of `suburbs-3`, looking towards the house and the town, is limited by the game's one thread: 41 to 47 frames a
  second with the plain build, 49 to 55 with the optimised one (two runs). Its profile there is flat; the largest single
  function (`sub_984705D0`, `Engine.dll`) has 8%. Forest and mall hold 60, `ngt-suburbs-1` 57 to 59.
- On-screen controls: the shared `TouchPad` with this port's own places, swipes sent as mouse movement (`LOOK_SPEED` in
  `GameActivity.java`), a finger on LT or RT that also turns the view, LS (crouch) that stays held after one tap until the
  next or a menu, and only the D-pad, A and B in menus (B is the only way
  back there). `android/game/play_state.c` tells play from menus, the map and films, and puts the cursor of the menus where a
  finger is: the game adds up scaled mouse movement itself and never asks Windows for the pointer. The map ignores buttons
  until its errands are written, then shows "Press ... to continue". The user played with sound and
  touch on the Retroid on 2026-12-27 and found both good, then chose the present places (LT above RT, LB and RB below it, LS
  and RS mirrored), which were tried there with injected touches. The game's weapon list appears under LS and RS for a moment.
  Screens narrower than 1.75:1 get other places for LB and RB; no such device was tried, nor any phone.
- **Launcher art and loading screen** (approved and built 2026-12-28; launcher and both start pictures seen on
  the Retroid that day, the Russian one only in the PC test): `tools/launcher_art.py` makes the icon
  (the P and the 2 of the game's title) and the launcher's background from the installed game at build time. The background's
  stone is only in the English `Textures/P2Misc_Full.utx`; with another language installed the tool takes the copy in
  `game_pc/english/Textures`. Until the first frame `GameActivity` shows the picture the PC game shows at its start, from the
  player's folder or ZIP (`android/game/splash.c`): `System/Postal2Splash.bmp`, or Paradise Lost's own.
- **Game language and Steam download** (approved and built 2026-12-28): `app.steam` in `android/port.json` offers
  POSTAL 2, Paradise Lost and the five languages, from the player's own library. A language lies in
  `languages/<id>/` of the game folder and changes no file of the game: `game_files.c` hands the one chosen in the launcher
  (`PORT_OPTION_GAME_LANGUAGE`) to the host, which reads it behind `userdata/Overlay` and before the game
  (`void_files_set_base_overlay`). One that is not there means English. Paradise Lost's saves and settings stay when it is deleted.
  The launcher only looks whether `languages/<id>/` is there; no Steam is needed for that. A PC folder that is Russian itself has
  no such folder: there `InstalledCountry` in `System/Version.ini` (US, RU, ZH, ES, TR or PT, from Steam's checksums) tells the
  launcher the language (`own` in `app.steam.extras`), and the others are greyed, because a language package would leave most of
  the Russian texts and speech in place. `game_files.c` keeps to the same rule when another language had been chosen before; its list
  of countries and the one in `port.json` belong together. Seen on an emulator on 2026-12-28 with stand-in files, not yet with
  a real Russian folder, nor with a ZIP that stays packed.
  The game chooses between the English speech with its additional lines and a translated one (`bLocalizedDialog`) when the country in
  `Version.ini` is another than `SavedCountryCode`, but saves the country only at a clean end. After a killed app English kept the
  Russian choice, so `game_files.c` writes both lines before the game looks. Tried on the Retroid in both directions.
  A release with `app.steam` needs the user's separate yes.
  Tried on the Retroid on 2026-12-28: Russian (381 MB download, about a minute) came complete, all 145 files as in Steam's list
  (which gives empty files a checksum of zeros), and the start picture and the main menu are Russian. The user
  has since said that Russian works. For Chinese, Steam answered for both packages, the one of Paradise Lost's licence included; it was not
  downloaded. Paradise Lost was deleted in the launcher there and downloaded again (1.3 GB in about 3 minutes 20 seconds, with a pause
  and a closed launcher in between): all 448 files the launcher takes match Steam's list, the 21 Windows programs are left out,
  its saves and settings stayed byte for byte, and it starts to its main menu. Not tried: loading a save or a level after that,
  and an account without Paradise Lost.
  POSTAL 2 and Paradise Lost were downloaded together to an empty Galaxy S21 the same day (2.9 GB, 6.6 GB on the device, about 9
  minutes with the interruptions). A pause, half a minute without a network (blocked for the app, Wi-Fi itself stayed on) and a
  force stop each went on where they were. All 941 files equal those of the PC or of the Retroid by checksum. The first sign-in there
  failed twice with "Steam cannot be reached" before it worked; the cause was not looked for.
- **Languages on the PC:** Steam's language packages replace files, so one installation has one language. The Russian one (depot 223479,
  compared on 2026-12-28) brings 145 files, 614 MB: `.int` texts and `Localization.txt` in `System`, the disclaimer
  `Postal2Splash.bmp`, 15 sound and 19 texture packages. `Shell.u`, the programs and the DLLs stay the same, so
  `game_files.c` and the lifted code fit it. Its Paradise Lost package holds only a `Version.ini`.
  Checked against Steam on 2026-12-28 (file lists and samples, read-only): Simplified Chinese 223481 (838 MB, with voices), Spanish 223483,
  Turkish 223484 and Portuguese 223485 (259 MB each, texts and textures only) bring no programs, maps or `Shell.u` either, and each
  has its own disclaimer picture. Paradise Lost has a Chinese package of its own (360965, 167 MB). The subtitles' language is
  a setting of its own in the game's menu.
- **Steam downloads:** all 100 sampled parts of each language package are packed with LZMA; the base game's (223478, 223474) are LZMA
  with some Zstandard and ZIP. Paradise Lost (360960, 3.0 GB, download 1.3 GB, all below `Paradise Lost/`) is LZMA in 500 samples, its
  Windows programs with their `Default.ini` and `DefUser.ini` (360961) LZMA and Zstandard; Steam gives an owner of the add-on the
  keys of both. The launcher unpacks all three.
- **Steam Cloud saves** (approved and built 2026-12-28): `app.steam.saves` names `Save/*.usa` and `System/SavedGameInfo.ini` below
  `%GameInstall%`, the places where Steam's Auto-Cloud keeps them on the PC. Paradise Lost has the same below `Paradise Lost/` (`PLSave/*.usa`, `System/SavedGameInfo.ini`).
  Steam also lists old saves of the Linux version (`%LinuxHome%`), which are left out. **A build with this on uploads by itself on a signed-in device**, after the game and when
  the launcher is opened, so follow the devkit's `steam-integration` skill before any test. The file `SteamCloud.id` in the game folder marks it for the sync.
  Tried on the Retroid that day: the question about different saves, all nine files equal to the PC's by checksum after choosing Steam, two
  PC saves loaded and played, and the first real upload: one new save (`Save12.usa`) and the slot list, fetched back from Steam and equal byte for byte.
  Fetching all saves (68 MB) takes 10 to 20 seconds there. The window shows how much is there, and the game waits as long as something arrives
  (tried with a slowed download, 54 seconds); "Play without sync" starts it at once.
  A question is decided for all files at once: slots that only the other side had are then missing from the game's list, because `SavedGameInfo.ini` holds
  the names of all slots; the old list stays in `userdata/SteamCloud.conflicts`. The user loaded the uploaded save on the PC. Not tried: offline play,
  another game folder on a device. A game played from a stored ZIP is not synced.
  Paradise Lost (approved and built 2026-12-28): one question covers both games, and the launcher writes "Save21.usa (Paradise Lost)". Tried on the Retroid:
  the switch from the main menu, a load and a save there, and the upload of its two saves, fetched back and equal. With its folder moved aside
  (uploads refused), nothing was deleted in the cloud and missing saves came back. The user loaded one on the PC. Not tried: a question with both games in it.
  Since 2026-12-28 Steam's log on the PC also shows rules for `%LOCALAPPDATA%/POSTAL2/Saved/SaveGames` and `POSTAL2/ParadiseLost/Saved/SaveGames`, empty so far: when an
  update of the game moves its saves there, `app.steam.saves` no longer fits.
  In tests by adb: a launcher that has something to sync starts by itself, and "Sync now" is then "Stop" in the same place.
- **Languages of the launcher:** English, Russian, German and Polish, chosen on the About page ("System" follows the device), whatever
  the game speaks. New texts in `android/port.json`, `GameActivity` and `GameWatchActivity` need all four.
- The pause menu's last entry (`DesktopQuitText`) has no translation in any of Steam's language packages. `game_files.c` adds the
  main menu's word for "Exit" to a copy of the language's `System/shell.int`; in Turkish, where that equals the entry above it,
  "Oyundan Çık". Tested on the PC with the real Russian file, not yet seen in the running game. Paradise Lost's menus stay English
  in every language but perhaps Chinese, because Steam has no texts for them.
- Launcher options: only what the game's own menus cannot change (the user's decision, 2026-12-28). Resolution, brightness
  and detail are in the game's Video and Performance menus, so the launcher has the game language, the frame rate limit and no resolution or
  graphics option. Measured on the Retroid in the main menu: 30, 45 and 60 with OpenGL ES, 30 with Turnip. Rates above 60 were
  not tried. The game's resolution list changes the picture at once with both renderers.
- The settings menu over the running game is the shared `OverlayMenu` (approved and built 2026-12-28): the frame rate limit, the
  FPS counter, the on-screen controls and their opacity, all at once in effect, and the editor for the buttons' places
  (`userdata/touch-layout.txt`). The renderer needs a new start and stays in the launcher; the game sets no rumble (`WinDrv.dll`
  imports only `XInputGetState`), and the camera is swipes only. Back opens this menu and no longer reaches the game as
  Escape; a short Select reaches it when the button is let go. Tried on the Retroid with OpenGL ES and Turnip, in `suburbs-3`, over
  the pause menu and in Paradise Lost's main menu: the game and its sound stand still, also after Home, and held or pressed
  buttons and sticks do not reach the game. After the menu closes, the map's "Press ... to continue" showed keyboard keys instead
  of the pad's button; whether the next press on the pad brings that back was not looked at.
- Sound: `ALAudio.dll` loads `DefOpenAL32.dll`, which `port_game_dll_aliases` turns into the host's OpenAL Soft. It opens
  the device by an old Windows name (`DirectSound`), which the host takes for the default one. Music is Ogg Vorbis,
  decoded by the lifted DLLs; `python tests/test_music_decoder.py` compares them with the originals on the PC (needs a
  library build and WSL with aarch64 emulation).
- Never pipe `dumpsys media.audio_flinger` into a command that may stop reading early (`head`, a failing `grep`): on the
  Retroid that kills the Android sound service. After four such restarts on 2026-12-27 the fast (MMAP) sound output failed at
  every start (`MMAP pcm_start failed`, `context creation failed`) and the game ran silent. Write the dump to a file first.
  A restart of the device ended that: Android then refused the MMAP path when it was opened (status -38) and gave the game the
  normal output instead, with about 90 ms of latency.
- **PanVK (Mali GPUs), experimental, runs this game** (2026-12-28, Galaxy S21 with a Mali-G78, Android 15): the same launcher
  entry and driver as in the other ports; Direct3D 8 reaches it through the same DXVK. The pictures are right by eye in the main
  menu, `suburbs-3`, `EastMall`, `forest` and `ngt-suburbs-1`, and Paradise Lost starts to its title. Menus, mall, forest and the start
  of `suburbs-3` hold 60; turned right by two swipes there it gave 39 to 59, `ngt-suburbs-1` 49 to 60, limited by the game's one
  thread. The same view changes that much within minutes, so compare long runs only. One run of about five minutes in
  `ngt-suburbs-1` had no crash. The game took about 1.5 GB (PSS), with OpenGL ES 1.6 to 1.9. Not tried: playing on, films,
  a loaded save, other Mali GPUs. The launcher never chooses PanVK by itself: a Mali phone starts with OpenGL ES.
- **Changing the resolution after loading a save ended the game** with Turnip until 2026-12-28 (`CreateDevice failed
  (D3DERR_NOTAVAILABLE)`, exit code 1). The engine makes a new Direct3D device at each change. DXVK's Direct3D 8 layer kept one
  reference too many on each pixel shader, so the old device and its swap chain stayed on the window; the overlay in
  `tools/build_dxvk.py` of android-port-native-libs corrects that. On the Retroid three changes in a row in a loaded save, and
  playing on, work since then. OpenGL ES did not have the fault (one change in the same save).
- **All shared repositories are pinned on their `main`** since 2026-12-28 (the user's decision). Until then Turnip was held at the version
  before `patches/mesa/0003-turnip-continue-after-gpu-hang.patch`; with `main` that patch is in this port too. The main menu ran with it
  on the Retroid for about 40 seconds.
- **Speed (2026-12-30):** `android/game/view_tests.c` does seven small functions
  of the engine and the renderer by hand (boxes, balls and hidden objects in view, matrix products, copies); in the profile of 2026-12-27
  they and what they call were about a quarter of the game's thread. `python tests/test_view_tests.py` compares them with the lifted
  originals on random numbers. `POSTAL2_VIEW_TESTS=original` in `userdata/env.txt` turns them off, `=check` does both and logs differences.
  `statistics_clocks` in `config/modules.json` lists 80 readings of the processor's clock that only feed the engine's `stat` pages;
  `tools/lift_postal2.py` lifts them as 0, so the times on those pages mean nothing.
  Measured on the Retroid that day at the start of `suburbs-3`, 40 seconds a view, turned right by two swipes: the game's thread
  took 13.4 to 13.8 ms a frame instead of 17.4 with Turnip (60 frames a second instead of 57) and 13.3 instead of 16.5 with
  OpenGL ES. With `=original` it took 16.4, so most of the gain is the seven functions. `=check` compared 48 million boxes, 25 million
  hidden objects and 7 million balls there without a difference. The user played this build on 2026-12-30
  and found it fine. Not measured: other levels, long runs, Mali.
- **Long frames in fights (2026-12-31):** a profile of 15 seconds of a fight in `Highlands` on the Retroid with Turnip (596 frames, median
  21 ms) showed two causes. The four longest frames, 68 to 86 ms, each held 46 to 49 ms of `ULevel::CleanupDestroyed`, which goes through all
  variables of the level's objects once 128 of them were removed. `android/game/clean_up.c` does that search by hand;
  `python tests/test_clean_up.py` compares it with the lifted original, and `POSTAL2_CLEAN_UP=hand` in `userdata/env.txt` turns
  it on. It is off since 2026-12-31: a test build with it crashed that day with a null call in `AActor::execCollidingActors`, cause open.
  Played with it on the Retroid that day for about 155 seconds in `Highlands` with Turnip: 2 frames of 70 ms or more in play (127 and
  145 ms, cause not known), where three sessions before it had 14 to 34 in 70 to 155 seconds. In the stretches that ran at 30 to 52 frames a second there was
  none in 45 seconds; the four earlier sessions had 10 to 16 a minute there. The fights were not the same. The other cause is open: `AController::execFindRandomDest` ran in 152 of the frames and took about 15 ms
  each time, nearly all of it in `APawn::actorReachable` and the collision checks below that.
  To profile, the APK has to be debuggable, which the release-signed one is not: build one with `android:debuggable="true"` in the manifest and
  `--output`, give its receipt to `profile_cpu.py`, and put the normal APK back afterwards.
- **Open: the D-pad changes values in the Video menu.** Moving up or down past a list or a slider also changes it: window
  mode, brightness, contrast and gamma each moved on. Seen on the Retroid on 2026-12-28 with injected presses; the cause and
  whether Windows does the same are not known. Those presses may have carried a stray number pad 6 ("Injected gamepad presses"
  below), which could be what moved the values: try again with plain presses or a real D-pad first.
- `android/game/game_files.c` changes the game's files before the game opens them; `python tests/test_game_files.py` checks it
  on the PC. A changed copy of `System/Shell.u` in `userdata/Overlay` leaves the advertisement and the web buttons out of the
  main menu and "Use OpenGL Renderer" out of the Video menu, says "Exit" instead of "Quit to Desktop" in the pause
  menu, and drops "Yes + Create Shortcut" before Paradise Lost. `Paradise Lost/System/Shell.int` replaces the texts of the two
  questions before Exit and Quit Game there, so it gets a changed copy as well. The OpenGL checkbox made every later start end with code 1, because
  `OpenGLDrv.dll` is not lifted; so `System/Postal2.ini` also gets `D3DDrv.D3DRenderDevice` back at each start when it names
  the OpenGL one. Checked on the Retroid on 2026-12-28, with Restore Defaults and Apply Changes in that menu.
- To start in a level, put this line into `userdata/env.txt`; the map has to come before the switches:
  `VOID_COMMAND_LINE="C:\Games\POSTAL2Complete\System\Postal2.exe" suburbs-3.fuk -nostartupmovies`. Without the launcher,
  `VOID_RENDERER=dxvk`, `VOID_DXVK_TURNIP=1` and `VOID_VULKAN_DRIVER=turnip` there choose Turnip.
- The game has its own Xbox controller support (XInput, `xinput9_1_0.dll`), with the bindings in `System/User.ini`. It
  asks for a controller once, when `WinDrv.dll` creates its window, and then sets `UseJoystick` and `UseXboxJoystick` in
  `System/Postal2.ini` itself. So `GameInput.java` announces an attached pad before the game starts; a pad first
  connected later works only after a restart, unless the game has seen one before. The game sets no rumble.
- Two of the engine's own switches: `-lazy` loads sounds when first used, `-norunaway` lets the
  `LowerParadise3` level start (its scripts pass the engine's limit of a million steps in one frame). Neither is set
  here; test before adding one.
- **Paradise Lost** runs on the same lifted code: its `ParadiseLost.exe` and DLLs are byte for byte the main game's (SHA-256,
  2026-12-28), and only the program's name and folder decide which settings, menus, maps and saves the engine takes. The main
  menu's entry calls `UWindowsClient::LaunchDLC`, which ends in `ShellExecuteW`; `android/game/program.c` leaves a note in
  userdata, `GameActivity` has the launcher start the game again, and that start names the other program
  (`port_game_program` in the host). To start it by hand, `touch userdata/next-program` less than a minute before. The game
  offers it only when `Paradise Lost/` is in the game folder. `python tests/test_program.py` checks this on the PC.
- **Multiplayer** (`ShareThePain`, a program and DLLs of its own) is out for now, by the user's decision (2026-12-28): no menu
  entry, also after the console's `ShowMP`, and the launcher's cleanup offers the folder. The game plays without it.
- **Loading a second save** in one run opened the level that was already there, whatever save was chosen (found by the user on the
  Retroid on 2026-12-31). The engine opens a copy of each save, `System/LoadMe_0.usa`, and a level still in memory under
  that name is taken instead. `android/game/loads.c` keeps such a copy from being deleted, and the engine then takes
  `LoadMe_1`; `python tests/test_loads.py` checks which copies stay. Tried there the same day with five loads in one run, from
  play and from the main menu: each opened its own save, and the old levels left memory at a later load.
- **Achievements** are the game's own as well as Steam's. This version always calls itself a Steam build and then reads them
  from Steam at each start, so without Steam they were forgotten. `steam.c` answers `LevelInfo.IsSteamBuild` with no: they come
  from `[...AchievementManager]` in the settings, where the game already writes them. That also removes "Purge Workshop".
  Seen on the Retroid on 2026-12-28: unlocked ones show in the list after a start. The engine then logs "INVALID STATS" warnings,
  which are about Steam's copy only.
  The script writes all counts into the settings after every counted kill. In a session of the user's on the Retroid (2026-12-30,
  about 13 minutes) 22 long frames of 72 to 240 ms had such writings in them. `stat_saves.c` lets these wait for the next menu, map or film,
  another level, a saved game, the background or the end; an unlocked achievement is still written at once. A crash or a killed
  app loses the counts since the last writing, also one killed while the settings menu is over the game.
  `POSTAL2_STAT_SAVES=original` in `userdata/env.txt` writes every time; `python tests/test_stat_saves.py` checks the rules on the PC.
  Played on the Retroid on 2026-12-31 for about four minutes with Turnip, mostly fights in `Highlands`: 46 changes in two writings of 17 and
  19 ms, both in the pause menu, and the counts are in the settings. So the writing was only a part of those long frames: 10 of the 34
  between 70 and 112 ms there still follow a counted kill. Their cause is open; the game's one thread is the limit in these fights.
- A clean exit goes through ExitProcess, where the host ends the process at once. `android/game/leave.c` holds that until
  `GameActivity` has opened the launcher, or had it start the game again. Both were tried on the Retroid on 2026-12-28; Paradise
  Lost starts there from the main menu with Turnip and shows its own menu. A new game plays its
  film and first level there, saves by itself, and that save loads again, also with OpenGL ES (60 frames a second in the menu).
  With OpenGL ES, saving by hand into a slot, loading that
  save and Exit to the launcher work there too, and POSTAL 2 starts normally afterwards.
- **Crash monitor** (approved and built 2026-12-28): the option on the Diagnostics page, off by default, as in the other ports.
  `GameWatchActivity` then runs in a second process and starts the game; after a crash it shows the reason, saves a report
  below `userdata/crashes/` and offers it for the clipboard, with the backtrace (`Tombstone.java`) and the end of the logs. The crash
  journal has lines `PC in library: libpostal2.so+0x...`; `llvm-symbolizer --obj=` with the unstripped `build/android/libpostal2.so`
  of the same build turns them into a function, so keep that library for every build given to players.
  Tried on the Retroid with a throwaway build that crashed in the main menu, with OpenGL ES: a native crash and a fatal error of the
  host led from the report alone to the planted code (its file), a Java crash gave its stack, and both buttons work. Switching to
  Paradise Lost and Exit do not count as a crash; `GameActivity` tells the monitor about the switch (`EXTRA_RESTART`). The
  second process took 11 MB (PSS) there. Not tried: Turnip, a frozen game, and a game that Android stops for lack of memory.
  With the option off a crash still ends on the home screen without a word, and "Copy diagnostic report" does not mention it.
- **Injected gamepad presses:** `input gamepad keyevent --duration 150 KEYCODE_...` does not hold the key on the Retroid (Android
  13). Its `input` does not know `--duration` and sends the number as a key of its own: 150 is number pad 6, which opens
  Paradise Lost's inventory and so keeps Start from opening the pause menu. Leave `--duration` out there; plain presses
  opened the menu 8 times out of 8. `ext/android-port-build/tools/pad.sh` asks the device first and does the same.
