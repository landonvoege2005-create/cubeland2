/* Procedurally generated block textures - every pixel is computed here,
   so the game ships without any image assets. */
#include "textures.h"
#include "world.h"

#include <math.h>

static uint32_t thash(int x, int y, int salt)
{
    uint32_t h = (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)salt * 83492791u;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return h;
}

/* random in [-1, 1] */
static float tr(int x, int y, int salt) { return ((thash(x, y, salt) & 0xFFFF) / 32767.5f) - 1.0f; }

static int clampi(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

static uint32_t rgba(int r, int g, int b, int a)
{
    return ((uint32_t)clampi(r) << 24) | ((uint32_t)clampi(g) << 16) | ((uint32_t)clampi(b) << 8) |
           (uint32_t)clampi(a);
}

static uint32_t shade(int r, int g, int b, float k, int a)
{
    return rgba((int)(r * k), (int)(g * k), (int)(b * k), a);
}

static uint32_t tile_pixel(int t, int x, int y)
{
    float n = tr(x, y, t + 1);
    switch (t) {
    case T_GRASS_TOP:
        return shade(92, 160, 58, 1.0f + n * 0.14f + (tr(x / 2, y / 2, 77) > 0.6f ? 0.12f : 0.0f), 255);

    case T_DIRT:
    case T_GRASS_SIDE: {
        if (t == T_GRASS_SIDE) {
            int edge = 3 + (int)((tr(x, 0, 91) + 1.0f) * 1.2f);
            if (y < edge) return shade(92, 160, 58, 1.0f + n * 0.14f, 255);
        }
        float k = 1.0f + n * 0.12f;
        if (tr(x, y, 55) > 0.82f) k *= 0.72f;
        if (tr(x, y, 56) > 0.9f) k *= 1.2f;
        return shade(130, 92, 62, k, 255);
    }

    case T_STONE: {
        float k = 1.0f + n * 0.08f;
        if (tr(x / 3, y / 2, 31) > 0.55f) k *= 0.84f;
        return shade(128, 128, 132, k, 255);
    }

    case T_COBBLE: {
        /* Worley cells: dark seams between rounded stones */
        float best = 99, second = 99;
        int best_i = 0;
        for (int i = 0; i < 7; i++) {
            float px = (thash(i, 0, 401) % 160) / 10.0f, py = (thash(i, 1, 402) % 160) / 10.0f;
            for (int ox = -1; ox <= 1; ox++)
                for (int oy = -1; oy <= 1; oy++) {
                    float dx = x + 0.5f - (px + ox * 16), dy = y + 0.5f - (py + oy * 16);
                    float d = sqrtf(dx * dx + dy * dy);
                    if (d < best) { second = best; best = d; best_i = i; }
                    else if (d < second) second = d;
                }
        }
        if (second - best < 1.1f) return shade(70, 70, 74, 1.0f + n * 0.1f, 255);
        float k = 0.95f + tr(best_i, 3, 9) * 0.12f + n * 0.07f - best * 0.02f;
        return shade(140, 140, 144, k, 255);
    }

    case T_SAND:
        return shade(222, 208, 160, 1.0f + n * 0.06f + (tr(x, y, 8) > 0.85f ? -0.08f : 0.0f), 255);

    case T_LOG_SIDE: {
        float k = 1.0f + n * 0.08f;
        int stripe = (x * 5 + (int)(tr(x, y / 4, 12) * 2)) % 7;
        if (stripe == 0 || stripe == 3) k *= 0.72f;
        return shade(104, 78, 48, k, 255);
    }

    case T_LOG_TOP: {
        float dx = x - 7.5f, dy = y - 7.5f;
        float d = sqrtf(dx * dx + dy * dy);
        if (d > 6.6f) return shade(104, 78, 48, 1.0f + n * 0.08f, 255);
        float k = ((int)(d * 0.9f) % 2) ? 0.86f : 1.0f;
        return shade(184, 150, 96, k + n * 0.05f, 255);
    }

    case T_LEAVES: {
        float k = 0.9f + n * 0.22f;
        if (tr(x, y, 66) > 0.72f) k *= 0.6f;
        return shade(54, 122, 40, k, 255);
    }

    case T_PLANKS: {
        int board = y / 4;
        int seam = (board * 5 + 3) % 16;
        float k = 1.0f + tr(x / 4, board, 19) * 0.05f + n * 0.04f;
        if (y % 4 == 3 || x == seam) k *= 0.7f;
        return shade(170, 132, 80, k, 255);
    }

    case T_WATER: {
        float w = sinf((x + y * 0.6f) * 0.8f) * 0.08f + n * 0.04f;
        return shade(52, 96, 210, 1.0f + w, 168);
    }

    case T_BRICK: {
        int row = y / 4;
        int off = (row % 2) ? 4 : 0;
        bool mortar = (y % 4 == 3) || ((x + off) % 8 == 7);
        if (mortar) return shade(178, 172, 160, 1.0f + n * 0.05f, 255);
        return shade(156, 70, 54, 1.0f + n * 0.09f + tr((x + off) / 8, row, 4) * 0.06f, 255);
    }

    case T_BEDROCK: {
        float k = 0.55f + (tr(x, y, 3) + 1.0f) * 0.35f;
        return shade(96, 96, 96, k, 255);
    }

    default:
        return rgba(255, 0, 255, 255);
    }
}

void textures_generate(uint32_t* out)
{
    for (int i = 0; i < ATLAS_SIZE * ATLAS_SIZE; i++) out[i] = rgba(255, 0, 255, 255);
    for (int t = 0; t < T_COUNT; t++) {
        int tx = (t % ATLAS_TILES) * TILE_PX, ty = (t / ATLAS_TILES) * TILE_PX;
        for (int y = 0; y < TILE_PX; y++)
            for (int x = 0; x < TILE_PX; x++)
                out[(ty + y) * ATLAS_SIZE + tx + x] = tile_pixel(t, x, y);
    }
}

void atlas_tile_uv(int tile, float* u0, float* v0, float* u1, float* v1)
{
    const float eps = 0.1f / ATLAS_SIZE;
    int col = tile % ATLAS_TILES, row = tile / ATLAS_TILES;
    *u0 = (float)(col * TILE_PX) / ATLAS_SIZE + eps;
    *u1 = (float)((col + 1) * TILE_PX) / ATLAS_SIZE - eps;
    /* image row 0 is the top of the texture, which is v = 1 */
    *v1 = 1.0f - (float)(row * TILE_PX) / ATLAS_SIZE - eps;
    *v0 = 1.0f - (float)((row + 1) * TILE_PX) / ATLAS_SIZE + eps;
}
