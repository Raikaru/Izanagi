/* MT_SceneManager_TaskUpdate (retail 0x0026db60): the decomp body (every resource list is updated, then the enabled scene camera), plus the port's mark that a scene-manager update begins
 * (p4gl_scene_camera_tick): a scene camera that the update does not reach is not an event camera any more (docs/platform/video_presentation.md, "Event shots"). */
extern void p4gl_scene_camera_tick(void);

s32 MT_SceneManager_TaskUpdate(u8 *unusedTask)
{
    s32 resourceType;
    u8 *resource;
    u8 *camera;

    p4gl_scene_camera_tick();
    /* A camera pass needs the current display pose, but scripts and movement advance at 30 Hz (#57). */
    if (p4_dt_ticks != 0) {
        MT_Scene_UpdateShake();
    } else {
        MT_Scene_SubBegin();
    }
    for (resourceType = 1; resourceType < 0x16; resourceType++) {
        for (resource = MT_Scene_GetResListHead(resourceType); resource != NULL; resource = *(u8 **)&((ResrcHeader *)resource)->next) {
            if (p4_dt_ticks != 0) {
                MT_Scene_UpdateResource(resource);
            } else {
                MT_Scene_SubEval(resource, p4_dt_phase);
            }
        }
    }
    for (camera = MT_Scene_GetResListHead(7); camera != NULL; camera = *(u8 **)&((ResrcHeader *)camera)->next) {
        if (((ResrcRecord *)camera)->cameraRes[0] == 1) {
            MT_Scene_UpdateCameraResource(camera);
            break;
        }
    }
    if (p4_dt_ticks == 0) {
        MT_Scene_SubEnd();
    }
    return 0;
}
