/*
 * Cubeland - an original block-building sandbox for the Nintendo 3DS.
 * Built on libctru + citro3d (3D world) + citro2d (HUD / touch screen).
 */
#include <3ds.h>
#include <citro3d.h>
#include <citro2d.h>

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "mesh.h"
#include "player.h"
#include "textures.h"
#include "vshader_shbin.h"
#include "world.h"

#define SAVE_DIR "sdmc:/3ds/cubeland"
#define SAVE_PATH SAVE_DIR "/world.bin"

#define DISPLAY_TRANSFER_FLAGS                                                                  \
    (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) |            \
     GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
     GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

/* Sky colour in the two byte orders the GPU wants */
#define SKY_R 0x8C
#define SKY_G 0xC4
#define SKY_B 0xF0
#define SKY_CLEAR ((SKY_R << 24) | (SKY_G << 16) | (SKY_B << 8) | 0xFF) /* 0xRRGGBBAA */
#define SKY_TEXENV (0xFF000000 | (SKY_B << 16) | (SKY_G << 8) | SKY_R)  /* 0xAABBGGRR */

#define FOG_START 34.0f
#define FOG_END 60.0f
#define DRAW_RADIUS (FOG_END + 12.0f)
#define REACH 6.0f
#define MAX_REBUILDS_PER_FRAME 4

/* ------------------------------------------------------------------ */

typedef struct {
    Vertex* vbo;
    u16* ibo;
    int nidx;
    int nidxOpaque;
    bool dirty;
} ChunkMesh;

static ChunkMesh s_chunks[CHUNKS_Z][CHUNKS_X];
static MeshBuilder s_builder;

static DVLB_s* s_vshaderDvlb;
static shaderProgram_s s_program;
static int s_uProjection, s_uModelView, s_uFog;
static C3D_Tex s_atlas;

static Tex3DS_SubTexture s_tileSub[T_COUNT];

/* GPU buffers can still be in use for a couple of frames after we replace
   them, so frees are deferred by three frames. */
#define GC_SLOTS 3
#define GC_MAX 64
static void* s_gc[GC_SLOTS][GC_MAX];
static int s_gcCount[GC_SLOTS];
static u32 s_frame;

static void gc_defer(void* p)
{
    if (!p) return;
    int slot = s_frame % GC_SLOTS;
    if (s_gcCount[slot] < GC_MAX) s_gc[slot][s_gcCount[slot]++] = p;
    else { C3D_FrameSync(); linearFree(p); }
}

static void gc_collect(void)
{
    int slot = s_frame % GC_SLOTS;
    for (int i = 0; i < s_gcCount[slot]; i++) linearFree(s_gc[slot][i]);
    s_gcCount[slot] = 0;
}

/* ------------------------------------------------------------------ */
/* Texture atlas                                                       */
/* ------------------------------------------------------------------ */

static inline u32 morton(u32 x, u32 y)
{
    return (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3);
}

static void init_atlas(void)
{
    static u32 pixels[ATLAS_SIZE * ATLAS_SIZE];
    textures_generate(pixels);

    C3D_TexInit(&s_atlas, ATLAS_SIZE, ATLAS_SIZE, GPU_RGBA8);
    u32* dst = (u32*)s_atlas.data;
    /* convert to the PICA200's 8x8 tiled, bottom-up layout */
    for (u32 y = 0; y < ATLAS_SIZE; y++)
        for (u32 x = 0; x < ATLAS_SIZE; x++) {
            u32 fy = ATLAS_SIZE - 1 - y;
            u32 off = ((fy >> 3) * (ATLAS_SIZE >> 3) + (x >> 3)) * 64 + morton(x & 7, fy & 7);
            dst[off] = pixels[y * ATLAS_SIZE + x];
        }
    C3D_TexFlush(&s_atlas);
    C3D_TexSetFilter(&s_atlas, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&s_atlas, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

    for (int t = 0; t < T_COUNT; t++) {
        int col = t % ATLAS_TILES, row = t / ATLAS_TILES;
        s_tileSub[t].width = TILE_PX;
        s_tileSub[t].height = TILE_PX;
        s_tileSub[t].left = (float)(col * TILE_PX) / ATLAS_SIZE;
        s_tileSub[t].right = (float)((col + 1) * TILE_PX) / ATLAS_SIZE;
        s_tileSub[t].top = 1.0f - (float)(row * TILE_PX) / ATLAS_SIZE;
        s_tileSub[t].bottom = 1.0f - (float)((row + 1) * TILE_PX) / ATLAS_SIZE;
    }
}

/* ------------------------------------------------------------------ */
/* Chunk meshes                                                        */
/* ------------------------------------------------------------------ */

static void rebuild_chunk(int cx, int cz)
{
    ChunkMesh* c = &s_chunks[cz][cx];
    mesh_build_chunk(&s_builder, cx, cz);

    gc_defer(c->vbo);
    gc_defer(c->ibo);
    c->vbo = NULL;
    c->ibo = NULL;
    c->nidx = c->nidxOpaque = 0;
    c->dirty = false;
    if (s_builder.nidx == 0) return;

    size_t vsize = sizeof(Vertex) * s_builder.nverts;
    size_t isize = sizeof(u16) * s_builder.nidx;
    Vertex* vbo = (Vertex*)linearAlloc(vsize);
    u16* ibo = (u16*)linearAlloc(isize);
    if (!vbo || !ibo) {
        if (vbo) linearFree(vbo);
        if (ibo) linearFree(ibo);
        c->dirty = true; /* try again later */
        return;
    }
    memcpy(vbo, s_builder.verts, vsize);
    memcpy(ibo, s_builder.idx, isize);
    GSPGPU_FlushDataCache(vbo, vsize);
    GSPGPU_FlushDataCache(ibo, isize);

    c->vbo = vbo;
    c->ibo = ibo;
    c->nidx = s_builder.nidx;
    c->nidxOpaque = s_builder.nidxOpaque;
}

static void mark_dirty(int x, int z)
{
    int cx = x / CHUNK_SIZE, cz = z / CHUNK_SIZE;
    int lx = x % CHUNK_SIZE, lz = z % CHUNK_SIZE;
    s_chunks[cz][cx].dirty = true;
    if (lx == 0 && cx > 0) s_chunks[cz][cx - 1].dirty = true;
    if (lx == CHUNK_SIZE - 1 && cx < CHUNKS_X - 1) s_chunks[cz][cx + 1].dirty = true;
    if (lz == 0 && cz > 0) s_chunks[cz - 1][cx].dirty = true;
    if (lz == CHUNK_SIZE - 1 && cz < CHUNKS_Z - 1) s_chunks[cz + 1][cx].dirty = true;
}

static void rebuild_dirty(const Player* p)
{
    /* nearest dirty chunks first */
    for (int n = 0; n < MAX_REBUILDS_PER_FRAME; n++) {
        int bx = -1, bz = -1;
        float best = 1e30f;
        for (int cz = 0; cz < CHUNKS_Z; cz++)
            for (int cx = 0; cx < CHUNKS_X; cx++) {
                if (!s_chunks[cz][cx].dirty) continue;
                float dx = (cx + 0.5f) * CHUNK_SIZE - p->x, dz = (cz + 0.5f) * CHUNK_SIZE - p->z;
                float d = dx * dx + dz * dz;
                if (d < best) { best = d; bx = cx; bz = cz; }
            }
        if (bx < 0) return;
        rebuild_chunk(bx, bz);
    }
}

static void free_all_chunks(void)
{
    for (int cz = 0; cz < CHUNKS_Z; cz++)
        for (int cx = 0; cx < CHUNKS_X; cx++) {
            if (s_chunks[cz][cx].vbo) linearFree(s_chunks[cz][cx].vbo);
            if (s_chunks[cz][cx].ibo) linearFree(s_chunks[cz][cx].ibo);
            s_chunks[cz][cx].vbo = NULL;
            s_chunks[cz][cx].ibo = NULL;
        }
    for (int s = 0; s < GC_SLOTS; s++) {
        for (int i = 0; i < s_gcCount[s]; i++) linearFree(s_gc[s][i]);
        s_gcCount[s] = 0;
    }
}

/* ------------------------------------------------------------------ */
/* 3D rendering                                                        */
/* ------------------------------------------------------------------ */

static void init_shader(void)
{
    s_vshaderDvlb = DVLB_ParseFile((u32*)vshader_shbin, vshader_shbin_size);
    shaderProgramInit(&s_program);
    shaderProgramSetVsh(&s_program, &s_vshaderDvlb->DVLE[0]);
    s_uProjection = shaderInstanceGetUniformLocation(s_program.vertexShader, "projection");
    s_uModelView = shaderInstanceGetUniformLocation(s_program.vertexShader, "modelView");
    s_uFog = shaderInstanceGetUniformLocation(s_program.vertexShader, "fogParams");
}

/* citro2d changes GPU state, so the 3D state is re-applied before each 3D pass */
static void setup_3d_state(void)
{
    C3D_BindProgram(&s_program);

    C3D_AttrInfo* attr = C3D_GetAttrInfo();
    AttrInfo_Init(attr);
    AttrInfo_AddLoader(attr, 0, GPU_FLOAT, 3); /* position */
    AttrInfo_AddLoader(attr, 1, GPU_FLOAT, 2); /* texcoord */
    AttrInfo_AddLoader(attr, 2, GPU_FLOAT, 1); /* shade */

    C3D_TexBind(0, &s_atlas);

    /* stage 0: rgb = texture * shade, alpha = texture alpha */
    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_TEXTURE0, GPU_PRIMARY_COLOR, 0);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
    C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, 0, 0);
    C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);

    /* stage 1: rgb = mix(sky, previous, fog factor from vertex alpha) */
    env = C3D_GetTexEnv(1);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_PREVIOUS, GPU_CONSTANT, GPU_PRIMARY_COLOR);
    C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_ALPHA);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_INTERPOLATE);
    C3D_TexEnvSrc(env, C3D_Alpha, GPU_PREVIOUS, 0, 0);
    C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
    C3D_TexEnvColor(env, SKY_TEXENV);

    for (int i = 2; i < 6; i++) C3D_TexEnvInit(C3D_GetTexEnv(i));

    C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
    C3D_CullFace(GPU_CULL_BACK_CCW);
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA,
                   GPU_ONE_MINUS_SRC_ALPHA);
}

static void render_world(const Player* p, float iod)
{
    C3D_Mtx projection, view;
    Mtx_PerspStereoTilt(&projection, C3D_AngleFromDegrees(66.0f), C3D_AspectRatioTop, 0.08f, 200.0f, iod,
                        2.0f, false);

    float dx, dy, dz;
    player_look_dir(p, &dx, &dy, &dz);
    float ex = p->x, ey = p->y + PLAYER_EYE, ez = p->z;
    Mtx_LookAt(&view, FVec3_New(ex, ey, ez), FVec3_New(ex + dx, ey + dy, ez + dz), FVec3_New(0, 1, 0), false);

    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_uProjection, &projection);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, s_uModelView, &view);
    C3D_FVUnifSet(GPU_VERTEX_SHADER, s_uFog, -1.0f / (FOG_END - FOG_START), FOG_END / (FOG_END - FOG_START), 0, 0);

    float fx = -sinf(p->yaw), fz = -cosf(p->yaw);

    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            /* water: blended, no depth writes, visible from both sides */
            C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
            C3D_CullFace(GPU_CULL_NONE);
        }
        for (int cz = 0; cz < CHUNKS_Z; cz++)
            for (int cx = 0; cx < CHUNKS_X; cx++) {
                ChunkMesh* c = &s_chunks[cz][cx];
                if (!c->vbo) continue;
                int start = pass == 0 ? 0 : c->nidxOpaque;
                int count = pass == 0 ? c->nidxOpaque : c->nidx - c->nidxOpaque;
                if (count <= 0) continue;

                float ox = (cx + 0.5f) * CHUNK_SIZE - p->x, oz = (cz + 0.5f) * CHUNK_SIZE - p->z;
                float dist = sqrtf(ox * ox + oz * oz);
                if (dist > DRAW_RADIUS) continue;
                if (dist > CHUNK_SIZE * 1.5f && (ox * fx + oz * fz) / dist < -0.05f) continue;

                C3D_BufInfo* buf = C3D_GetBufInfo();
                BufInfo_Init(buf);
                BufInfo_Add(buf, c->vbo, sizeof(Vertex), 3, 0x210);
                C3D_DrawElements(GPU_TRIANGLES, count, C3D_UNSIGNED_SHORT, c->ibo + start);
            }
    }
    C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
    C3D_CullFace(GPU_CULL_BACK_CCW);
}

/* ------------------------------------------------------------------ */
/* HUD                                                                 */
/* ------------------------------------------------------------------ */

static const u8 kHotbar[9] = {B_DIRT, B_GRASS, B_STONE, B_COBBLE, B_PLANKS, B_LOG, B_LEAVES, B_SAND, B_BRICK};
#define SLOT_SIZE 32
#define SLOT_STEP 34
#define HOTBAR_X 7
#define HOTBAR_Y 118
#define SAVE_BTN_X 228
#define SAVE_BTN_Y 6
#define SAVE_BTN_W 86
#define SAVE_BTN_H 26

static C2D_TextBuf s_staticBuf, s_dynBuf;
static C2D_Text s_txtTitle, s_txtSave, s_txtHelp[3];

static void init_hud_text(void)
{
    s_staticBuf = C2D_TextBufNew(512);
    s_dynBuf = C2D_TextBufNew(256);
    C2D_TextParse(&s_txtTitle, s_staticBuf, "Cubeland");
    C2D_TextParse(&s_txtSave, s_staticBuf, "Save");
    C2D_TextParse(&s_txtHelp[0], s_staticBuf, "Circle Pad: move   C-Stick / ABXY: look");
    C2D_TextParse(&s_txtHelp[1], s_staticBuf, "L / ZL: break   R / ZR: place   Touch: pick");
    C2D_TextParse(&s_txtHelp[2], s_staticBuf, "Up: jump/swim   Down: fly down   SELECT: fly");
    C2D_TextOptimize(&s_txtTitle);
    C2D_TextOptimize(&s_txtSave);
    for (int i = 0; i < 3; i++) C2D_TextOptimize(&s_txtHelp[i]);
}

static void draw_text(const char* str, float x, float y, float scale, u32 color)
{
    C2D_Text t;
    C2D_TextParse(&t, s_dynBuf, str);
    C2D_TextOptimize(&t);
    C2D_DrawText(&t, C2D_WithColor, x, y, 0.5f, scale, scale, color);
}

static void draw_crosshair(void)
{
    u32 white = C2D_Color32(255, 255, 255, 220);
    u32 dark = C2D_Color32(0, 0, 0, 140);
    C2D_DrawRectSolid(193, 119, 0.5f, 14, 4, dark);
    C2D_DrawRectSolid(198, 114, 0.5f, 4, 14, dark);
    C2D_DrawRectSolid(194, 120, 0.6f, 12, 2, white);
    C2D_DrawRectSolid(199, 115, 0.6f, 2, 12, white);
}

static void draw_bottom(const Player* p, int selected, bool hasTarget, u8 targetBlock, const char* status,
                        float statusTimer)
{
    u32 textCol = C2D_Color32(240, 240, 240, 255);
    u32 dimCol = C2D_Color32(180, 190, 200, 255);
    char line[96];

    C2D_DrawText(&s_txtTitle, C2D_WithColor, 8, 4, 0.5f, 0.85f, 0.85f, C2D_Color32(255, 214, 90, 255));

    /* save button */
    C2D_DrawRectSolid(SAVE_BTN_X, SAVE_BTN_Y, 0.5f, SAVE_BTN_W, SAVE_BTN_H, C2D_Color32(70, 120, 70, 255));
    C2D_DrawRectSolid(SAVE_BTN_X + 2, SAVE_BTN_Y + 2, 0.5f, SAVE_BTN_W - 4, SAVE_BTN_H - 4,
                      C2D_Color32(90, 160, 90, 255));
    C2D_DrawText(&s_txtSave, C2D_WithColor, SAVE_BTN_X + 26, SAVE_BTN_Y + 4, 0.5f, 0.6f, 0.6f, textCol);

    snprintf(line, sizeof(line), "X %d  Y %d  Z %d   %s", (int)floorf(p->x), (int)floorf(p->y), (int)floorf(p->z),
             p->flying ? "Flying" : (p->inWater ? "Swimming" : "Walking"));
    draw_text(line, 8, 40, 0.55f, textCol);

    snprintf(line, sizeof(line), "Looking at: %s", hasTarget ? block_name(targetBlock) : "-");
    draw_text(line, 8, 62, 0.55f, dimCol);

    if (statusTimer > 0) draw_text(status, 8, 86, 0.55f, C2D_Color32(140, 230, 140, 255));

    /* hotbar */
    for (int i = 0; i < 9; i++) {
        float x = HOTBAR_X + i * SLOT_STEP, y = HOTBAR_Y;
        if (i == selected)
            C2D_DrawRectSolid(x - 3, y - 3, 0.5f, SLOT_SIZE + 6, SLOT_SIZE + 6, C2D_Color32(255, 214, 90, 255));
        C2D_DrawRectSolid(x, y, 0.5f, SLOT_SIZE, SLOT_SIZE, C2D_Color32(30, 30, 36, 255));
        C2D_Image img = {&s_atlas, &s_tileSub[block_tile(kHotbar[i], FACE_PZ)]};
        C2D_DrawImageAt(img, x + 2, y + 2, 0.5f, NULL, 1.75f, 1.75f);
    }
    snprintf(line, sizeof(line), "Block: %s   (D-Pad Left/Right)", block_name(kHotbar[selected]));
    draw_text(line, 8, HOTBAR_Y + SLOT_SIZE + 8, 0.55f, textCol);

    for (int i = 0; i < 3; i++)
        C2D_DrawText(&s_txtHelp[i], C2D_WithColor, 8, 186 + i * 16, 0.5f, 0.45f, 0.45f, dimCol);
    draw_text("START: save & quit", 8, 186 + 3 * 16, 0.45f, dimCol);
}

/* ------------------------------------------------------------------ */
/* Main                                                                */
/* ------------------------------------------------------------------ */

static bool save_game(const Player* p)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    SaveExtra e = {p->x, p->y, p->z, p->yaw, p->pitch, p->flying};
    return world_save(SAVE_PATH, &e);
}

static float axis(s16 v)
{
    float f = v / 156.0f;
    if (f > 1) f = 1;
    if (f < -1) f = -1;
    if (fabsf(f) < 0.15f) return 0;
    return f;
}

int main(void)
{
    gfxInitDefault();
    gfxSet3D(true);
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();

    C3D_RenderTarget* topL = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    C3D_RenderTarget* topR = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    C3D_RenderTargetSetOutput(topL, GFX_TOP, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);
    C3D_RenderTargetSetOutput(topR, GFX_TOP, GFX_RIGHT, DISPLAY_TRANSFER_FLAGS);
    C3D_RenderTarget* bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);

    init_shader();
    init_atlas();
    init_hud_text();
    mesh_builder_init(&s_builder);

    /* world */
    Player player;
    SaveExtra extra;
    char status[64] = "";
    float statusTimer = 0;
    if (world_load(SAVE_PATH, &extra)) {
        player_spawn(&player);
        player.x = extra.x; player.y = extra.y; player.z = extra.z;
        player.yaw = extra.yaw; player.pitch = extra.pitch; player.flying = extra.flying != 0;
        snprintf(status, sizeof(status), "World loaded.");
    } else {
        world_generate((u32)osGetTime());
        player_spawn(&player);
        snprintf(status, sizeof(status), "New world generated!");
    }
    statusTimer = 3.0f;

    for (int cz = 0; cz < CHUNKS_Z; cz++)
        for (int cx = 0; cx < CHUNKS_X; cx++) rebuild_chunk(cx, cz);

    int selected = 0;
    float breakTimer = 0, placeTimer = 0;
    u64 lastTime = osGetTime();

    while (aptMainLoop()) {
        u64 now = osGetTime();
        float dt = (now - lastTime) / 1000.0f;
        lastTime = now;
        if (dt > 0.05f) dt = 0.05f;
        if (dt <= 0) dt = 1.0f / 60.0f;

        hidScanInput();
        u32 kDown = hidKeysDown(), kHeld = hidKeysHeld();

        if (kDown & KEY_START) {
            save_game(&player);
            break;
        }

        /* ---- look ---- */
        circlePosition cpad, cstick;
        hidCircleRead(&cpad);
        hidCstickRead(&cstick);
        const float lookSpeed = 2.4f;
        float lookX = axis(cstick.dx), lookY = axis(cstick.dy);
        if (kHeld & KEY_A) lookX += 1;
        if (kHeld & KEY_Y) lookX -= 1;
        if (kHeld & KEY_X) lookY += 1;
        if (kHeld & KEY_B) lookY -= 1;
        player.yaw -= lookX * lookSpeed * dt;
        player.pitch += lookY * lookSpeed * 0.8f * dt;
        const float maxPitch = 1.55f;
        if (player.pitch > maxPitch) player.pitch = maxPitch;
        if (player.pitch < -maxPitch) player.pitch = -maxPitch;

        /* ---- move ---- */
        if (kDown & KEY_SELECT) {
            player.flying = !player.flying;
            player.vy = 0;
        }
        player_update(&player, axis(cpad.dy), axis(cpad.dx), (kHeld & KEY_DUP) != 0, (kHeld & KEY_DDOWN) != 0, dt);

        /* ---- hotbar ---- */
        if (kDown & KEY_DRIGHT) selected = (selected + 1) % 9;
        if (kDown & KEY_DLEFT) selected = (selected + 8) % 9;
        if (kDown & KEY_TOUCH) {
            touchPosition t;
            hidTouchRead(&t);
            if (t.py >= HOTBAR_Y - 4 && t.py < HOTBAR_Y + SLOT_SIZE + 4 && t.px >= HOTBAR_X) {
                int i = (t.px - HOTBAR_X) / SLOT_STEP;
                if (i >= 0 && i < 9) selected = i;
            }
            if (t.px >= SAVE_BTN_X && t.px < SAVE_BTN_X + SAVE_BTN_W && t.py >= SAVE_BTN_Y &&
                t.py < SAVE_BTN_Y + SAVE_BTN_H) {
                snprintf(status, sizeof(status), save_game(&player) ? "World saved." : "Save failed!");
                statusTimer = 2.5f;
            }
        }
        if (statusTimer > 0) statusTimer -= dt;

        /* ---- target block ---- */
        float dx, dy, dz;
        player_look_dir(&player, &dx, &dy, &dz);
        int hit[3], prev[3];
        bool hasTarget = world_raycast(player.x, player.y + PLAYER_EYE, player.z, dx, dy, dz, REACH, hit, prev);
        u8 targetBlock = hasTarget ? world_get(hit[0], hit[1], hit[2]) : B_AIR;

        /* ---- break ---- */
        bool breakHeld = (kHeld & (KEY_L | KEY_ZL)) != 0;
        bool breakNow = (kDown & (KEY_L | KEY_ZL)) != 0;
        if (breakHeld) breakTimer -= dt;
        if (breakNow) breakTimer = 0;
        if (breakHeld && breakTimer <= 0 && hasTarget && targetBlock != B_BEDROCK) {
            world_set(hit[0], hit[1], hit[2], B_AIR);
            mark_dirty(hit[0], hit[2]);
            breakTimer = 0.25f;
        }

        /* ---- place ---- */
        bool placeHeld = (kHeld & (KEY_R | KEY_ZR)) != 0;
        bool placeNow = (kDown & (KEY_R | KEY_ZR)) != 0;
        if (placeHeld) placeTimer -= dt;
        if (placeNow) placeTimer = 0;
        if (placeHeld && placeTimer <= 0 && hasTarget) {
            int px = prev[0], py = prev[1], pz = prev[2];
            u8 there = world_get(px, py, pz);
            bool inside = px >= 0 && pz >= 0 && px < WORLD_X && pz < WORLD_Z && py >= 0 && py < WORLD_Y;
            if (inside && (there == B_AIR || there == B_WATER) && !player_overlaps_block(&player, px, py, pz)) {
                world_set(px, py, pz, kHotbar[selected]);
                mark_dirty(px, pz);
            }
            placeTimer = 0.25f;
        }

        /* ---- render ---- */
        float slider = osGet3DSliderState();
        float iod = slider / 3.0f;

        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        s_frame++;
        gc_collect();
        rebuild_dirty(&player);

        C2D_TextBufClear(s_dynBuf);
        C3D_RenderTargetClear(topL, C3D_CLEAR_ALL, SKY_CLEAR, 0);
        C3D_RenderTargetClear(topR, C3D_CLEAR_ALL, SKY_CLEAR, 0);
        C2D_TargetClear(bottom, C2D_Color32(36, 44, 58, 255));

        for (int eye = 0; eye < (iod > 0.0f ? 2 : 1); eye++) {
            C3D_RenderTarget* target = eye == 0 ? topL : topR;
            C3D_FrameDrawOn(target);
            setup_3d_state();
            render_world(&player, eye == 0 ? -iod : iod);

            C2D_Prepare();
            C2D_SceneBegin(target);
            C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
            draw_crosshair();
            C2D_Flush();
        }

        C2D_Prepare();
        C2D_SceneBegin(bottom);
        draw_bottom(&player, selected, hasTarget, targetBlock, status, statusTimer);

        C3D_FrameEnd(0);
    }

    C3D_FrameSync();
    free_all_chunks();
    mesh_builder_free(&s_builder);
    C2D_TextBufDelete(s_dynBuf);
    C2D_TextBufDelete(s_staticBuf);
    C3D_TexDelete(&s_atlas);
    shaderProgramFree(&s_program);
    DVLB_Free(s_vshaderDvlb);
    C3D_RenderTargetDelete(topL);
    C3D_RenderTargetDelete(topR);
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return 0;
}
