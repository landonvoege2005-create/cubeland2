#include "player.h"
#include "world.h"

#include <math.h>

#define GRAVITY 26.0f
#define JUMP_SPEED 8.2f
#define WALK_SPEED 4.5f
#define FLY_SPEED 10.0f
#define SWIM_SPEED 2.6f
#define EPS 0.001f

void player_spawn(Player* p)
{
    int cx = WORLD_X / 2, cz = WORLD_Z / 2;
    /* look for dry land near the centre */
    for (int r = 0; r < WORLD_X / 2; r++) {
        int h = world_surface_height(cx + r, cz);
        if (h >= SEA_LEVEL) { cx += r; break; }
    }
    p->x = cx + 0.5f;
    p->z = cz + 0.5f;
    p->y = (float)(world_surface_height(cx, cz) + 1);
    if (p->y < SEA_LEVEL + 1) p->y = SEA_LEVEL + 1;
    p->vx = p->vy = p->vz = 0;
    p->yaw = 0;
    p->pitch = 0;
    p->onGround = false;
    p->flying = false;
    p->inWater = false;
}

void player_look_dir(const Player* p, float* dx, float* dy, float* dz)
{
    float cp = cosf(p->pitch);
    *dx = -sinf(p->yaw) * cp;
    *dy = sinf(p->pitch);
    *dz = -cosf(p->yaw) * cp;
}

static bool box_collides(float minx, float miny, float minz, float maxx, float maxy, float maxz)
{
    int x0 = (int)floorf(minx), x1 = (int)floorf(maxx);
    int y0 = (int)floorf(miny), y1 = (int)floorf(maxy);
    int z0 = (int)floorf(minz), z1 = (int)floorf(maxz);
    for (int y = y0; y <= y1; y++)
        for (int z = z0; z <= z1; z++)
            for (int x = x0; x <= x1; x++)
                if (block_is_solid(world_get(x, y, z))) return true;
    return false;
}

static bool player_collides(float x, float y, float z)
{
    return box_collides(x - PLAYER_HALF_WIDTH, y, z - PLAYER_HALF_WIDTH,
                        x + PLAYER_HALF_WIDTH, y + PLAYER_HEIGHT, z + PLAYER_HALF_WIDTH);
}

bool player_overlaps_block(const Player* p, int bx, int by, int bz)
{
    return p->x + PLAYER_HALF_WIDTH > bx && p->x - PLAYER_HALF_WIDTH < bx + 1 &&
           p->y + PLAYER_HEIGHT > by && p->y < by + 1 &&
           p->z + PLAYER_HALF_WIDTH > bz && p->z - PLAYER_HALF_WIDTH < bz + 1;
}

static void move_axis(Player* p, int axis, float d)
{
    if (d == 0) return;
    float nx = p->x, ny = p->y, nz = p->z;
    if (axis == 0) nx += d; else if (axis == 1) ny += d; else nz += d;

    if (!player_collides(nx, ny, nz)) {
        p->x = nx; p->y = ny; p->z = nz;
        return;
    }

    /* Snap flush against the block we ran into */
    float sx = p->x, sy = p->y, sz = p->z;
    if (axis == 0) {
        sx = d > 0 ? floorf(nx + PLAYER_HALF_WIDTH) - PLAYER_HALF_WIDTH - EPS
                   : floorf(nx - PLAYER_HALF_WIDTH) + 1.0f + PLAYER_HALF_WIDTH + EPS;
        p->vx = 0;
    } else if (axis == 1) {
        if (d < 0) { sy = floorf(ny) + 1.0f; p->onGround = true; }
        else sy = floorf(ny + PLAYER_HEIGHT) - PLAYER_HEIGHT - EPS;
        p->vy = 0;
    } else {
        sz = d > 0 ? floorf(nz + PLAYER_HALF_WIDTH) - PLAYER_HALF_WIDTH - EPS
                   : floorf(nz - PLAYER_HALF_WIDTH) + 1.0f + PLAYER_HALF_WIDTH + EPS;
        p->vz = 0;
    }
    if (!player_collides(sx, sy, sz)) { p->x = sx; p->y = sy; p->z = sz; }
}

void player_update(Player* p, float forward, float strafe, bool jump, bool descend, float dt)
{
    float s = sinf(p->yaw), c = cosf(p->yaw);

    p->inWater = world_get((int)floorf(p->x), (int)floorf(p->y + 0.4f), (int)floorf(p->z)) == B_WATER;

    float speed = p->flying ? FLY_SPEED : (p->inWater ? SWIM_SPEED : WALK_SPEED);
    p->vx = (-s * forward + c * strafe) * speed;
    p->vz = (-c * forward - s * strafe) * speed;

    if (p->flying) {
        p->vy = (jump ? FLY_SPEED : 0.0f) - (descend ? FLY_SPEED : 0.0f);
    } else if (p->inWater) {
        p->vy -= GRAVITY * 0.25f * dt;
        if (p->vy < -2.5f) p->vy = -2.5f;
        if (jump) p->vy = 3.2f;
    } else {
        p->vy -= GRAVITY * dt;
        if (jump && p->onGround) p->vy = JUMP_SPEED;
        if (p->vy < -40.0f) p->vy = -40.0f;
    }

    float maxd = fmaxf(fabsf(p->vx), fmaxf(fabsf(p->vy), fabsf(p->vz))) * dt;
    int steps = (int)ceilf(maxd / 0.4f);
    if (steps < 1) steps = 1;

    p->onGround = false;
    for (int i = 0; i < steps; i++) {
        move_axis(p, 0, p->vx * dt / steps);
        move_axis(p, 2, p->vz * dt / steps);
        move_axis(p, 1, p->vy * dt / steps);
    }

    const float m = PLAYER_HALF_WIDTH + 0.01f;
    if (p->x < m) p->x = m;
    if (p->z < m) p->z = m;
    if (p->x > WORLD_X - m) p->x = WORLD_X - m;
    if (p->z > WORLD_Z - m) p->z = WORLD_Z - m;
    if (p->y > WORLD_Y + 16) p->y = WORLD_Y + 16;
}
