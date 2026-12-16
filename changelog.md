# DevoQ3Map2, next version

* **Precompile Shaders says clearly which bake to use:** EQ bake when disk space and time allow it, otherwise Bake (the game's own normal quality). **Fast bake** is for testing only and looks very bad: its tip says so, and it now asks before it starts.

# DevoQ3Map2 0.1.56

Matches DevoJK 0.1.56 (bake format v56); bakes from 0.1.55 (v55) are rebuilt.

* **Glow masks light the map:** glowing parts of a texture (door lights, status panels) give light from where they actually glow, in their own colour and size, faint ones included. `oneshotanimMap` stages are read too. Masks are shrunk to 128 pixels and their lit pixels (20% of the brightest) grouped into spots; when more than 60% of a mask is lit, or the stage moves, the whole surface glows as before. Above 1000 spots per map, dots of one colour in one plane share lights.
* **Coloured light balance:** after the calibration, every coloured lamp looks at how much light of a like hue (the same up to 25 degrees apart, none from 50) falls where it shines, and is turned down or up towards a common level, between 0.15x and 1.6x. Faint lamps (door lights) are never turned up. The old calibration fitted brightness only, so red lamps standing in for removed white lights came out several times too strong.
* **Contact shadows:** reach 56 to 30 units, 20% softer, 48 rays instead of 24, smoothed over neighbouring texels.
* Each bounce uses its own random numbers.
* **Shader files missing their last `}`** get it added, as the game reads them, instead of being left out (Tokyo's sky).

# DevoQ3Map2 0.1.55

Matches DevoJK 0.1.55 (bake format v55); bakes from 0.1.54 (v53) are rebuilt.

* **Light floor:** worldspawn's `_minlight` is honoured as a soft fill of 0.7x its value where the bake's own light is 0, fading out as the light grows, so corridors no lamp reaches are dim instead of black.
* **`-guesslights`** (Precompile: **Guess missing lights**, off by default): for maps made before DevoJK. Where the relit map comes out clearly darker than its original lightmaps (below 70% and at least 12 levels darker), because the original compile removed its light entities, the lamps are found where the grid's light directions cross, and at most 64 dim, very soft filler lights are added, 1 or 2 per room, never in the sun or under the sky.
* **Island padding:** lightmap islands are padded by copying the nearest edge texel outwards over 8 passes (straight neighbours before diagonals) instead of averaging.
* **Wall-foot leaks:** downsampled bounce and light-direction maps average only real texels; surfaces packed tight against another one move to a padded spot of their own; buried texels take their light from the nearest neighbour with a clear line of sight; texels hidden behind walls keep no more light than the room side; contact shadows padded within +-2 texels.
* **Stable calibration:** lamp calibration samples are picked by a hash of world position instead of the texel index, so moving surfaces in the atlas no longer changes the brightness.

# DevoQ3Map2 0.1.54

Matches DevoJK 0.1.54 (bake format v53); its bakes load in the game as they are.

* **Bake files** `maps/<map>_HI_GI.DAT` (high spec, `-live`) and `maps/<map>_LO_GI.DAT` (low spec) replace `.devogi`, with texture and shader hashes so the game can ask for a rebake when a texture pack changes them.
* **Per-light occlusion masks:** every light source gets a baked mask channel (up to 15 channels in up to 4 RGBA layers, assigned by DSATUR graph colouring), so the game's live lights never shine through walls. Each texel keeps the masks of its 8 strongest light sources, with a smoothstep handover against the 9th.
* **Low spec bake:** same bounce light, contact AO, exposure and tone mapping as high spec with every light source baked in; per-texel dominant light direction stored for normal and height map shading.
* **High spec bake:** coloured light sources and fire baked with live specular on top; stores its own dominant light directions and no longer depends on the low spec bake.
* **New light sources:** glowing strips and panels as rectangle lights, glowing effects and flares as lights, fire with a soft core, lamp models on the map (`misc_model_static`), `q3map_surfacelight` minimum strength; doors block light.
* **Dirt mapping:** contact AO in the masks' alpha channel plus a wider, softer large-scale AO.
* **Normal maps** shape the baked light; models with lightmaps lit per vertex as in the game; file names looked up ignoring case.
* **`-fast`** (32 rays, 4 bounces, scale 4) for quick previews and **`-extreme`** (EQ) for final bakes.
* **Precompile Shaders:** Bake, Fast bake, EQ bake and Delete buttons, High spec and Low spec ticks per map, progress bar, hover tips, close to tray, keeps the PC awake, optional sleep after the bake with a 30 second cancellable countdown, Windows 95 look.

# DevoQ3Map2 beta 0.0.1

* Forked from [id-tech-3-tools/map-compiler](https://github.com/id-tech-3-tools/map-compiler) 0.2.0 as DevoQ3Map2, aiming to bring more shaders and global illumination into the game. Everything below is the upstream history.
* New `-devogi` stage: bakes DevoJK's DevoGI lighting for a finished BSP on the CPU, with the same code and settings as the game, so players don't have to wait for the bake on a map's first load. Reads maps from disk or from the game's pk3 files, and finds shaders and textures the same way the game does.

# Version 0.2.0

* Replaced old VFS with the new one, to fix the bug where assets were loading in the opposite order. This also possibly increases the load speed. [#55](https://github.com/id-tech-3-tools/map-compiler/pull/55)
* Added new `-dumplights` switch to write all surface lights into map prefab. [#57](https://github.com/id-tech-3-tools/map-compiler/pull/57)
* added `-onlymodels` switch for `-convert` stage, that extracts only triangle surfaces from the bsp, which are baked `misc_models`. Works only for ase and obj formats.
* added `-onlyshaders` switch for `-convert` stage that filters out surfaces by shader names, supports up to 10 shader names. Works only for ase and obj formats. [#58](https://github.com/id-tech-3-tools/map-compiler/pull/58)

# Version 0.1.0

* Fixed `surfaceparm donotenterlarge` being misspelled as `surfaceparm nonotenterlarge` 
* Fixed `odd lump size in lump 17` error whilst trying to decompile a bsp [#21](https://github.com/id-tech-3-tools/map-compiler/pull/21)
* Added `-outfile <path>` flag to specify conversion operation output path [#22](https://github.com/id-tech-3-tools/map-compiler/pull/22)
* Added `-automapcoords` flag to injects automatically calculated map coordinates in a compiled map as `mapcoordsmins`/`mapcoordsmaxs` keys. [#33](https://github.com/id-tech-3-tools/map-compiler/pull/33)
* Added `-automapcoordspad` to set extra padding around automatically calculated map coords in a percentage form, expects normalized values. The final padding is calculated relatively to the map size. (eg. `0.05` -> 5% of the map bounding size) [#36](https://github.com/id-tech-3-tools/map-compiler/pull/36)
* Fixed lightgrid calculation was working wrong (in compare to stock compiler), also making other lightgrid flags to work incorrectly(`-griddirectionality`, `-gridambientdirectionality`) [#36](https://github.com/id-tech-3-tools/map-compiler/pull/36)
* Removed `-novertex` flag due to not being implemented anywhere (even in stock) [#37](https://github.com/id-tech-3-tools/map-compiler/pull/37)
* Removed `-fastallocate` flag, fast allocation is now enabled by default [#39](https://github.com/id-tech-3-tools/map-compiler/pull/39)
* Changed `-lightanglehl` flag to not accept value anymore, was pretty useless anyways [#39](https://github.com/id-tech-3-tools/map-compiler/pull/39)
* Fixed `q3map_foliage` not generating foliage correctly [#40](https://github.com/id-tech-3-tools/map-compiler/pull/40)
* Fixed infinite loop on compiler flags injection that contains forbidden characters [#42](https://github.com/id-tech-3-tools/map-compiler/pull/42)
* Removed deprecated light switches: `-smooth`, `-extra`, `-extrawide` and `-vlight` [#43](https://github.com/id-tech-3-tools/map-compiler/pull/43)
* Updated `-help` command to include all switches, along with some rewording and formatting fixes [#44](https://github.com/id-tech-3-tools/map-compiler/pull/44)
* Made all map compiler switches processing case insensitive [#46](https://github.com/id-tech-3-tools/map-compiler/pull/46)
* Added `-forceVertex` alias for `-cpma` [#47](https://github.com/id-tech-3-tools/map-compiler/pull/47)
* Added `-nolightmap` switch to disable lightmap generation for surfaces, forcing map to be vertex lit [#50](https://github.com/id-tech-3-tools/map-compiler/pull/50)
* Added `-invsqatten` and `-linearatten` aliases for `-q3` and `-wolf`, respectively [#51](https://github.com/id-tech-3-tools/map-compiler/pull/51)
* Added `-lightnudge` alias for `-extradist` [#52](https://github.com/id-tech-3-tools/map-compiler/pull/52)
* Added `_lightNudge` key for light entities as `_extraDist` alias [#53](https://github.com/id-tech-3-tools/map-compiler/pull/53)

# Version 0.0.1

* Increased `MAX_IMAGES` to __2048__ 
* Fix BSP compile on leaked maps
  * This allows ASE/OBJ model conversion when the model is built into void. This is how GtkRadiant's q3map2 behaves.
* ASE/OBJ model conversion straight from .map file [#11](https://github.com/id-tech-3-tools/map-compiler/pull/11)
  * Syntax: `-convert -format [format] [bsp options] [path/to/file.map]`
* Adjusted `floodlight` algorithm to prevent overbrighting of styled lightmaps [#12](https://github.com/id-tech-3-tools/map-compiler/pull/12)
* Added `-nofloodlight` switch to disable floodlighting [#12](https://github.com/id-tech-3-tools/map-compiler/pull/12)
* Added `-nofloodstyles` switch to disable floodlighting on styled lightmaps [#12](https://github.com/id-tech-3-tools/map-compiler/pull/12)
* Fixed `-nostyles` switch [#13](https://github.com/id-tech-3-tools/map-compiler/pull/13)
* Added support for `$whiteimage` and `*white` values for `q3map_lightImage` [#15](https://github.com/id-tech-3-tools/map-compiler/pull/15)
* Added `_bounceColor` worldspawn key to set global color value used for radiosity lighting [#16](https://github.com/id-tech-3-tools/map-compiler/pull/16)
  * Shaders with `q3map_lightImage` will ignore this and use the specified image for radiosity color instead
* Disabled `-connect` functionality. XML broadcasting is disabled, and in future be either removed or replaced. This means, as of current version, you should not use compiler with Radiant, as it won't be able to print any output in logging window.
