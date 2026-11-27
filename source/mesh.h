#ifndef CUBELAND_MESH_H
#define CUBELAND_MESH_H

#include <stdint.h>

typedef struct {
    float x, y, z;
    float u, v;
    float shade;
} Vertex;

#define MESH_MAX_VERTS 65532

typedef struct {
    Vertex* verts;     /* capacity MESH_MAX_VERTS */
    uint16_t* idx;     /* capacity MESH_MAX_VERTS / 4 * 6 */
    int nverts;
    int nidx;
    int nidxOpaque;    /* indices [0, nidxOpaque) are opaque, the rest is water */
} MeshBuilder;

int mesh_builder_init(MeshBuilder* mb);   /* returns 0 on failure */
void mesh_builder_free(MeshBuilder* mb);
void mesh_build_chunk(MeshBuilder* mb, int cx, int cz);

#endif
