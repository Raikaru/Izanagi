package org.p4pc.game;

/**
 * Issue 56 (Xiaomi Poco F5, Android 15): the phone lists a non-virtual input device that says "gamepad", the old rule hid the touch pad for it, and the player had no
 * controls. The pad is shown unless a real controller is in use; the setting (auto, on, off) is read from and written to p4pc.ini's [input] touch_pad.
 */
final class PadPolicyTest {
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private static final int PAD = PadPolicy.SOURCE_GAMEPAD | PadPolicy.SOURCE_JOYSTICK | PadPolicy.SOURCE_KEYBOARD;

    public static void main(String[] args) {
        // a real controller: gamepad + joystick sources, a face button, a stick
        check(PadPolicy.isController("Xbox Wireless Controller", PAD, false, true, true), "a real controller counts");
        check(PadPolicy.isController("Wireless Controller", PadPolicy.SOURCE_GAMEPAD, false, true, true), "a DualShock counts");
        // what phones list that is not one
        check(!PadPolicy.isController("uinput-fpc", PadPolicy.SOURCE_GAMEPAD, false, false, false), "a fingerprint reader is not a controller");
        check(!PadPolicy.isController("uinput-goodix", PadPolicy.SOURCE_GAMEPAD, false, true, true), "a name that is a fingerprint reader is not, whatever it claims");
        check(!PadPolicy.isController("xiaomi-touch", PAD, false, true, true), "the touch driver is not");
        check(!PadPolicy.isController("mi_ir", PadPolicy.SOURCE_GAMEPAD, false, true, true), "an IR blaster is not");
        check(!PadPolicy.isController("gyro-sensor", PAD, false, true, true), "a gyro is not");
        check(!PadPolicy.isController("Virtual Gamepad", PAD, true, true, true), "a virtual device is not");
        check(!PadPolicy.isController("Some device", PadPolicy.SOURCE_GAMEPAD, false, false, true), "no face button: not a controller");
        check(!PadPolicy.isController("Some device", PadPolicy.SOURCE_GAMEPAD, false, true, false), "no stick or d-pad: not a controller");
        check(!PadPolicy.isController("Keyboard", PadPolicy.SOURCE_KEYBOARD, false, true, true), "a keyboard is not");
        check(PadPolicy.isController("8BitDo Pro 2", PadPolicy.SOURCE_JOYSTICK, false, true, true), "joystick-only sources count");

        // visibility: shown unless a real controller is in use (auto), always (on), never (off)
        check(PadPolicy.visible(PadPolicy.AUTO, false), "auto: no controller in use shows the pad (first run, and every Xiaomi-type phone)");
        check(!PadPolicy.visible(PadPolicy.AUTO, true), "auto: a controller in use hides it");
        check(PadPolicy.visible(PadPolicy.ON, true), "on: always");
        check(!PadPolicy.visible(PadPolicy.OFF, false), "off: never");

        // the setting in the file
        check(PadPolicy.modeFromIni("") == PadPolicy.AUTO, "no file: auto");
        check(PadPolicy.modeFromIni(null) == PadPolicy.AUTO, "null: auto");
        check(PadPolicy.modeFromIni("[input]\ndeadzone = 0\n") == PadPolicy.AUTO, "no line: auto");
        check(PadPolicy.modeFromIni("[input]\ntouch_pad = on\n") == PadPolicy.ON, "on");
        check(PadPolicy.modeFromIni("[Input]\r\nTouch_Pad = OFF ; hidden\r\n") == PadPolicy.OFF, "case, CRLF and an inline comment");
        check(PadPolicy.modeFromIni("[input]\ntouch_pad = 1\n") == PadPolicy.ON && PadPolicy.modeFromIni("[input]\ntouch_pad = 0\n") == PadPolicy.OFF, "0 and 1");
        check(PadPolicy.modeFromIni("[input]\ntouch_pad = banana\n") == PadPolicy.AUTO, "an unknown word: auto");
        check(PadPolicy.modeFromIni("[video]\ntouch_pad = off\n") == PadPolicy.AUTO, "outside [input] it is not the setting");
        check(PadPolicy.modeFromIni("[input]\n# touch_pad = off\n; touch_pad = off\n") == PadPolicy.AUTO, "a comment is not the setting");

        // writing it: the line is replaced in place, or added to [input], or [input] is added; nothing else changes
        final String ini = "# header\n[video]\nwidth = 1280\n\n[input]\n# a comment\ndeadzone = 0\naxis_scale = 1.33\n\n[mods]\nenabled =\n";
        final String on = PadPolicy.withMode(ini, PadPolicy.ON);
        check(on.equals("# header\n[video]\nwidth = 1280\n\n[input]\n# a comment\ndeadzone = 0\naxis_scale = 1.33\ntouch_pad = on\n\n[mods]\nenabled =\n"), "added at the end of [input]: " + on);
        check(PadPolicy.modeFromIni(on) == PadPolicy.ON, "reads back");
        final String off = PadPolicy.withMode(on, PadPolicy.OFF);
        check(off.equals(on.replace("touch_pad = on", "touch_pad = off")), "replaced in place: " + off);
        check(PadPolicy.withMode(off, PadPolicy.AUTO).equals(on.replace("touch_pad = on", "touch_pad = auto")), "auto is written as a word");
        final String noInput = "[video]\nwidth = 1280\n";
        check(PadPolicy.withMode(noInput, PadPolicy.OFF).equals("[video]\nwidth = 1280\n\n[input]\ntouch_pad = off\n"), "a missing section is added");
        check(PadPolicy.withMode("", PadPolicy.ON).equals("\n[input]\ntouch_pad = on\n"), "an empty file");
        final String last = "[video]\nwidth = 1\n[input]\ndeadzone = 0";
        check(PadPolicy.modeFromIni(PadPolicy.withMode(last, PadPolicy.OFF)) == PadPolicy.OFF, "[input] as the last section without a final newline");
        final String crlf = "[input]\r\ndeadzone = 0\r\n[mods]\r\n";
        check(PadPolicy.withMode(crlf, PadPolicy.ON).equals("[input]\r\ndeadzone = 0\r\ntouch_pad = on\r\n[mods]\r\n"), "CRLF kept");
        check(PadPolicy.withMode("[mods]\ntouch_pad = off\n[input]\ndeadzone = 0\n", PadPolicy.ON).contains("[mods]\ntouch_pad = off\n"), "another section's touch_pad is left alone");

        // the cycle: auto -> on -> off -> auto
        check(PadPolicy.next(PadPolicy.AUTO) == PadPolicy.ON && PadPolicy.next(PadPolicy.ON) == PadPolicy.OFF && PadPolicy.next(PadPolicy.OFF) == PadPolicy.AUTO, "cycle");
        System.out.println("PadPolicyTest ok");
    }
}
