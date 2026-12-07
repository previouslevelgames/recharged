#!/usr/bin/env python3
"""Make the rank icons of mariostrikers.gg's MSC 1v1 ladder into one atlas.

mariostrikers.gg made Recharged its rank icons (one per rank: Unranked, then
Bronze to Master in three steps each, then Strikers Titan) and its season
reward icons (one per tier). This fits each into a CELL x CELL square,
centred, and lays them out COLUMNS a row into assets/ranks/ranks.png: the
ranks first, in the order of RANKS, then the season rewards, in the order of
SEASON_REWARDS (src/overlay/ranks.h knows both orders). Needs ImageMagick.
From the repository's root, with the two zips the site sent:

    tools/rank_atlas.py ranks-041226.zip ranks-srl-041226.zip
"""

import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

CELL = 128
COLUMNS = 8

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
                    cell = Path(scratch) / folder / f"cell-{name}"
                    subprocess.run(
                        ["magick", str(source), "-resize", f"{CELL}x{CELL}", "-background", "none",
                         "-gravity", "center", "-extent", f"{CELL}x{CELL}", f"PNG32:{cell}"],
                        check=True,
                    )
                    cells.append(str(cell))
        subprocess.run(
            ["magick", "montage", *cells, "-tile", f"{COLUMNS}x", "-geometry", f"{CELL}x{CELL}+0+0",
             "-background", "none", "-strip", f"PNG32:{out / 'ranks.png'}"],
            check=True,
        )
    print(f"{len(RANKS)} ranks and {len(SEASON_REWARDS)} season rewards into {out / 'ranks.png'}")


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(Path(sys.argv[1]), Path(sys.argv[2]))
