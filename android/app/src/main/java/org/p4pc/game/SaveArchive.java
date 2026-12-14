package org.p4pc.game;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Date;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.regex.Pattern;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

/**
 * The files side of "Export saves" and "Import save" (issue 48), with no Android classes so a host JDK tests it (tests/SaveCardsTest.java):
 *
 *   export   the save folders of one card as a zip: BASLUS-21782SaveN/<every file of the folder>. That is the layout of a PCSX2 folder card and of what
 *            the game's own importer reads (`p4pc --import-save`), so an export imports again on another phone, or on a PC after unzipping.
 *   unzip    a picked zip into a staging folder, refusing names that point outside it and archives that are too many files or too large for saves
 *            (a save is 171 KB, the card's 16 slots about 3.4 MB).
 *   sources  what to hand the game's importer from a staged folder: a folder holding save folders is one card-style source (the importer reserves each
 *            save's own slot first), loose files are one source each.
 */
final class SaveArchive {
    /** Most files and bytes one import may unpack to (a PCSX2 8 MiB card image is one file; the importer itself refuses more than 8 MiB of save). */
    static final int MAX_FILES = 512;
    static final long MAX_BYTES = 72L << 20; // a 64 MiB PCSX2 card file with its ECC bytes is 66 MiB
    private static final Pattern SLOT = Pattern.compile("BASLUS-21782Save([0-9]|1[0-5])");

    private SaveArchive() {}

    static boolean isSlotFolder(String name) {
        return SLOT.matcher(name).matches();
    }

    // ---- export ----

    /** "Izanagi-Memory card 2-20261211.zip" with only letters, digits, spaces, dots and dashes of the card's name. */
    static String exportName(String cardName, Date when) {
        final StringBuilder name = new StringBuilder();
        for (int i = 0; i < cardName.length(); i++) {
            final char c = cardName.charAt(i);
            name.append(Character.isLetterOrDigit(c) && c < 128 || c == ' ' || c == '-' || c == '.' ? c : '_');
        }
        return "Izanagi-" + name.toString().trim() + "-" + new SimpleDateFormat("yyyyMMdd", Locale.US).format(when) + ".zip";
    }

    /**
     * Writes the zip of the listed save folders of `mc0` to `out` (not closed). Links are never followed and the card's own bookkeeping
     * (transaction journals, locks) is never written: only files inside the save folders. Returns the number of files.
     */
    static int export(File mc0, List<String> slots, OutputStream out) throws IOException {
        int files = 0;
        final byte[] buffer = new byte[64 * 1024];
        final ZipOutputStream zip = new ZipOutputStream(out);
        for (String slot : slots) {
            if (!isSlotFolder(slot)) throw new IOException("not a save folder: " + slot);
            final File dir = new File(mc0, slot);
            final File[] children = dir.isDirectory() && !ModArchive.isLink(dir) ? dir.listFiles() : null;
            if (children == null) continue;
            Arrays.sort(children);
            for (File f : children) {
                if (!f.isFile() || ModArchive.isLink(f)) continue;
                final ZipEntry entry = new ZipEntry(slot + "/" + f.getName());
                entry.setTime(f.lastModified());
                zip.putNextEntry(entry);
                try (InputStream in = new FileInputStream(f)) {
                    int n;
                    while ((n = in.read(buffer)) > 0) zip.write(buffer, 0, n);
                }
                zip.closeEntry();
                files++;
            }
        }
        zip.finish();
        zip.flush();
        return files;
    }

    // ---- import ----

    /** True for a file that starts like a zip ("PK\3\4"). */
    static boolean isZip(File file) {
        try (InputStream in = new FileInputStream(file)) {
            final byte[] head = new byte[4];
            return in.read(head) == 4 && head[0] == 'P' && head[1] == 'K' && head[2] == 3 && head[3] == 4;
        } catch (IOException e) {
            return false;
        }
    }

    /** What a zip made by a file manager adds and a save never has. Dot files stay: a save folder's .p4save-meta (timestamps) and .p4mods (mod history) are part of it. */
    private static boolean junk(String[] parts) {
        for (String part : parts) {
            if (part.equals("__MACOSX") || part.equals(".DS_Store") || part.equalsIgnoreCase("Thumbs.db")) return true;
        }
        return false;
    }

    /** Unpacks the zip into `dir` (which exists). Returns the number of files written; Refused names what is wrong with the archive. */
    static int unzip(InputStream in, File dir) throws IOException, ModArchive.Refused {
        final Set<String> seen = new HashSet<>();
        final byte[] buffer = new byte[64 * 1024];
        final String root = dir.getCanonicalPath() + File.separator;
        int files = 0;
        long bytes = 0;
        try (ZipInputStream zip = new ZipInputStream(in)) {
            ZipEntry entry;
            while ((entry = zip.getNextEntry()) != null) {
                final String[] parts = ModArchive.parts(entry.getName());
                if (parts.length == 0 || junk(parts)) continue;
                final File target = new File(dir, ModArchive.join(File.separator, parts));
                if (!target.getCanonicalPath().startsWith(root)) throw new ModArchive.Refused("the zip holds a path that leaves its folder");
                if (entry.isDirectory()) {
                    if (!target.isDirectory() && !target.mkdirs()) throw new IOException("cannot create " + target);
                    continue;
                }
                if (!seen.add(ModArchive.join("/", parts))) throw new ModArchive.Refused("the zip lists the same file twice");
                if (++files > MAX_FILES) throw new ModArchive.Refused("the zip holds more than " + MAX_FILES + " files: that is not a save");
                final File parent = target.getParentFile();
                if (!parent.isDirectory() && !parent.mkdirs()) throw new ModArchive.Refused("the zip uses a name as both a file and a folder");
                try (OutputStream out = new FileOutputStream(target)) {
                    int n;
                    while ((n = zip.read(buffer)) > 0) {
                        bytes += n;
                        if (bytes > MAX_BYTES) throw new ModArchive.Refused("the zip unpacks to more than " + (MAX_BYTES >> 20) + " MB: that is not a save");
                        out.write(buffer, 0, n);
                    }
                }
            }
        }
        if (files == 0) throw new ModArchive.Refused("the zip is empty, or not a zip file");
        return files;
    }

    /**
     * What to give the importer from what the player picked, staged in `dir`: `dir` itself when it holds save folders (a PCSX2 folder card, an export of
     * this app), else every loose file (one source each) and, below plain folders, the same again. At most four levels deep. Hidden files and PCSX2's
     * `_pcsx2_` bookkeeping are not sources. Sorted, so a result list is stable.
     */
    static List<File> sources(File dir) {
        final List<File> out = new ArrayList<>();
        collect(dir, 0, out);
        return out;
    }

    private static void collect(File dir, int depth, List<File> out) {
        final File[] children = dir.listFiles();
        if (children == null || depth > 4) return;
        Arrays.sort(children);
        for (File child : children) {
            if (child.isDirectory() && !ModArchive.isLink(child) && isSlotFolder(child.getName())) {
                out.add(dir); // the folder of save folders, once
                return;
            }
        }
        for (File child : children) {
            final String name = child.getName();
            if (name.startsWith(".") || name.startsWith("_pcsx2_") || name.equals("__MACOSX") || ModArchive.isLink(child)) continue;
            if (child.isDirectory()) collect(child, depth + 1, out);
            else if (child.isFile()) out.add(child);
        }
    }
}
