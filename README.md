# Cubeland

An original block-building sandbox for the Nintendo 3DS. Explore a generated world of hills, beaches, lakes and trees. You can break and place blocks, swim, and fly. It also supports the 3D slider.

All textures are generated in code, so the game has no image files.

## Controls

| Input | Action |
|---|---|
| Circle Pad | Move |
| C-Stick (New 3DS) or A / B / X / Y | Look around |
| D-Pad Up | Jump, swim up, or fly up |
| D-Pad Down | Fly down |
| L / ZL | Break block (hold to keep breaking) |
| R / ZR | Place block |
| D-Pad Left / Right, or touch | Choose block in the hotbar |
| SELECT | Toggle flying |
| Touch **Save** | Save the world |
| START | Save and quit |

The world is saved to `sdmc:/3ds/cubeland/world.bin`. Delete that file to get a brand new world.

## Building

### Option A: GitHub (nothing to install)
1. Create a new GitHub repository and upload everything in this folder, including the hidden `.github` folder.
2. Open the **Actions** tab. The *Build Cubeland* workflow runs automatically.
3. When it finishes, download the **cubeland-3dsx** artifact. It's a zip that contains `cubeland.3dsx`.

### Option B: On your computer
1. Install devkitPro by following https://devkitpro.org/wiki/Getting_Started. Choose the **3DS development** packages, which include devkitARM, libctru, citro3d and citro2d.
2. In this folder, run:
   ```
   make
   ```
3. This produces `cubeland.3dsx`.

## Running

- **Real 3DS** (with custom firmware and the Homebrew Launcher): copy `cubeland.3dsx` to `sd:/3ds/` and start it from the Homebrew Launcher.
- **Emulator** (Azahar, Lime3DS, etc.): open `cubeland.3dsx` with *File > Load File*.

## Code layout

| File | What it does |
|---|---|
| `source/main.c` | Startup, input, GPU rendering (citro3d), touch-screen HUD (citro2d) |
| `source/world.c` | Block storage, terrain and tree generation, ray casting, save/load |
| `source/mesh.c` | Turns each 16×16 chunk into triangles, keeping only the visible faces |
| `source/player.c` | Walking, jumping, swimming, flying, and collision |
| `source/textures.c` | Procedural texture atlas |
| `source/vshader.v.pica` | Vertex shader (transform, face shading, distance fog) |

The world is 128 × 64 × 128 blocks, which fits easily in the memory of an original 3DS.

## Ideas for next steps
- More block types: add them to the enum in `world.h`, give each a tile in `textures.c`, and add it to `kHotbar` in `main.c`
- Caves (3D noise in `world_generate`)
- An outline around the block you're aiming at
- Day/night cycle (change the sky colour and the face shading over time)
