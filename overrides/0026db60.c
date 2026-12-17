/* MT_SceneManager_TaskUpdate (retail 0x0026db60): the decomp body (every resource list is updated, then the enabled scene camera), plus the port's mark that a scene-manager update begins
 * (p4gl_scene_camera_tick): a scene camera that the update does not reach is not an event camera any more (docs/platform/video_presentation.md, "Event shots"). */
extern void p4gl_scene_camera_tick(void);

s32 MT_SceneManager_TaskUpdate(u8 *unusedTask)
{
    s32 resourceType;
    u8 *resource;
    u8 *camera;

    p4gl_scene_camera_tick();
    MT_Scene_UpdateShake();
    for (resourceType = 1; resourceType < 0x16; resourceType++) {
        for (resource = MT_Scene_GetResListHead(resourceType); resource != NULL; resource = *(u8 **)&((ResrcHeader *)resource)->next) {
            MT_Scene_UpdateResource(resource);
        }
    }
    for (camera = MT_Scene_GetResListHead(7); camera != NULL; camera = *(u8 **)&((ResrcHeader *)camera)->next) {
        if (((ResrcRecord *)camera)->cameraRes[0] == 1) {
            MT_Scene_UpdateCameraResource(camera);
            break;
        }
    }
    return 0;
}
