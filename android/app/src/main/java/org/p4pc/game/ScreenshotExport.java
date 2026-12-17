package org.p4pc.game;

import android.content.Context;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/**
 * The screenshots the game writes (F8, or the player's bound gamepad combo) live in the app's private screenshots folder beside
 * p4pc.ini (docs/platform/diagnostics.md). This class finds that folder and writes its PNGs as one zip through the
 * system's save dialog (like Export logs), so a player can share a shot without a storage permission.
 */
final class ScreenshotExport {
    private static final String[] SKIP = {"saves", "cards", "mods", "bundled-mods", "crash-reports"};
    private static final long MAX_BYTES = 64L << 20;

    private ScreenshotExport() {}

    static String suggestedName(Date when) {
        return "p4pc-screenshots-" + new SimpleDateFormat("yyyyMMdd-HHmm", Locale.US).format(when) + ".zip";
    }

    /** The screenshots folder: "screenshots" under the app's files folder, or beside p4pc.ini one level or two down. */
    static File folder(File dir, int depth) {
        if (dir == null || !dir.isDirectory()) return null;
        final File direct = new File(dir, "screenshots");
        if (direct.isDirectory()) return direct;
        final File[] children = depth < 3 ? dir.listFiles() : null;
        if (children == null) return null;
        Arrays.sort(children);
        for (File child : children) {
            if (!child.isDirectory()) continue;
            boolean skip = false;
            for (String s : SKIP) if (s.equals(child.getName())) skip = true;
            if (!skip) {
                final File found = folder(child, depth + 1);
                if (found != null) return found;
            }
        }
        return null;
    }

    /** The PNG files of the folder, in name order. */
    static List<File> list(File screenshots) {
        final List<File> files = new ArrayList<>();
        final File[] all = screenshots != null ? screenshots.listFiles() : null;
        if (all == null) return files;
        Arrays.sort(all);
        for (File f : all) {
            if (f.isFile() && f.getName().toLowerCase(Locale.US).endsWith(".png") && f.getName().indexOf('/') < 0 && f.getName().indexOf('\\') < 0)
                files.add(f);
        }
        return files;
    }

    static boolean has(Context context) {
        return !list(folder(context.getFilesDir(), 0)).isEmpty();
    }

    /** Writes every screenshot into the zip to `out` (not closed) and returns the entry names in order. */
    static List<String> write(File screenshots, OutputStream out) throws IOException {
        final List<String> names = new ArrayList<>();
        final List<File> files = list(screenshots);
        final ZipOutputStream zip = new ZipOutputStream(out);
        final byte[] buffer = new byte[64 * 1024];
        long total = 0;
        for (File f : files) {
            if (total + f.length() > MAX_BYTES) throw new IOException("the screenshots are too large for one zip");
            total += f.length();
            final ZipEntry entry = new ZipEntry("screenshots/" + f.getName());
            entry.setTime(f.lastModified());
            zip.putNextEntry(entry);
            try (InputStream in = new FileInputStream(f)) {
                int n;
                while ((n = in.read(buffer)) > 0) zip.write(buffer, 0, n);
            }
            zip.closeEntry();
            names.add(entry.getName());
        }
        zip.finish();
        zip.flush();
        return names;
    }
}
