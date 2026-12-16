#include <racing/actors.h>
#include <code_800029B0.h>
#include <libultra/gbi.h>

/**
 * @brief Render the banana actor
 *
 * @param camera
 * @param arg1
 * @param banana
 */
void render_actor_banana(Camera* camera, UNUSED Mat4 arg1, struct BananaActor* banana) {
    UNUSED s32 pad[2];
    s32 maxObjectsReached;
    Vec3s sp7C;
    Mat4 sp3C;

    // No culling on PC: bananas are always drawn while they are on the track
    // (vertical bounds below are kept: a banana that fell off the track is gone).
    if ((banana->pos[1] > gTrackMaxY + 800.0f)) {
        actor_not_rendered(camera, (struct Actor*) banana);
        return;
    }
    if (banana->pos[1] < (gTrackMinY - 800.0f)) {
        actor_not_rendered(camera, (struct Actor*) banana);
        return;
    }

    actor_rendered(camera, (struct Actor*) banana);

    if (banana->state == 5) {
        mtxf_pos_rotation_xyz(sp3C, banana->pos, banana->rot);
    } else {
        sp7C[0] = 0;
        sp7C[1] = 0;
        sp7C[2] = 0;
        mtxf_pos_rotation_xyz(sp3C, banana->pos, sp7C);
    }

    maxObjectsReached = render_set_position(sp3C, 0) == 0;
    if (maxObjectsReached) {
        return;
    }

    if (banana->state != 5) {
        gSPDisplayList(gDisplayListHead++, &common_model_banana);
    } else {
        gSPDisplayList(gDisplayListHead++, &common_model_flat_banana);
    }
}
