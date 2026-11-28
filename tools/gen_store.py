"""Generate Mosaico Ideas store assets for Nebula Raiders.

    python tools/gen_store.py --font <NotoSansSC-Regular.ttf> [--utils <esp-mosaico-utils>]
                              [--title-frame A.png --play-frame B.png]

Writes store/icon.png (512x512 pixel art from the game's own sprites) and the
prebuilt Idea-grid presentations store/device/<locale>/{display.json,title.mif,
body.mif,icon.png} through Espressif's shared.ideas generator. That generator
shapes text with libraqm; on Windows (no libraqm) a FreeType-only shaper with
kerning is swapped in, which is exact for the Latin and Chinese text used here.
With --title-frame/--play-frame it also composes preview.png (984x480) from two
480x480 screenshots (simulator or `mosaico.py iris screenshot`).

Requires Pillow and freetype-py. The font must cover the Chinese text; Noto Sans
SC (SIL OFL 1.1, license in store/OFL-NotoSansSC.txt) is used for releases.
"""
import argparse
import random
import sys
from pathlib import Path

import freetype
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent

TEXTS = {
    "en": ("Nebula Raiders",
           "An original formation shooter: a swaying alien swarm peels off in looping dives. "
           "Drag to steer, hold to fire. Hit divers for double points and clear the swarm "
           "to reach the next wave."),
    "zh-CN": ("星云突袭",
              "原创编队射击游戏：外星编队左右摇摆，不时盘旋俯冲发起攻击。"
              "拖动飞船移动，按住即可开火。击落俯冲中的敌人得分翻倍，清空编队进入下一波。"),
}

# Same sprites and palettes as components/app_game_runtime/game_view.c.
ORB = ["...aaaaa...", "..abbbbba..", ".abcbbbcba.", "aaaaaaaaaaa", "cabbbbbbbac",
       ".abbbbbbba.", "..abbbbba..", "...aaaaa...", "....c.c...."]
ORB_PAL = {"a": (230, 90, 255), "b": (110, 40, 200), "c": (255, 210, 80)}
SHIP = ["......a......", "......a......", ".....aba.....", ".....bbb.....",
        "..c..bbb..c..", "..c.bbcbb.c..", ".cbbbbcbbbbc.", "cbbbbbbbbbbbc",
        "bbb.bbbbb.bbb", "dd...ddd...dd"]
SHIP_PAL = {"a": (255, 255, 255), "b": (175, 195, 230), "c": (255, 70, 70), "d": (255, 150, 40)}
WASP = ["aa.......aa", "aaa..b..aaa", ".aaabbbaaa.", "...bcbcb...", "...bbbbb...",
        "....ccc....", "....bbb....", "....ccc....", ".....b....."]
WASP_PAL = {"a": (150, 225, 255), "b": (255, 200, 40), "c": (70, 40, 20)}


def blit(d, rows, pal, cx, cy, scale):
    x0 = cx - len(rows[0]) * scale // 2
    y0 = cy - len(rows) * scale // 2
    for r, row in enumerate(rows):
        for c, ch in enumerate(row):
            if ch in pal:
                d.rectangle([x0 + c * scale, y0 + r * scale,
                             x0 + (c + 1) * scale - 1, y0 + (r + 1) * scale - 1], fill=pal[ch])


def draw_icon(path, size=512):
    """Orb diving at the player's ship over a starfield, flanked by wasps."""
    img = Image.new("RGBA", (size, size), (3, 4, 16, 255))
    d = ImageDraw.Draw(img)
    rng = random.Random(7)
    for _ in range(90):
        x, y, s = rng.randrange(size), rng.randrange(size), rng.choice((2, 2, 4))
        d.rectangle([x, y, x + s - 1, y + s - 1], fill=(200, 210, 255) if s > 2 else (90, 100, 160))
    blit(d, WASP, WASP_PAL, 110, 120, 9)
    blit(d, WASP, WASP_PAL, 402, 120, 9)
    blit(d, ORB, ORB_PAL, 256, 180, 22)
    d.rectangle([250, 300, 261, 340], fill=(255, 70, 80))      # enemy bolt
    d.rectangle([253, 306, 258, 334], fill=(255, 255, 255))
    blit(d, SHIP, SHIP_PAL, 256, 432, 14)
    img.save(path)


def compose_preview(title_frame, play_frame, path):
    out = Image.new("RGB", (984, 480), (3, 4, 16))
    out.paste(Image.open(title_frame).convert("RGB").resize((480, 480)), (0, 0))
    out.paste(Image.open(play_frame).convert("RGB").resize((480, 480)), (504, 0))
    out.save(path)


def install_freetype_shaper(ideas_font):
    def _init(self, path, pixels, locale):
        self.face = freetype.Face(str(path))
        self.face.set_pixel_sizes(0, pixels)
        self.pixels, self.locale = pixels, locale
        self.bitmaps = {}
        self.line_height = (self.face.size.height + 63) // 64
        self.ascender = (self.face.size.ascender + 63) // 64

    def _shape(self, text, direction=0):
        """(glyph index, x in 26.6, y, cluster byte offset) per character, left to right."""
        if not text:
            return [], 0, 0
        out, x, prev, offset = [], 0, 0, 0
        for ch in text:
            gid = self.face.get_char_index(ord(ch))
            if not gid:
                raise ValueError(f"The font does not cover {ch!r}")
            if prev:
                x += self.face.get_kerning(prev, gid).x
            out.append((gid, x, 0, offset))
            self.face.load_glyph(gid, freetype.FT_LOAD_DEFAULT)
            x += self.face.glyph.advance.x
            prev, offset = gid, offset + len(ch.encode("utf-8"))
        return out, 0, x

    ideas_font.Font.__init__ = _init
    ideas_font.Font.shape = _shape


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--font", required=True, type=Path)
    ap.add_argument("--utils", type=Path, default=ROOT / ".." / ".." / "submodule" / "esp-mosaico-utils")
    ap.add_argument("--title-frame", type=Path)
    ap.add_argument("--play-frame", type=Path)
    args = ap.parse_args()

    sys.path.insert(0, str(args.utils.resolve()))
    from shared.ideas import font as ideas_font
    from shared.ideas import generate_resources
    install_freetype_shaper(ideas_font)

    store = ROOT / "store"
    store.mkdir(exist_ok=True)
    icon = store / "icon.png"
    draw_icon(icon)
    if args.title_frame and args.play_frame:
        compose_preview(args.title_frame, args.play_frame, ROOT / "preview.png")
    for locale, (name, desc) in TEXTS.items():
        res = generate_resources(name=name, description=desc, locale=locale, font=args.font, icon=icon)
        d = store / "device" / locale
        d.mkdir(parents=True, exist_ok=True)
        for f in d.iterdir():
            f.unlink()
        for fname, data in res.items():
            (d / fname).write_bytes(data)
        print(locale, {k: len(v) for k, v in res.items()})


if __name__ == "__main__":
    main()
