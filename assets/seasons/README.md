# Seasons

The logos of the seasons of [mariostrikers.gg](https://mariostrikers.gg)'s MSC
1v1 ladder, the site's own work. PLAY ONLINE shows the running season's beside
the time it has left. The site says which season that is ("Chill Season
2026"); the word in its name chooses the picture (`SeasonLogoFile` in
`src/overlay/ranks.h`), so each comes back every year. A season without one has
its name in letters there.

Each is 336x160 with the logo at the left end, made from the site's 1878x800
pictures with ImageMagick:

    magick IN.png -trim +repage -resize 336x160 -background none -gravity west -extent 336x160 -strip OUT.png
