#ifndef CUBELAND_TEXTURES_H
#define CUBELAND_TEXTURES_H

#include <stdint.h>

#define TILE_PX 16
#define ATLAS_TILES 4
#define ATLAS_SIZE (TILE_PX * ATLAS_TILES)

/* Fills rgba[ATLAS_SIZE*ATLAS_SIZE] with 0xRRGGBBAA pixels, first row = top of image. */
void textures_generate(uint32_t* rgba);

/* UVs for a tile. v grows upward (v1 is the top edge of the tile). */
void atlas_tile_uv(int tile, float* u0, float* v0, float* u1, float* v1);

#endif
