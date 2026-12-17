/* evtNodeCameraMove (retail 0x00288af0, event node kind 0x21, the event's camera track): the decomp body, plus a report of the event's clock (its id and the frame the track node runs at, every
 * game tick while the event has its camera node). The renderer names the shot that starts when the enabled scene camera changes by it (src/render/p4gl_camera.c p4gl_scene_camera; docs/platform/video_presentation.md,
 * "Event shots"). Nothing the game reads or writes changes. */
extern void p4gl_event_clock(u32 major, u32 minor, u32 sub, s32 frame);

s32 evtNodeCameraMove(s32 action, s32 frame, u8 *event, u8 *resourceBytes, u8 *commandBytes)
{
    SVec3 position;
    SVec3 angles;
    SVec3 fromPosition;
    SVec3 toPosition;
    f32 fromYaw;
    f32 toYaw;
    f32 difference;
    u8 *camera;
    EvtCameraResource *resource = (EvtCameraResource *)resourceBytes;
    EvtCameraCommand *command = (EvtCameraCommand *)commandBytes;

    /* Port: the event's own clock, for the wide picture's shot ids (p4gl_event_clock, src/render/p4gl_camera.c). */
    p4gl_event_clock((u32)((EvtEventWork *)event)->eventId[0], (u32)((EvtEventWork *)event)->eventId[1], (u32)((EvtEventWork *)event)->eventId[2], frame);
    switch (action) {
    case 0:
        if (D_008821E0[0] != 1) {
            return 0;
        }
        if (frame == ((EvtEventWork *)event)->startFrame) {
            MT_Scene_ClearResState(0x1E58);
            MT_Scene_SetResPlacement(resource->id, (u8 *)&resource->position,
                         (u8 *)&resource->angles);
            MT_Scene_ResetResMotion(resource->id);
            camera = MT_Scene_GetRes(0x1E58);
            if (camera != NULL) {
                ((ResrcRecord *)camera)->fieldOfView = ((EvtEventWork *)event)->fov;
            }
        }
        return 1;
    case 1:
        return 1;
    case 2:
        if (command->frame == frame) {
            if (MT_Scene_GetRes(resource->id) == NULL) {
                return 1;
            }
            resource->longArc = command->longArc;
            switch (command->motion) {
            case 0:
                MT_Scene_ClearResState(0x1E58);
                position.x = command->values.direct.position.x;
                position.y = command->values.direct.position.y;
                position.z = command->values.direct.position.z;
                angles.x = command->values.direct.pitch;
                angles.y = command->values.direct.yaw;
                angles.z = command->values.direct.roll;
                {
                    u32 duration = command->duration;
                    MT_Scene_BeginResTimedMove(resource->id, &position, duration, command->easing);
                }
                {
                    u32 duration = command->duration;
                    u8 easing = (u8)command->easing;
                    MT_Scene_BeginResRotation(resource->id, &angles, duration, easing);
                }
                {
                    s32 duration = command->duration;
                    MT_Scene_BeginResFovChange(resource->id, command->fieldOfView, duration);
                }
                func_00440b68((char *)D_0063C540, command->duration);
                break;
            case 1:
                MT_Scene_ClearResState(0x1E58);
                {
                    f32 fromX = (f32)command->values.curve.fromX;
                    f32 scale = 16.0f;
                    fromPosition.x = fromX / scale;
                    fromPosition.y = (f32)command->values.curve.fromY / scale;
                    fromPosition.z = (f32)command->values.curve.fromZ / scale;
                    fromYaw = (f32)command->values.curve.fromYaw / scale;
                    toPosition.x = (f32)command->values.curve.toX / scale;
                    toPosition.y = (f32)command->values.curve.toY / scale;
                    toPosition.z = (f32)command->values.curve.toZ / scale;
                    toYaw = (f32)command->values.curve.toYaw / scale;
                }
                if ((s8)command->longArc != 0) {
                    difference = toYaw - fromYaw;
                    if (difference <= 180.0f && !(difference < 0.0f)) {
                        fromYaw += 360.0f;
                    } else if (!(difference < -180.0f) && difference <= 0.0f) {
                        fromYaw -= 360.0f;
                    }
                } else {
                    difference = toYaw - fromYaw;
                    if (!(difference <= 180.0f)) {
                        toYaw -= 360.0f;
                    } else if (difference < -180.0f) {
                        toYaw += 360.0f;
                    }
                }
                {
                    f32 fromPitch = (f32)command->values.curve.fromPitch;
                    f32 toPitch = (f32)command->values.curve.toPitch;
                    f32 fromDistance = (f32)command->values.curve.fromDistance;
                    f32 toDistance = (f32)command->values.curve.toDistance;
                    s32 duration = command->duration;
                    MT_Scene_SetResCurveParamsById(resource->id, (u8 *)&fromPosition, (u8 *)&toPosition,
                        fromYaw, toYaw, fromPitch, toPitch, fromDistance, toDistance,
                        duration, command->easing);
                }
                MT_Scene_BeginResFovChange(resource->id, command->fieldOfView, 0);
                break;
            }
            return 1;
        }
    default:
        return 1;
    }
}
