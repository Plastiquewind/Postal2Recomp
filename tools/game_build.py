"""This port's hooks of the shared APK build (ext/android-port-build/tools/build_apk.py).

resources(res): the app icon and the launcher's background, from the installed game (tools/launcher_art.py).
"""
from pathlib import Path

import launcher_art


def resources(res):
    res = Path(res)
    launcher_art.icon(res / "drawable-nodpi/ic_game.png")
    launcher_art.backdrops(res / "drawable-nodpi/launcher_backdrop.jpg", res / "drawable-port-nodpi/launcher_backdrop.jpg")
