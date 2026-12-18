# Ranked Rushes

The logos of Recharged's Ranked Rushes (the server's events: a span of time in
which RANKED makes a standings table of its own). PLAY ONLINE shows the Rush to
come or running beside the time it has left, DOMINATION DRAFT's search tells
that it counts for the Rush, and the LEADERBOARD heads its standings with it.
The server says the Rush's name ("Hot Saturday #3"); words in it choose
the picture (`RushLogoFile` in `src/overlay/ranks.h`), so a Rush that comes
back each week keeps its logo. A Rush without one has its name in letters.

Each is 400x320 (`kRushLogoAspect`) with the logo in the middle, made with
ImageMagick:

    magick IN.png -trim +repage -resize 400x320 -background none -gravity center -extent 400x320 -strip OUT.png

| File | Rush |
|---|---|
| `hot_saturday.png` | Hot Saturday |
