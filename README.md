# POSTAL 2 for Android

Native Android ARM64 port of **POSTAL 2** (PC, Steam) and its add-on **Paradise Lost**, built by statically recompiling
the original 32-bit x86 executable and the DLLs it loads to C, compiling that C for AArch64 with the Android NDK, and
supplying an Android Win32 / Direct3D compatibility host. The game's Direct3D 8 runs on Vulkan through DXVK, on the
device's driver or a bundled Mesa Turnip, or on OpenGL ES. No x86 emulator runs on the phone.

> **The original port.** This repository is the original POSTAL 2 Android port, and its official builds are published
> only on its [Releases](https://github.com/Plastiquewind/Postal2Recomp/releases) page. Builds from forks are made and
> supported by their authors, not by this project.

> **Work in progress.** The port is in an early stage of development. Expect bugs, missing pieces and changes between
> builds.

**Bring your own game.** The port needs the files of the **Steam version** of POSTAL 2. This repository contains the port,
its build tools and pinned dependencies. Original executables, DLLs, game assets, the analysis of the game's code and the C
generated from it are not part of it; every input is checked against the SHA-256 recorded in `config/modules.json`.

This is an unofficial fan project, not affiliated with or endorsed by Running With Scissors or the other rights holders of
POSTAL 2. The game and its content belong to their respective owners.

## Status and priorities

The port is under development. Its priorities are:

1. **Turnip.** DXVK on Mesa's Turnip driver (Adreno 6xx/7xx) is the renderer the port is built and tuned for.
2. **A physical controller.** The game is played with a gamepad: a handheld's built-in controls or a connected controller.
3. **Android devices with active cooling.** Handhelds with a fan hold their speed; passively cooled phones can slow down
   when they get hot.

Everything else is secondary: other drivers on Adreno (the system Vulkan driver, OpenGL ES), touch controls, and phones
without active cooling. These may work, but get less attention and testing.

**Adreno GPUs are supported; Mali GPUs are an experiment.** On ARM Mali and Immortalis GPUs the launcher offers DXVK on
Mesa's PanVK driver as an experimental renderer, next to OpenGL ES. It may be slow, show glitches or not start at all on a
given device. Bug reports from Mali devices are welcome and stay open, but they get less attention and may not be fixed.

Devices with any other GPU (Samsung Xclipse, Imagination PowerVR and others) may run the port, but problems on them are not
investigated or fixed, and bug reports from them are closed. The launcher says so once, before the first start.

Pull requests that fix something on a GPU other than Adreno are considered, but the maintainer can check few such devices,
if any: such a pull request must not change anything on Adreno, must include evidence from the contributor's own device
(device, GPU, driver version, before and after), and may break again in a later release without notice.

Tested on a Retroid Pocket 5 (Snapdragon 865, Adreno 650, active cooling), with Turnip and with OpenGL ES. Menus, play in
several levels, sound, saves, the gamepad and the touch controls work, and Paradise Lost starts from the main menu, as on the
PC. Most places tried run at 60 frames per second in 1920x1080; the busiest view measured ran at 49 to 55. Multiplayer
(Share the Pain) is not supported.

The experimental PanVK renderer was tested on one Mali device, a Samsung Galaxy S21 (Exynos 2100, Mali-G78): four levels'
starting areas and the menus were drawn correctly, mostly at 60 frames per second in 1280x720.

## Requirements

- Windows 10 or 11 (x64) with the Steam version of POSTAL 2 installed.
- The Microsoft Visual C++ 2013 runtime (x86): `msvcr120.dll` and `msvcp120.dll` in `C:\Windows\SysWOW64`. Their hashes
  are pinned in `config/modules.json`.
- Python 3.12 or newer with `pefile`, `capstone`, `pyelftools` and `Pillow`.
- Android SDK with build-tools 36.0.0, platform android-37.0, CMake and NDK 27.2.12479018; a JDK 17 or newer.
- Git, and the [Vulkan SDK](https://vulkan.lunarg.com/) for `glslangValidator` (shader compiler for DXVK).

Clone with `--recursive`: the shared code is in git submodules under `ext/`.

## Configure

The tools look for the game in Steam's usual folder, `C:\Program Files (x86)\Steam\steamapps\common\POSTAL2Complete`, for the
SDK through `ANDROID_SDK_ROOT` and for the JDK through `JAVA_HOME`. When the SDK or the JDK lives elsewhere, copy
`local.example.json` to `local.json` (gitignored) and set it there. When the game does, pass its folder to the lift with
`--game` and set `game_dir` in `local.json` (or the `POSTAL2_DIR` environment variable) for the launcher's art.

```powershell
python -m pip install pefile capstone pyelftools Pillow
$env:ANDROID_SDK_ROOT = Join-Path $env:LOCALAPPDATA "Android\Sdk"
$env:JAVA_HOME = "C:\Path\To\JDK"
```

The launcher's background comes from the English version's `Textures/P2Misc_Full.utx`. If Steam has another language of the
game installed, put the English file into `game_pc/english/Textures`.

`python tools/check_toolchain.py` builds an APK with no game lifted yet: it proves the toolchain, the shared repositories,
the game layer and the launcher before the first lift.

## Build the APK

```powershell
python ext/android-port-native-libs/tools/fetch_panvk.py # once: the PanVK driver for Mali GPUs
python tools/lift_postal2.py                             # analysis/ and generated/: C for the game's modules
python ext/android-port-build/tools/make_pe_tables.py    # PE tables of the lifted modules
python tools/protocol_plans.py                           # the plans of the optimised build
python ext/android-port-build/tools/build_apk.py         # build/apk/postal2.apk
```

`lift_postal2.py --module <name>` works on one module. `analysis/` and `generated/` are derived from your copy of the game
and gitignored.

The native libraries the APK bundles are built from upstream sources, except the experimental PanVK driver for Mali GPUs,
which `fetch_panvk.py` downloads finished; the repository holds no prebuilt binaries. `build_apk.py` first runs the native
build of `ext/android-port-build`, which fetches the pinned sources of `ext/android-port-native-libs` (Mesa, DXVK,
vkd3d-shader, OpenAL Soft, Oboe) and builds them. The first build downloads a few hundred MB and compiles Mesa; later
builds reuse both.

The app icon and the launcher's background are composed at build time from the installed game (`tools/launcher_art.py`), so
the repository holds none of the game's art.

`build_apk.py` signs with a local debug key unless a release key is configured (`PORT_KEYSTORE`, `PORT_KEY_ALIAS` and
`PORT_KEYSTORE_PASSWORD` or `PORT_KEYSTORE_PASSWORD_FILE`, or the matching entries of `local.json`). An APK installs as an
update only over one signed with the same key.

## Releases and updates

The launcher checks this repository's GitHub releases for a newer version. It reads `update.json` from the latest release,
shows the new version with its notes, and opens the APK's link in the browser; the player installs it from there. A release
is a `v*` tag (for example `v0.1.0`); `build_apk.py` takes the version from the tag on the checked-out commit and derives
the versionCode from it, so every later version installs over an earlier one. After a GitHub release with the APK attached
is published, `.github/workflows/update-manifest.yml` builds `update.json` and attaches it to the latest release.

## Install and supply the game

1. Install the APK (Android 11+, arm64-v8a): `adb install -r --no-incremental build/apk/postal2.apk`.
2. Copy the installed Steam game's folder, `POSTAL2Complete`, to the device, for example to `/sdcard/Postal2/game`, or pack it
   into a ZIP. `ShareThePain` is not needed. In the launcher choose the folder or the ZIP on the **Game** page. Or let the
   launcher download the game, see [Steam](#steam-optional).
3. **Play**. The launcher's pages set the renderer, the game language, the frame rate limit and FPS counter, the on-screen
   controls and the crash monitor. Resolution, brightness and detail are in the game's own menus. On a screen wider than
   16:9, choose a matching resolution in the game's **Video** menu if there are black bars at the sides.
4. **Settings in the game.** Swipe the handle at the edge of the screen inwards, hold Select (Back) on a gamepad, or press
   Android's Back key: a settings menu opens over the game, which stands still meanwhile. The frame rate limit, FPS counter
   and on-screen controls change at once, and the on-screen buttons can be moved and resized.

Connect a gamepad before you start the game for the first time: the game looks for one only while it starts.

When the game is played from a folder, its saves and settings are in that folder, as on the PC: saves in `Save`, those of
Paradise Lost in `Paradise Lost/PLSave`, settings in `System`. The port's log (`postal2.log`) and crash reports are in
`Android/data/com.postal2recomp.port/files/userdata`.

**Paradise Lost** starts from the game's main menu when its folder, `Paradise Lost`, is in the game's folder.

**Languages.** The game speaks the language of the folder you copied. The languages below can also be downloaded from Steam
and are then chosen under **Game language**; a folder that is not English keeps its own language.

## Steam (optional)

The port runs without a Steam account. If you sign in on the launcher's **Game** page, you also get:

- **Steam Cloud saves**, for POSTAL 2 and Paradise Lost, shared with the PC. Before the game starts, the launcher fetches
  newer saves; after you quit, it sends yours. If saves changed both on this device and in Steam Cloud, it asks which to go
  on with and keeps a copy of the others. A game played from a ZIP is not synced.
- **Download from Steam.** Instead of copying the game from a PC, the launcher can download it to `/sdcard/Postal2/game` or a
  folder you choose. With Paradise Lost that is about 3 GB to download and 6.6 GB on the device. It waits for Wi-Fi unless
  you allow mobile data, and can be paused.
- **Paradise Lost and languages, from Steam.** Paradise Lost, Russian and Simplified Chinese (texts and speech), and
  Spanish, Turkish and Portuguese (texts) can be downloaded with the game, or added later with **Paradise Lost and
  languages…** on the **Game** page.

Your Steam account must own the game, and Paradise Lost to download that; a copy lent through Steam Families does not
count.

**Signing in.** Choose **Sign in to Steam…** and scan the QR code with the Steam app on another phone or tablet, under
Steam Guard. If the Steam app is on this device, or you have none, choose **Use password…** instead and enter your
account name and password; then approve the sign-in in the Steam app, or enter the code Steam asks for. The password
goes only to Steam and is not stored. The sign-in is stored encrypted on the device until you sign out.

**Good to know.** Quit the game from its own menu: some devices stop the whole app when you swipe it away, and the saves are
then sent the next time you open the launcher. Copies of replaced saves are in `SteamCloud.backup` and
`SteamCloud.conflicts` in the `userdata` folder above. Achievements are kept in the game, not on Steam.

This is not affiliated with or endorsed by Valve.

## Checks

```powershell
python tests/test_game_files.py       # the changes to the game's menus and settings files
python tests/test_program.py          # which of the two games starts
python tests/test_music_decoder.py    # the music decoder against the original; needs a built library and WSL
python tests/test_view_tests.py       # the geometry written by hand against the original; needs the same
python tests/test_stat_saves.py       # when the counts of achievements are written; needs the same
python tests/test_clean_up.py         # the search for references to removed objects against the original; needs the same
python tests/test_loads.py            # which working copies of saves stay; needs WSL only
python ext/android-port-launcher/tools/launcher.py check --spec android/port.json
```

## Repository layout

| Path | Contents |
| --- | --- |
| `android/game` | What the host needs to know about POSTAL 2: `port_game.h` (paths, executable, log names, Java package, Steam app id), the answers to the game's calls to Windows and Steam, the changes to its menus, and the wraps of game functions (`build.json`) |
| `android/app` | The game activity, input, on-screen controls and crash monitor in Java; manifest and icons |
| `android/port.json` | The launcher's description of the port: pages, options, renderers, game files, Steam |
| `config` | The pinned original inputs |
| `tools` | This game's tools: the lift driver, the plans of the optimised build, launcher art, the APK build hook, the toolchain check |
| `tests` | This game's tests |
| `ext/android-win32-d3d9-host` | The Win32 / Direct3D host, its runtime headers, tests and tools (shared, git submodule) |
| `ext/x86-recomp-lifter` | The x86-to-C lift on pcrecomp and its whole-program passes (shared, git submodule) |
| `ext/android-port-native-libs` | DXVK with the Android WSI, Mesa Turnip, vkd3d-shader and OpenAL Soft, built from pinned sources (shared, git submodule) |
| `ext/android-port-launcher` | The launcher, from phys-winner's launcher base (shared, git submodule) |
| `ext/android-port-app` | Shared Java of the game activity: crash journal, game files in a folder or ZIP, on-screen pad, settings menu, FPS overlay (shared, git submodule) |
| `ext/android-port-build` | The native and APK builders, PE tables, profiling and device tools (shared, git submodule) |
| `CLAUDE.md`, `.claude/settings.json` | Notes for AI agents, and the settings that enable the [android-port-devkit](https://github.com/Plastiquewind/android-port-devkit) plugin |

## License and credits

The port is licensed under the GNU General Public License, version 3 or (at your option) any later version; see `LICENSE`.
Its game layer and game-specific tools are the work of this port's author. It runs on the shared repositories made from
the [Batman: Arkham City port](https://github.com/Plastiquewind/BatmanArkhamCityRecomp) by this port's author, and its
on-screen controls and launcher options follow that port. Those repositories contain code from
[phys-winner](https://github.com/phys-winner)'s ports (GPL-3.0), by way of their
[Unreal Tournament 3 port](https://github.com/phys-winner/pc_decomp_ut3), on which the Arkham City port was built:

- the Win32 / Direct3D 9 host and its ARM64 runtime (`ext/android-win32-d3d9-host`), from their Heroes of Might and
  Magic V port, itself based on their The Void port;
- the x86 lifting tools (`ext/x86-recomp-lifter`), from their The Void and Heroes V ports;
- the launcher, and the reader that plays the game from a stored ZIP, from their launcher base;
- DXVK's Android window code, from their Frostpunk port;
- the build tools in `ext/android-port-build`.

The x86 lift is generated by pcrecomp. Third-party components keep their own licenses, listed with their notices in
`THIRD_PARTY_NOTICES.md`: pcrecomp, MojoShader, dlmalloc, DXVK, vkd3d-shader, OpenAL Soft, Oboe, libadrenotools, Mesa Turnip
and Mesa PanVK, among others.

Many thanks to phys-winner, the author of the [BioShock port](https://github.com/phys-winner/pc_decomp_bs1), for the
references and the inspiration.
