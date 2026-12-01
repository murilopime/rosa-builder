# Rosa Builder

Rosa Builder is a 3D map editor for **Sub Rosa Alpha 24** (0.24), made by murilopime. It opens the game's `data` folder directly, lets you change the city, and saves it back in the game's own format.

## What you can do

- **See the city in 3D**: roads, sidewalks, ground, and buildings.
- **Move roads one at a time**: the roads in line stay put, corners stretch to stay joined, and crossings reconnect where the road lands. An option moves the connected roads too.
- **Lay and delete roads**, with a preview before you click.
- **Place, move, rotate, copy, and delete buildings.**
- **Paint the ground**: sidewalks, ramps, blocks, low walls, and posts.
- **Edit building walls**: windows, glass, doors, and parking gaps, with the game's own wall types.
- **Save safely**: only the files you changed are written, and the old ones go to `pafta_backups` first.

## How to use

1. Make a copy of your game folder.
2. Open the copy's `data` folder in Rosa Builder.
3. Edit the city and save.
4. Start the game from the copy to see the result.

## Not ready yet

- Some building materials show without their texture.
- Guards, prizes, and areas inside buildings.
- The train track is not drawn.
- Maps saved by the editor still need testing in the game.

## Build

On Windows, with Visual Studio 2022 (C++ desktop workload), in a Developer Command Prompt:

```bat
build.bat release
build\dev-msvc\Release\RosaBuilder.exe
```

## Credits and license

Based on [Pafta](https://github.com/noche-x/pafta) by noche, modified since December 2026. The Alpha 24 formats were learned from [OpenSubRosa24](https://github.com/TheGreatVulpzin/OpenSubRosa24). Licensed under [GPL-2.0-only](LICENSE); see also the [third-party notices](THIRD_PARTY_NOTICES.md).
