"""The app icon and the launcher's background, composed from the player's installed game when the APK is built, so the
repository holds none of the game's art. tools/game_build.py calls this; the loading screen is not made here, the game's
own picture is shown from the player's files (GameActivity.showSplash).

The background is the stone of the English version's day screens. Other languages of the Steam game replace
Textures/P2Misc_Full.utx with one that lacks it; keep the English file in game_pc/english/Textures then (gitignored). The
installation is found through POSTAL2_DIR, then game_dir in local.json, then Steam's usual folder.
"""
import io
import json
import os
from pathlib import Path
import struct

from PIL import Image, ImageEnhance

ROOT = Path(__file__).resolve().parents[1]
STEAM = Path("C:/Program Files (x86)/Steam/steamapps/common/POSTAL2Complete")
STONE = (78, 590, 950, 917)                     # below the day's name, inside the frame of the 1024 x 1024 picture


def game_dir():
    value = os.environ.get("POSTAL2_DIR")
    local = ROOT / "local.json"
    if not value and local.is_file():
        value = json.loads(local.read_text(encoding="utf-8")).get("game_dir")
    folder = Path(value) if value else STEAM
    if not (folder / "System/Postal2Game.u").is_file():
        raise SystemExit("The installed game was not found (the app icon and the launcher's background come from it): "
                         "set POSTAL2_DIR, or game_dir in local.json")
    return folder


class Package:
    """The tables of an Unreal Engine 2 package, as far as a texture needs them."""

    def __init__(self, path):
        data = self.data = Path(path).read_bytes()
        _, names, name_at, exports, export_at, imports, import_at = struct.unpack_from("<7I", data, 8)
        self.names, at = [], name_at
        for _ in range(names):
            length, at = self.index(at)
            self.names.append(data[at:at + length - 1].decode("latin1"))
            at += length + 4
        self.imports, at = [], import_at
        for _ in range(imports):
            _, at = self.index(at)
            _, at = self.index(at)
            name, at = self.index(at + 4)
            self.imports.append(self.names[name])
        self.exports, at = [], export_at
        for _ in range(exports):
            kind, at = self.index(at)
            _, at = self.index(at)
            name, at = self.index(at + 4)
            size, at = self.index(at + 4)
            place = 0
            if size:
                place, at = self.index(at)
            self.exports.append((kind, self.names[name], place))

    def index(self, at):
        """A compact index: six bits, then seven more in each following byte."""
        first = self.data[at]
        at, value, shift, more = at + 1, first & 0x3F, 6, first & 0x40
        while more:
            byte = self.data[at]
            at, value, shift, more = at + 1, value | (byte & 0x7F) << shift, shift + 7, byte & 0x80
        return (-value if first & 0x80 else value), at

    def texture(self, name):
        """The largest picture of a DXT3 texture."""
        at = next((place for kind, own, place in self.exports
                   if own == name and kind < 0 and self.imports[-kind - 1] == "Texture"), None)
        if at is None:
            raise SystemExit(f"no texture {name}")
        properties = {}
        while True:
            key, at = self.index(at)
            if self.names[key] == "None":
                break
            info = self.data[at]
            at, kind, size = at + 1, info & 15, info >> 4 & 7
            if kind == 10:                      # a structure names itself
                _, at = self.index(at)
            if size < 5:
                length = (1, 2, 4, 12, 16)[size]
            else:
                width = 1 << (size - 5)
                length, at = int.from_bytes(self.data[at:at + width], "little"), at + width
            if kind == 3:                       # true or false, in the info byte itself
                continue
            if info & 0x80:
                at += 1
            properties[self.names[key]] = self.data[at:at + length]
            at += length
        if properties.get("Format") != b"\x07":
            raise SystemExit(f"{name} is not DXT3")
        _, at = self.index(at)                  # how many sizes; the first is the largest
        length, at = self.index(at + 4)
        pixels = self.data[at:at + length]
        width, height = struct.unpack_from("<2I", self.data, at + length)
        header = b"DDS " + struct.pack("<7I44x", 124, 0x81007, height, width, len(pixels), 0, 0) \
            + struct.pack("<2I4s5I", 32, 4, b"DXT3", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x1000, 0, 0, 0, 0)
        return Image.open(io.BytesIO(header + pixels)).convert("RGBA")


def stone():
    for folder in (game_dir(), ROOT / "game_pc/english"):
        file = folder / "Textures/P2Misc_Full.utx"
        if file.is_file():
            picture = Package(file).texture("loading5")
            if picture.size == (1024, 1024):
                return picture.convert("RGB").crop(STONE)
    raise SystemExit("The launcher's background comes from the English version of the game, and another language is installed: "
                     "put the English Textures/P2Misc_Full.utx into game_pc/english/Textures")


def backdrops(landscape, portrait):
    """One picture for each way the device is held: nothing in it matters more than the rest, so any crop will do."""
    picture = stone()
    wide = picture.resize((2880, 1080), Image.LANCZOS)
    width = picture.height * 1600 // 1920
    middle = (picture.width - width) // 2
    tall = picture.crop((middle, 0, middle + width, picture.height)).resize((1600, 1920), Image.LANCZOS)
    for image, path in ((wide, landscape), (tall, portrait)):
        path.parent.mkdir(parents=True, exist_ok=True)
        image.save(path, quality=80, optimize=True)


def icon(path):
    """The P and the 2 of the game's title on that stone, over the whole canvas and inside the circle no mask cuts."""
    picture = stone()
    side = picture.height
    left = (picture.width - side) // 2
    ground = picture.crop((left, 0, left + side, side)).resize((432, 432), Image.LANCZOS)
    ground = ImageEnhance.Brightness(ground).enhance(.45).convert("RGBA")
    title = Package(game_dir() / "Textures/GameCustom.utx").texture("GameTitle_Big")
    letters = Image.new("RGBA", (200, 200))
    letters.alpha_composite(title.crop((84, 30, 216, 186)), (4, 34))
    letters.alpha_composite(title.crop((882, 4, 956, 92)), (116, 0))
    letters = letters.crop(letters.getbbox())
    scale = 205 / max(letters.size)
    letters = letters.resize((round(letters.width * scale), round(letters.height * scale)), Image.LANCZOS)
    ground.alpha_composite(letters, ((432 - letters.width) // 2, (432 - letters.height) // 2))
    path.parent.mkdir(parents=True, exist_ok=True)
    ground.convert("RGB").save(path, optimize=True)
