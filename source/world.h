#ifndef CUBELAND_WORLD_H
#define CUBELAND_WORLD_H

#include <stdint.h>
#include <stdbool.h>

#define WORLD_X 128
#define WORLD_Y 64
#define WORLD_Z 128
#define CHUNK_SIZE 16
#define CHUNKS_X (WORLD_X / CHUNK_SIZE)
#define CHUNKS_Z (WORLD_Z / CHUNK_SIZE)
#define SEA_LEVEL 24

enum {
    B_AIR = 0,
    B_GRASS,
    B_DIRT,
    B_STONE,
    B_COBBLE,
    B_SAND,
    B_LOG,
    B_LEAVES,
    B_PLANKS,
    B_WATER,
    B_BRICK,
    B_BEDROCK,
    B_COUNT
};

/* Faces: 0 +X, 1 -X, 2 +Y (top), 3 -Y (bottom), 4 +Z, 5 -Z */
enum { FACE_PX = 0, FACE_NX, FACE_PY, FACE_NY, FACE_PZ, FACE_NZ };

/* Atlas tiles (4x4 grid of 16x16 tiles) */
enum {
    T_GRASS_TOP = 0,
    T_GRASS_SIDE,
    T_DIRT,
    T_STONE,
    T_COBBLE,
    T_SAND,
    T_LOG_SIDE,
    T_LOG_TOP,
    T_LEAVES,
    T_PLANKS,
    T_WATER,
    T_BRICK,
    T_BEDROCK,
    T_COUNT
};

typedef struct {
    float x, y, z;
    float yaw, pitch;
    int flying;
} SaveExtra;

uint8_t world_get(int x, int y, int z);
void world_set(int x, int y, int z, uint8_t b);
void world_generate(uint32_t seed);
uint32_t world_seed(void);
int world_surface_height(int x, int z); /* y of highest solid block, -1 if none */

bool block_is_solid(uint8_t b);   /* collides with the player */
bool block_is_opaque(uint8_t b);  /* hides neighbouring faces */
int block_tile(uint8_t b, int face);
const char* block_name(uint8_t b);

/* Voxel ray cast. Returns true when a solid block is hit within maxDist.
   hit = the block, prev = the empty cell the ray was in just before it. */
bool world_raycast(float ox, float oy, float oz, float dx, float dy, float dz,
                   float maxDist, int hit[3], int prev[3]);

bool world_save(const char* path, const SaveExtra* extra);
bool world_load(const char* path, SaveExtra* extra);

#endif
