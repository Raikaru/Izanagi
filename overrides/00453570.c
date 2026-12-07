/* 00453570: the rumble state at its retail words. The decomp keeps it in file-local statics (sRumble*, retail 0x00764b0c..0x00764b24) and zeroes the
 * pad's actuators in its own gWorkPads, while the rumble tick (sdkPadRepeatButtonDispatch's neighbour 0x00453310) reads and writes the same state as the
 * externs iGpffffba1c..ba34 and the pad records at 0x008c02e0. On retail one object serves both; on the host the statics are a second copy, so stopping
 * the rumble never reached the state the tick runs on. This writes the retail words as well. */
extern s16 iGpffffba1c;
extern u16 iGpffffba20;
extern s16 iGpffffba24;
extern s16 iGpffffba28;
extern s16 iGpffffba2c;
extern s16 iGpffffba30;
extern s16 iGpffffba34;
extern u8 D_008C02E0[];
void H_Pad_StopRumble(void)
{
    sRumbleDuration = 0;
    sRumbleCadence = 0;
    sRumbleOnFrames = 0;
    sRumbleOffFrames = 0;
    sRumbleIntensity.h = 0;
    sRumbleState = HPAD_STATE_WAITING_FOR_MODE;
    sRumblePhase = 0;
    gWorkPads[HPAD_PORT_1].actuator0 = 0;
    gWorkPads[HPAD_PORT_1].actuator1 = 0;
    iGpffffba34 = 0;
    iGpffffba30 = 0;
    iGpffffba2c = 0;
    iGpffffba28 = 0;
    iGpffffba20 = 0;
    iGpffffba1c = HPAD_STATE_WAITING_FOR_MODE;
    iGpffffba24 = 0;
    *(u16 *)(D_008C02E0 + 0x2c) = 0;
    *(u16 *)(D_008C02E0 + 0x2e) = 0;
}
