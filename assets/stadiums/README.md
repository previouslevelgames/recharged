# Stadiums

A view of each stadium for STADIUM PREFERENCES, in the game's menus and on the
launcher's profile page. GoldCobra rendered them for Recharged and attached them to
[issue #278](https://github.com/previouslevelgames/recharged/issues/278): the
game itself never shows its stadiums from there. The stadiums in them belong to
Nintendo, so the pictures are outside the CC0 dedication.

Each file has the stadium's name on the server (`PreferenceStadiums` in
`src/platform/stadium_preferences.cpp`) and is 524x274, twice a tile of the
menus at 1080 rows, made from the attached 1920x1080 pictures with ImageMagick:

    magick IN.png -resize 524x274^ -gravity center -extent 524x274 -strip PNG24:OUT.png
