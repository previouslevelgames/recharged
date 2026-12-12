#!/usr/bin/env python3
"""Make the rank icons of mariostrikers.gg's MSC 1v1 ladder into one atlas.

mariostrikers.gg made Recharged its rank icons (one per rank: Unranked, then
Bronze to Master in three steps each, then Strikers Titan) and its season
reward icons (one per tier). This fits each into an ICON x ICON square,
centred, puts its tier's soft glow under it (none for Unranked), with ROOM
pixels about the square for it, and lays them out COLUMNS a row into
assets/ranks/ranks.png: the ranks first, in the order of RANKS, then the
season rewards, in the order of SEASON_REWARDS (src/overlay/ranks.h knows both
orders). Needs ImageMagick.
From the repository's root, with the two zips the site sent:

    tools/rank_atlas.py ranks-041226.zip ranks-srl-041226.zip
"""

import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ICON = 128
COLUMNS = 8
# The glow of the site's rank icons (its rating-cards.css, `--rating-rank-glow:
# drop-shadow(0 0 2px ...)` on an icon 42 pixels tall): one Gaussian blur of the
# icon's shape in its tier's colour (its profile.css) at 70 %.
GLOW_SIGMA = 2 * ICON / 42
GLOW_STRENGTH = 0.7
ROOM = 20  # 3 sigma and a little; src/overlay/ranks.h's kRankRoom
CELL = ICON + 2 * ROOM
TIER_COLOURS = {
    "bronze": "#D47A2D", "silver": "#DCEAF2", "gold": "#F2B832", "platinum": "#65DCE4",
    "diamond": "#7EA4FF", "master": "#A77CFF", "strikerstitan": "#F05B6A",
}

# The files of the ranks' zip, in the atlas's order.
RANKS = [
    "0-unranked.png",
    *(f"{n}-{tier}-{step}.png"
      for n, tier in enumerate(["bronze", "silver", "gold", "platinum", "diamond", "master"], start=1)
      for step in ("I", "II", "III")),
    "7-strikerstitan-b.png",
]
# The files of the season rewards' zip, in the atlas's order.
SEASON_REWARDS = [
    "1-bronze.png", "2-silver.png", "3-gold.png", "4-platinum.png", "5-diamond.png", "6-master.png",
    "7-strikerstitan-b.png",
]


def add_glow(icon: Path, name: str, cell: Path) -> None:
    """The ICON x ICON picture `icon` in a CELL x CELL one, over its tier's glow."""
    colour = next((colour for tier, colour in TIER_COLOURS.items() if tier in name), None)
    glow = [] if colour is None else [
        "(", "+clone", "-alpha", "extract", "-blur", f"0x{GLOW_SIGMA:.4f}", "-evaluate", "multiply",
        str(GLOW_STRENGTH), "-background", colour, "-alpha", "shape", ")", "+swap", "-compose", "over", "-composite",
    ]
    subprocess.run(["magick", str(icon), "-background", "none", "-gravity", "center", "-extent", f"{CELL}x{CELL}",
                    *glow, f"PNG32:{cell}"], check=True)


def print_ink(cells: list[str]) -> None:
    """Where each icon is in its cell (left, top, right, bottom): src/overlay/ranks.cpp's RankCellInk."""
    for number, cell in enumerate(cells):
        box = subprocess.run(["magick", cell, "-alpha", "extract", "-threshold", "78%", "-format", "%@", "info:"],
                             check=True, capture_output=True, text=True).stdout
        width, height, left, top = (int(part) for part in box.replace("x", "+").split("+"))
        print(f"cell {number}: {left}, {top}, {left + width}, {top + height}")


def main(ranks_zip: Path, rewards_zip: Path) -> None:
    out = Path("assets/ranks")
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as scratch:
        cells = []
        for archive, names, folder in ((ranks_zip, RANKS, "ranks"), (rewards_zip, SEASON_REWARDS, "rewards")):
            with zipfile.ZipFile(archive) as files:
                for name in names:
                    source = Path(scratch) / folder / name
                    source.parent.mkdir(exist_ok=True)
                    source.write_bytes(files.read(name))
                    icon, cell = (source.with_name(f"{kind}-{name}") for kind in ("icon", "cell"))
                    subprocess.run(
                        ["magick", str(source), "-resize", f"{ICON}x{ICON}", "-background", "none",
                         "-gravity", "center", "-extent", f"{ICON}x{ICON}", f"PNG32:{icon}"],
                        check=True,
                    )
                    add_glow(icon, name, cell)
                    cells.append(str(cell))
        subprocess.run(
            ["magick", "montage", *cells, "-tile", f"{COLUMNS}x", "-geometry", f"{CELL}x{CELL}+0+0",
             "-background", "none", "-strip", f"PNG32:{out / 'ranks.png'}"],
            check=True,
        )
        print_ink(cells)
    print(f"{len(RANKS)} ranks and {len(SEASON_REWARDS)} season rewards into {out / 'ranks.png'}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(Path(sys.argv[1]), Path(sys.argv[2]))
