/* MT_Scene_SetResPlacement (retail 0x00146e60): the decomp body, plus a report that a camera resource (type 7) is placed: the placement of the enabled camera is a cut that no motion parameter shows
 * (p4gl_camera_placed, src/render/p4gl_camera.c; docs/platform/video_presentation.md, "Event shots"). */
extern void p4gl_camera_placed(u32 resourceId);

void MT_Scene_SetResPlacement(u16 resourceId, u8 *position, u8 *angles)
{
    u8 *resource;

    if (((MtScene *)PTR_DAT_00762ea0)->resManager == 0)
    {
        resource = 0;
    }
    else
    {
        resource = resrcMngFindResById(((MtScene *)PTR_DAT_00762ea0)->resManager, resourceId);
    }

    if (resource != 0)
    {
        /* Port: a camera's placement is a cut (p4gl_camera_placed, src/render/p4gl_camera.c). */
        if ((((u16)resourceId & 0xFFC00) >> 10) == 7) {
            p4gl_camera_placed(resourceId);
        }
        (MT_Scene_ApplyResTransform)(resource, position, angles, 0);
    }
}
