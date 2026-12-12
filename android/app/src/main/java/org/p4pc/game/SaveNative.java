package org.p4pc.game;

import android.util.Log;

/**
 * The game's own save importer for the launcher (issue 48): src/platform/android/android_main.c exports nativeImport, which calls p4save_import, the code
 * behind `p4pc --import-save` and the in-game Import save row. libmain.so is loaded the way ModInstaller loads it for the mod parser (same process,
 * no game started); the importer needs no game state, only the card folder.
 */
final class SaveNative implements SaveImporter.Native {
    private static final String TAG = "p4pc";
    private static boolean ready;

    static {
        try {
            System.loadLibrary("main");
            ready = true;
        } catch (UnsatisfiedLinkError e) {
            Log.e(TAG, "the game library is not available for save import", e);
        }
    }

    /** "OK\tmessage" or "ERR\tmessage" (printable ASCII: save_import.c's message, sanitised on the native side). */
    private static native String nativeImport(String source, String mc0);

    @Override
    public String importSave(String source, String mc0) {
        if (!ready) return "ERR\tthe game library could not be loaded";
        return nativeImport(source, mc0);
    }
}
