#ifndef CUBELAND_PLAYER_H
#define CUBELAND_PLAYER_H

#include <stdbool.h>

#define PLAYER_HALF_WIDTH 0.3f
#define PLAYER_HEIGHT 1.8f
#define PLAYER_EYE 1.62f

typedef struct {
    float x, y, z;      /* feet position */
    float vx, vy, vz;
    float yaw, pitch;   /* radians; yaw 0 looks toward -Z, positive yaw turns left */
    bool onGround;
    bool flying;
    bool inWater;
} Player;

void player_spawn(Player* p);
/* forward/strafe in [-1, 1] */
void player_update(Player* p, float forward, float strafe, bool jump, bool descend, float dt);
void player_look_dir(const Player* p, float* dx, float* dy, float* dz);
bool player_overlaps_block(const Player* p, int bx, int by, int bz);

#endif
