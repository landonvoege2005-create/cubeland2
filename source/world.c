#include "world.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define IDX(x, y, z) (((y) * WORLD_Z + (z)) * WORLD_X + (x))

static uint8_t g_blocks[WORLD_X * WORLD_Y * WORLD_Z];
static uint32_t g_seed;

/* ------------------------------------------------------------------ */
/* Block properties                                                    */
/* ------------------------------------------------------------------ */

static const char* const kNames[B_COUNT] = {
    "Air", "Grass", "Dirt", "Stone", "Cobblestone", "Sand",
    "Log", "Leaves", "Planks", "Water", "Brick", "Bedrock",
};

const char* block_name(uint8_t b) { return b < B_COUNT ? kNames[b] : "?"; }

bool block_is_solid(uint8_t b) { return b != B_AIR && b != B_WATER; }
bool block_is_opaque(uint8_t b) { return b != B_AIR && b != B_WATER; }

int block_tile(uint8_t b, int face)
{
    switch (b) {
    case B_GRASS:
        if (face == FACE_PY) return T_GRASS_TOP;
        if (face == FACE_NY) return T_DIRT;
        return T_GRASS_SIDE;
    case B_DIRT:    return T_DIRT;
    case B_STONE:   return T_STONE;
    case B_COBBLE:  return T_COBBLE;
    case B_SAND:    return T_SAND;
    case B_LOG:     return (face == FACE_PY || face == FACE_NY) ? T_LOG_TOP : T_LOG_SIDE;
    case B_LEAVES:  return T_LEAVES;
    case B_PLANKS:  return T_PLANKS;
    case B_WATER:   return T_WATER;
    case B_BRICK:   return T_BRICK;
    case B_BEDROCK: return T_BEDROCK;
    default:        return T_STONE;
    }
}

/* ------------------------------------------------------------------ */
/* Storage                                                             */
/* ------------------------------------------------------------------ */

uint8_t world_get(int x, int y, int z)
{
    if (y < 0) return B_BEDROCK;
    if (y >= WORLD_Y || x < 0 || z < 0 || x >= WORLD_X || z >= WORLD_Z) return B_AIR;
    return g_blocks[IDX(x, y, z)];
}

void world_set(int x, int y, int z, uint8_t b)
{
    if (y < 0 || y >= WORLD_Y || x < 0 || z < 0 || x >= WORLD_X || z >= WORLD_Z) return;
    g_blocks[IDX(x, y, z)] = b;
}

uint32_t world_seed(void) { return g_seed; }

int world_surface_height(int x, int z)
{
    for (int y = WORLD_Y - 1; y >= 0; y--)
        if (block_is_solid(world_get(x, y, z))) return y;
    return -1;
}

/* ------------------------------------------------------------------ */
/* Noise                                                               */
/* ------------------------------------------------------------------ */

static uint32_t hash3(int x, int z, uint32_t seed)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)z * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static float rnd(int x, int z, uint32_t seed) { return (hash3(x, z, seed) & 0xFFFF) / 65535.0f; }

static float smoothstep1(float t) { return t * t * (3.0f - 2.0f * t); }

static float value_noise(float x, float z, uint32_t seed)
{
    int xi = (int)floorf(x), zi = (int)floorf(z);
    float tx = smoothstep1(x - xi), tz = smoothstep1(z - zi);
    float a = rnd(xi, zi, seed), b = rnd(xi + 1, zi, seed);
    float c = rnd(xi, zi + 1, seed), d = rnd(xi + 1, zi + 1, seed);
    float ab = a + (b - a) * tx, cd = c + (d - c) * tx;
    return ab + (cd - ab) * tz;
}

static float fbm(float x, float z, uint32_t seed, int octaves)
{
    float sum = 0, amp = 1, norm = 0;
    for (int i = 0; i < octaves; i++) {
        sum += value_noise(x, z, seed + i * 101u) * amp;
        norm += amp;
        amp *= 0.5f;
        x *= 2.0f;
        z *= 2.0f;
    }
    return sum / norm;
}

/* ------------------------------------------------------------------ */
/* Generation                                                          */
/* ------------------------------------------------------------------ */

static void place_tree(int x, int ground, int z, uint32_t h)
{
    int trunk = 4 + (int)(h % 2);
    for (int i = 1; i <= trunk; i++) world_set(x, ground + i, z, B_LOG);
    int top = ground + trunk;
    for (int dy = -2; dy <= 1; dy++) {
        int r = dy <= -1 ? 2 : 1;
        for (int dx = -r; dx <= r; dx++)
            for (int dz = -r; dz <= r; dz++) {
                bool corner = (dx == -r || dx == r) && (dz == -r || dz == r);
                if (corner && (dy == 1 || (hash3(x + dx * 7, z + dz * 13 + dy, h) & 1))) continue;
                if (world_get(x + dx, top + dy, z + dz) == B_AIR)
                    world_set(x + dx, top + dy, z + dz, B_LEAVES);
            }
    }
}

void world_generate(uint32_t seed)
{
    g_seed = seed;
    memset(g_blocks, 0, sizeof(g_blocks));

    static uint8_t heights[WORLD_X][WORLD_Z];

    for (int x = 0; x < WORLD_X; x++)
        for (int z = 0; z < WORLD_Z; z++) {
            float n = fbm(x / 40.0f, z / 40.0f, seed, 4);
            float m = fbm(x / 110.0f + 50.0f, z / 110.0f, seed + 7u, 2);
            float mount = m > 0.5f ? (m - 0.5f) * 2.0f : 0.0f;
            int h = 12 + (int)(n * 22.0f + mount * mount * 22.0f);
            if (h > WORLD_Y - 10) h = WORLD_Y - 10;
            if (h < 2) h = 2;
            heights[x][z] = (uint8_t)h;

            bool beach = h <= SEA_LEVEL + 1;
            for (int y = 0; y <= h; y++) {
                uint8_t b;
                if (y == 0) b = B_BEDROCK;
                else if (y < h - 3) b = B_STONE;
                else if (y < h) b = beach ? B_SAND : B_DIRT;
                else b = beach ? B_SAND : B_GRASS;
                world_set(x, y, z, b);
            }
            for (int y = h + 1; y <= SEA_LEVEL; y++) world_set(x, y, z, B_WATER);
        }

    for (int x = 3; x < WORLD_X - 3; x++)
        for (int z = 3; z < WORLD_Z - 3; z++) {
            int h = heights[x][z];
            if (world_get(x, h, z) != B_GRASS) continue;
            if (h + 8 >= WORLD_Y) continue;
            uint32_t r = hash3(x, z, seed ^ 0xBEEFu);
            if (r % 1000 < 18 && world_get(x, h + 1, z) == B_AIR) place_tree(x, h, z, r);
        }
}

/* ------------------------------------------------------------------ */
/* Ray cast (Amanatides & Woo voxel traversal)                         */
/* ------------------------------------------------------------------ */

bool world_raycast(float ox, float oy, float oz, float dx, float dy, float dz,
                   float maxDist, int hit[3], int prev[3])
{
    int x = (int)floorf(ox), y = (int)floorf(oy), z = (int)floorf(oz);
    int sx = dx > 0 ? 1 : -1, sy = dy > 0 ? 1 : -1, sz = dz > 0 ? 1 : -1;
    const float BIG = 1e30f;
    float tdx = dx != 0 ? fabsf(1.0f / dx) : BIG;
    float tdy = dy != 0 ? fabsf(1.0f / dy) : BIG;
    float tdz = dz != 0 ? fabsf(1.0f / dz) : BIG;
    float tmx = dx != 0 ? (dx > 0 ? (x + 1 - ox) : (ox - x)) * tdx : BIG;
    float tmy = dy != 0 ? (dy > 0 ? (y + 1 - oy) : (oy - y)) * tdy : BIG;
    float tmz = dz != 0 ? (dz > 0 ? (z + 1 - oz) : (oz - z)) * tdz : BIG;

    int px = x, py = y, pz = z;
    float t = 0;
    while (t <= maxDist) {
        if (block_is_solid(world_get(x, y, z)) && y >= 0) {
            hit[0] = x; hit[1] = y; hit[2] = z;
            prev[0] = px; prev[1] = py; prev[2] = pz;
            return true;
        }
        px = x; py = y; pz = z;
        if (tmx < tmy && tmx < tmz) { x += sx; t = tmx; tmx += tdx; }
        else if (tmy < tmz)         { y += sy; t = tmy; tmy += tdy; }
        else                        { z += sz; t = tmz; tmz += tdz; }
    }
    return false;
}

/* ------------------------------------------------------------------ */
/* Save / load                                                         */
/* ------------------------------------------------------------------ */

typedef struct {
    char magic[4];
    uint32_t version;
    uint32_t seed;
    uint32_t sx, sy, sz;
    SaveExtra extra;
} SaveHeader;

bool world_save(const char* path, const SaveExtra* extra)
{
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    SaveHeader h;
    memcpy(h.magic, "CUBL", 4);
    h.version = 1;
    h.seed = g_seed;
    h.sx = WORLD_X; h.sy = WORLD_Y; h.sz = WORLD_Z;
    h.extra = *extra;
    bool ok = fwrite(&h, sizeof(h), 1, f) == 1 &&
              fwrite(g_blocks, sizeof(g_blocks), 1, f) == 1;
    fclose(f);
    return ok;
}

bool world_load(const char* path, SaveExtra* extra)
{
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    SaveHeader h;
    bool ok = fread(&h, sizeof(h), 1, f) == 1 && memcmp(h.magic, "CUBL", 4) == 0 &&
              h.version == 1 && h.sx == WORLD_X && h.sy == WORLD_Y && h.sz == WORLD_Z;
    if (ok) ok = fread(g_blocks, sizeof(g_blocks), 1, f) == 1;
    fclose(f);
    if (ok) {
        g_seed = h.seed;
        *extra = h.extra;
    }
    return ok;
}
