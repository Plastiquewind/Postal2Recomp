# Third-party notices

POSTAL 2 belongs to Running With Scissors. It is built on Unreal Engine 2 by Epic Games and contains, among others,
Karma physics, OpenAL and Ogg Vorbis. None of the game's files are part of this repository or of the APK: players
bring their own copy.

The port is built from shared repositories, whose own notices apply:

| Repository | Contents | Notices |
| --- | --- | --- |
| android-win32-d3d9-host | The Win32 / Direct3D 9 host, MojoShader, dlmalloc, FSR 1 | `ext/android-win32-d3d9-host/THIRD_PARTY_NOTICES.md` |
| android-port-native-libs | DXVK, Mesa Turnip, Mesa PanVK, libadrenotools, vkd3d-shader, OpenAL Soft, Oboe | `ext/android-port-native-libs/THIRD_PARTY_NOTICES.md` |
| x86-recomp-lifter | pcrecomp | `ext/x86-recomp-lifter/THIRD_PARTY_NOTICES.md` |
| android-port-launcher | The launcher | `ext/android-port-launcher/README.md` |
| android-port-app | Java for the game activity | `ext/android-port-app/README.md` |
| android-port-build | Build tools | `ext/android-port-build/README.md` |

The PanVK driver for Arm Mali GPUs, built and patched by faux123, is not built here:
`ext/android-port-native-libs/tools/fetch_panvk.py` downloads the finished driver from
[its author's release](https://github.com/faux123/panvk-faux123-driver-ace/releases/tag/v2.0.0), checks it against the hash
in `dependencies-panvk.json` and packages it unchanged as `libport_panvk.so`. The author's own patches are not public as
source.

The licences of the native libraries in the APK are packaged in `assets/native-licenses/` and listed on the
launcher's third-party components page.
