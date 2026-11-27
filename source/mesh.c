#include "mesh.h"
#include "world.h"
#include "textures.h"

#include <stdlib.h>

/* Corner positions for each face, counter-clockwise when seen from outside:
   bottom-left, bottom-right, top-right, top-left (in texture space). */
static const int8_t kFaceCorners[6][4][3] = {
    /* +X */ {{1, 0, 1}, {1, 0, 0}, {1, 1, 0}, {1, 1, 1}},
    /* -X */ {{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}},
    /* +Y */ {{0, 1, 1}, {1, 1, 1}, {1, 1, 0}, {0, 1, 0}},
    /* -Y */ {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}},
    /* +Z */ {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}},
    /* -Z */ {{1, 0, 0}, {0, 0, 0}, {0, 1, 0}, {1, 1, 0}},
};

static const int8_t kFaceNormal[6][3] = {
    {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1},
};

static const float kFaceShade[6] = {0.80f, 0.80f, 1.00f, 0.50f, 0.65f, 0.65f};

int mesh_builder_init(MeshBuilder* mb)
{
    mb->verts = (Vertex*)malloc(sizeof(Vertex) * MESH_MAX_VERTS);
    mb->idx = (uint16_t*)malloc(sizeof(uint16_t) * (MESH_MAX_VERTS / 4) * 6);
    mb->nverts = mb->nidx = mb->nidxOpaque = 0;
    return mb->verts && mb->idx;
}

void mesh_builder_free(MeshBuilder* mb)
{
    free(mb->verts);
    free(mb->idx);
    mb->verts = NULL;
    mb->idx = NULL;
}

static void emit_face(MeshBuilder* mb, int x, int y, int z, int face, int tile, float topY)
{
    if (mb->nverts + 4 > MESH_MAX_VERTS) return;

    float u0, v0, u1, v1;
    atlas_tile_uv(tile, &u0, &v0, &u1, &v1);
    const float uv[4][2] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
    float shade = kFaceShade[face];

    uint16_t base = (uint16_t)mb->nverts;
    for (int i = 0; i < 4; i++) {
        Vertex* v = &mb->verts[mb->nverts++];
        v->x = (float)(x + kFaceCorners[face][i][0]);
        v->y = kFaceCorners[face][i][1] ? (float)y + topY : (float)y;
        v->z = (float)(z + kFaceCorners[face][i][2]);
        v->u = uv[i][0];
        v->v = uv[i][1];
        v->shade = shade;
    }
    uint16_t* id = &mb->idx[mb->nidx];
    id[0] = base; id[1] = base + 1; id[2] = base + 2;
    id[3] = base; id[4] = base + 2; id[5] = base + 3;
    mb->nidx += 6;
}

void mesh_build_chunk(MeshBuilder* mb, int cx, int cz)
{
    mb->nverts = mb->nidx = mb->nidxOpaque = 0;
    int x0 = cx * CHUNK_SIZE, z0 = cz * CHUNK_SIZE;

    /* Pass 0: opaque blocks, pass 1: water */
    for (int pass = 0; pass < 2; pass++) {
        for (int y = 0; y < WORLD_Y; y++)
            for (int z = z0; z < z0 + CHUNK_SIZE; z++)
                for (int x = x0; x < x0 + CHUNK_SIZE; x++) {
                    uint8_t b = world_get(x, y, z);
                    if (b == B_AIR) continue;
                    bool water = b == B_WATER;
                    if (water != (pass == 1)) continue;

                    float topY = 1.0f;
                    if (water && world_get(x, y + 1, z) != B_WATER) topY = 0.875f;

                    for (int f = 0; f < 6; f++) {
                        uint8_t n = world_get(x + kFaceNormal[f][0], y + kFaceNormal[f][1],
                                              z + kFaceNormal[f][2]);
                        bool visible = water ? (n == B_AIR || (f == FACE_PY && topY < 1.0f && n != B_WATER))
                                             : !block_is_opaque(n);
                        if (!visible) continue;
                        emit_face(mb, x, y, z, f, block_tile(b, f), topY);
                    }
                }
        if (pass == 0) mb->nidxOpaque = mb->nidx;
    }
}
