#include <racing/actors.h>
#include <main.h>
#include <defines.h>
#include <assets/models/tracks/toads_turnpike/toads_turnpike_offsets.h>

/**
 * @brief Renders the car actor.
 * Actor used in Toad's Turnpike.
 * His update are made in vehicle.
 *
 * @param camera
 * @param arg1
 */
void render_actor_car(Camera* camera, struct Actor* arg1) {
    UNUSED s32 pad[6];
    Mat4 spC8;
    UNUSED s32 pad2[32];
    (void) camera;

    // No culling and no LOD switching on PC: always draw the highest-detail model.
    gSPTexture(gDisplayListHead++, 0xFFFF, 0xFFFF, 0, G_TX_RENDERTILE, G_ON);
    gSPClearGeometryMode(gDisplayListHead++, G_LIGHTING);

    mtxf_pos_rotation_xyz(spC8, arg1->pos, arg1->rot);
    mtxf_scale(spC8, 0.1f);
    if (render_set_position(spC8, 0) != 0) {
        gSPDisplayList(gDisplayListHead++, gActiveScreenMode == SCREEN_MODE_1P ? toads_turnpike_dl_9
                                                                                : toads_turnpike_dl_10);
    }
}
