/* 001228a0: the fade colour bytes at their retail words. The decomp keeps them in three file-local statics (sFadeRed/Green/Blue, retail
 * 0x007642c8/c4/c0), but the fade's draw (fadeUpdateCallback 0x001221a0) and fadeBeginTransition read and clear them as the externs
 * iGpffffb1d8/b1d4/b1d0, the same retail words. On retail one object serves both; on the host the statics were a second copy that the draw never
 * read, so every custom colour (the white of the Velvet Room door, the battle flashes, the event fades) drew black. */
extern u8 iGpffffb1d8;
extern u8 iGpffffb1d4;
extern u8 iGpffffb1d0;
void H_Fade_SetCustomColor(u8 r, u8 g, u8 b)
{
    sFadeRed = r;
    sFadeGreen = g;
    sFadeBlue = b;
    iGpffffb1d8 = r;
    iGpffffb1d4 = g;
    iGpffffb1d0 = b;
}
