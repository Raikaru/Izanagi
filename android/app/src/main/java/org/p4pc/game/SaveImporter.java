package org.p4pc.game;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * "Import save" (issue 48) without Android classes: what the launcher staged from the picker (files, folders, zips) goes through the game's own importer,
 * one source at a time, and the answers become the text the player reads. The importer itself is native (SaveNative, the same save_import.c as
 * `p4pc --import-save`: it recognises .psv .psu .max .cbs .sps .xps and PCSX2 .ps2 images by content, checks sizes, names and checksums, never overwrites a
 * slot that is in use, and writes through the journaled save transaction), so a host test gives this class a fake one.
 */
final class SaveImporter {
    /** The game's importer: `source` is a staged file or folder, `mc0` the card folder; returns "OK<TAB>message" or "ERR<TAB>message" (save_import.c's own words). */
    interface Native {
        String importSave(String source, String mc0);
    }

    /** What one source gave: the name the player knows it by, whether it was imported, the importer's refusal otherwise, and the slots (0-based) it filled. */
    static final class Outcome {
        final String label;
        final boolean ok;
        final String text;
        final List<Integer> slots;

        Outcome(String label, boolean ok, String text, List<Integer> slots) {
            this.label = label;
            this.ok = ok;
            this.text = text;
            this.slots = slots;
        }
    }

    private SaveImporter() {}

    private static final Pattern SLOTS = Pattern.compile("; slots((?: [0-9]+)+)");

    /** The slots the importer's success message names ("Imported 2 save(s) to <card>; slots 0 3"), 0-based; empty when it names none. */
    static List<Integer> slotsOf(String message) {
        final List<Integer> out = new ArrayList<>();
        final Matcher m = SLOTS.matcher(message);
        if (m.find()) {
            for (String s : m.group(1).trim().split(" ")) out.add(Integer.parseInt(s));
        }
        return out;
    }

    /**
     * Imports every source found in `staged` (a folder the launcher filled): a zip is unpacked first, then {@link SaveArchive#sources} says what to give
     * the importer. Zips that cannot be unpacked count as refusals. `labels` is only for the text: a source is shown by its file or folder name.
     */
    static List<Outcome> importAll(Native importer, File staged, File mc0) {
        final List<Outcome> out = new ArrayList<>();
        expandZips(staged, out, 0);
        final List<File> sources = SaveArchive.sources(staged);
        if (sources.isEmpty() && out.isEmpty()) out.add(new Outcome("Nothing picked", false, "no file was picked, or it was empty", new ArrayList<Integer>()));
        for (File source : sources) {
            final String label = source.equals(staged) ? "Picked folder" : source.getName();
            final String answer;
            try {
                answer = importer.importSave(source.getPath(), mc0.getPath());
            } catch (RuntimeException | UnsatisfiedLinkError e) {
                out.add(new Outcome(label, false, "the game's importer is not available: " + e.getMessage(), new ArrayList<Integer>()));
                continue;
            }
            final int tab = answer == null ? -1 : answer.indexOf('\t');
            final boolean ok = tab > 0 && answer.startsWith("OK");
            final String text = tab > 0 ? answer.substring(tab + 1) : "the importer gave no answer";
            out.add(new Outcome(label, ok, ok ? "imported" : text, ok ? slotsOf(text) : new ArrayList<Integer>()));
        }
        return out;
    }

    /** Replaces each zip found under `dir` by a folder of its contents (named like the zip), at most two levels of zips in zips. */
    private static void expandZips(File dir, List<Outcome> problems, int depth) {
        final File[] children = dir.listFiles();
        if (children == null || depth > 2) return;
        for (File child : children) {
            if (child.isDirectory() && !ModArchive.isLink(child)) {
                expandZips(child, problems, depth);
            } else if (child.isFile() && SaveArchive.isZip(child)) {
                final String base = child.getName().replaceFirst("(?i)\\.zip$", "");
                final File into = new File(dir, base.isEmpty() || new File(dir, base).exists() ? child.getName() + ".d" : base);
                try {
                    if (!into.mkdirs()) throw new IOException("cannot create " + into);
                    try (FileInputStream in = new FileInputStream(child)) {
                        SaveArchive.unzip(in, into);
                    }
                    child.delete();
                    expandZips(into, problems, depth + 1);
                } catch (ModArchive.Refused | IOException | RuntimeException e) {
                    ModArchive.deleteTree(into);
                    child.delete();
                    problems.add(new Outcome(child.getName(), false, e.getMessage() == null ? "the zip could not be unpacked" : e.getMessage(), new ArrayList<Integer>()));
                }
            }
        }
    }

    /** The result the player reads: what arrived (slots as LOAD GAME shows them, 1 to 16) and what was refused, with the reason. */
    static String describe(List<Outcome> outcomes, String cardName) {
        final StringBuilder text = new StringBuilder();
        int imported = 0;
        for (Outcome o : outcomes) {
            if (!o.ok) continue;
            imported += o.slots.size();
        }
        if (imported > 0) {
            text.append(imported == 1 ? "1 save" : imported + " saves").append(" imported into ").append(cardName).append(":\n");
            for (Outcome o : outcomes) {
                if (!o.ok) continue;
                text.append("  ").append(o.label).append(": ");
                for (int i = 0; i < o.slots.size(); i++) text.append(i > 0 ? ", " : "slot ").append(o.slots.get(i) + 1);
                text.append('\n');
            }
        } else {
            text.append("Nothing was imported.\n");
        }
        for (Outcome o : outcomes) {
            if (!o.ok) text.append("\nNot imported: ").append(o.label).append("\n  ").append(o.text).append('\n');
        }
        if (imported > 0) text.append("\n").append(cardName).append(" is now the active card. Start the game and use LOAD GAME to continue from it.");
        return text.toString().trim();
    }

    static int importedCount(List<Outcome> outcomes) {
        int n = 0;
        for (Outcome o : outcomes) {
            if (o.ok) n += o.slots.size();
        }
        return n;
    }
}
