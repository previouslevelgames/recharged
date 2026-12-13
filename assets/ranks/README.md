# Ranks

The rank icons of the MSC 1v1 ladder on [mariostrikers.gg](https://mariostrikers.gg),
the Mario Strikers community's site, which its admin GoldCobra made for
Recharged and gave the project to ship. The launcher's player profile shows
a player's rank of the season by them.

`ranks.png` holds them in 168x168 squares, 8 to a row: Unranked, Bronze I to
Master III (three steps each tier), Strikers Titan, then the season rewards'
icons, Bronze to Strikers Titan. Each icon is 128x128 in the middle of its
square, over a soft glow in its tier's colour (none for Unranked).
`src/overlay/ranks.h` knows the order; `tools/rank_atlas.py` makes the atlas
from the site's two zips.

`chill-season-2026.png` is the site's logo of its Chill Season 2026, cut out of
its [season picture](https://mariostrikers.gg/api/competitive-season/current/image)
and turned as GoldCobra's mock-ups of PLAY ONLINE show it. The game looks for
the season's logo by the season's name (`SeasonLogoFile` in
`src/overlay/ranks.h`), in a picture twice as wide as tall with the logo at its
left end; a season without one has its name in letters there.
