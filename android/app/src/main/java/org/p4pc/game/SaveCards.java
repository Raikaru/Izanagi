package org.p4pc.game;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.Locale;
import java.util.regex.Pattern;

/**
 * Memory cards on Android (issue 48): a card is a whole save root, the folder the game gets as P4PC_SAVE_DIR (it holds mc0, the card the game reads, with the
 * 16 save slots BASLUS-21782Save0..15). The player picks the active card in the launcher before starting; nothing inside the game changes.
 *
 *   files/saves            Memory card 1, id "main": the folder every earlier version used, never moved or converted
 *   files/cards/cN/        every other card (N = 2, 3, ...)
 *   files/cards/index.txt  one "id TAB name" per card that has a name of its own (written whole, then renamed over the old one)
 *   files/cards/active     the id of the card the game starts with ("main" when absent or when that card no longer exists)
 *
 * No Android classes, so a host JDK tests it (tests/SaveCardsTest.java).
 */
final class SaveCards {
    static final String MAIN = "main";
    static final String MAIN_NAME = "Memory card 1";
    static final int NAME_MAX = 24;
    private static final Pattern ID = Pattern.compile("c[0-9]{1,6}");
    private static final Pattern SLOT = Pattern.compile("BASLUS-21782Save([0-9]|1[0-5])");

    /** One card: its id (a folder name, never shown) and its name (shown). */
    static final class Card {
        final String id, name;

        Card(String id, String name) {
            this.id = id;
            this.name = name;
        }
    }

    private final File files;

    SaveCards(File filesDir) {
        this.files = filesDir;
    }

    File cardsDir() {
        return new File(files, "cards");
    }

    /** The folder the game gets as P4PC_SAVE_DIR for this card. */
    File root(String id) {
        return MAIN.equals(id) ? new File(files, "saves") : new File(cardsDir(), id);
    }

    /** The card folder the game reads and the importer writes: <root>/mc0. */
    File mc0(String id) {
        return new File(root(id), "mc0");
    }

    static boolean validId(String id) {
        return id != null && (MAIN.equals(id) || ID.matcher(id).matches());
    }

    /** A name as a player may type it: control characters and tabs out, runs of spaces collapsed, at most NAME_MAX characters; "" when nothing is left. */
    static String clean(String name) {
        if (name == null) return "";
        final StringBuilder out = new StringBuilder();
        boolean space = true;
        for (int i = 0; i < name.length() && out.length() < NAME_MAX; i++) {
            final char c = name.charAt(i);
            if (Character.isWhitespace(c) && c != '\u2028' && c != '\u2029') {
                if (!space) out.append(' ');
                space = true;
            } else if (c >= 32 && c != 127 && !Character.isISOControl(c) && c != '\u2028' && c != '\u2029') {
                out.append(c);
                space = false;
            }
        }
        int end = out.length();
        while (end > 0 && out.charAt(end - 1) == ' ') end--;
        return out.substring(0, end);
    }

    /** tmp becomes target: on Android rename(2) replaces the old file in one step; a platform that refuses to overwrite (a Windows test host) gets delete-then-rename. */
    private static void replace(File tmp, File target, String failure) throws IOException {
        if (tmp.renameTo(target)) return;
        if (target.exists() && target.delete() && tmp.renameTo(target)) return;
        tmp.delete();
        throw new IOException(failure);
    }

    // ---- the index ----

    private File indexFile() {
        return new File(cardsDir(), "index.txt");
    }

    /** The named cards of an index text: lines "id TAB name"; a damaged line, an unknown id form, a repeated id or an empty name is skipped. */
    static List<Card> parseIndex(String text) {
        final List<Card> cards = new ArrayList<>();
        for (String line : text.split("\r?\n")) {
            final int tab = line.indexOf('\t');
            if (tab <= 0) continue;
            final String id = line.substring(0, tab);
            final String name = clean(line.substring(tab + 1));
            if (!validId(id) || name.isEmpty()) continue;
            boolean seen = false;
            for (Card c : cards) seen |= c.id.equals(id);
            if (!seen) cards.add(new Card(id, name));
        }
        return cards;
    }

    static String formatIndex(List<Card> cards) {
        final StringBuilder out = new StringBuilder();
        for (Card c : cards) out.append(c.id).append('\t').append(c.name).append('\n');
        return out.toString();
    }

    private List<Card> readIndex() {
        final File f = indexFile();
        return f.isFile() ? parseIndex(ModArchive.readText(f)) : new ArrayList<Card>();
    }

    private void writeIndex(List<Card> cards) throws IOException {
        final File dir = cardsDir();
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
        final File tmp = new File(dir, "index.txt.tmp");
        ModArchive.writeText(tmp, formatIndex(cards));
        replace(tmp, indexFile(), "cannot save the card names");
    }

    /** Memory card 1 first, then every other card whose folder exists, in id order. A card folder without a name row is named "Memory card N". */
    List<Card> list() {
        final List<Card> named = readIndex();
        final List<Card> cards = new ArrayList<>();
        String mainName = MAIN_NAME;
        for (Card c : named) {
            if (c.id.equals(MAIN)) mainName = c.name;
        }
        cards.add(new Card(MAIN, mainName));
        final File[] dirs = cardsDir().listFiles();
        final List<Integer> numbers = new ArrayList<>();
        if (dirs != null) {
            for (File d : dirs) {
                if (d.isDirectory() && ID.matcher(d.getName()).matches() && !ModArchive.isLink(d)) numbers.add(Integer.parseInt(d.getName().substring(1)));
            }
        }
        Collections.sort(numbers);
        for (int n : numbers) {
            final String id = "c" + n;
            String name = null;
            for (Card c : named) {
                if (c.id.equals(id)) name = c.name;
            }
            cards.add(new Card(id, name != null ? name : "Memory card " + n));
        }
        return cards;
    }

    Card get(String id) {
        for (Card c : list()) {
            if (c.id.equals(id)) return c;
        }
        return null;
    }

    // ---- the active card ----

    /** The card the game starts with: the saved choice while that card still exists, else Memory card 1. */
    String activeId() {
        final File f = new File(cardsDir(), "active");
        if (f.isFile()) {
            final String id = ModArchive.readText(f).trim();
            if (validId(id) && get(id) != null) return id;
        }
        return MAIN;
    }

    Card active() {
        final Card c = get(activeId());
        return c != null ? c : new Card(MAIN, MAIN_NAME);
    }

    void setActive(String id) throws IOException {
        if (get(id) == null) throw new IOException("that memory card is not there");
        final File dir = cardsDir();
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
        final File tmp = new File(dir, "active.tmp");
        ModArchive.writeText(tmp, id + "\n");
        replace(tmp, new File(dir, "active"), "cannot remember the active card");
    }

    // ---- making, naming, removing ----

    private boolean nameTaken(String name, String exceptId) {
        for (Card c : list()) {
            if (!c.id.equals(exceptId) && c.name.toLowerCase(Locale.ROOT).equals(name.toLowerCase(Locale.ROOT))) return true;
        }
        return false;
    }

    /** `name` made unique among the cards by a number ("Old save", "Old save 2"), cut so the number fits. */
    private String unique(String name, String exceptId) {
        if (!nameTaken(name, exceptId)) return name;
        for (int n = 2; n < 1000; n++) {
            final String suffix = " " + n;
            final String base = name.length() + suffix.length() > NAME_MAX ? name.substring(0, NAME_MAX - suffix.length()).trim() : name;
            if (!nameTaken(base + suffix, exceptId)) return base + suffix;
        }
        return name;
    }

    /** A new, empty card. An empty or unusable name becomes "Memory card N". */
    Card create(String wanted) throws IOException {
        int next = 2;
        for (Card c : list()) {
            if (!c.id.equals(MAIN)) next = Math.max(next, Integer.parseInt(c.id.substring(1)) + 1);
        }
        final String id = "c" + next;
        String name = clean(wanted);
        if (name.isEmpty()) name = "Memory card " + next;
        name = unique(name, null);
        final File mc0 = mc0(id);
        if (!mc0.isDirectory() && !mc0.mkdirs()) throw new IOException("cannot create " + mc0);
        final List<Card> named = readIndex();
        named.add(new Card(id, name));
        try {
            writeIndex(named);
        } catch (IOException e) {
            ModArchive.deleteTree(root(id));
            throw e;
        }
        return new Card(id, name);
    }

    void rename(String id, String wanted) throws IOException {
        final String name = clean(wanted);
        if (get(id) == null) throw new IOException("that memory card is not there");
        if (name.isEmpty()) throw new IOException("a name needs at least one character");
        final String unique = unique(name, id);
        final List<Card> named = readIndex();
        boolean found = false;
        for (int i = 0; i < named.size(); i++) {
            if (named.get(i).id.equals(id)) {
                named.set(i, new Card(id, unique));
                found = true;
            }
        }
        if (!found) named.add(new Card(id, unique));
        writeIndex(named);
    }

    /** Removes a card and everything on it. Memory card 1 cannot be removed (it is where every earlier save lives). */
    void delete(String id) throws IOException {
        if (MAIN.equals(id)) throw new IOException("Memory card 1 cannot be deleted");
        if (!validId(id) || get(id) == null) throw new IOException("that memory card is not there");
        final boolean wasActive = activeId().equals(id);
        ModArchive.deleteTree(root(id));
        if (root(id).exists()) throw new IOException("the card's files could not be deleted");
        final List<Card> named = readIndex();
        for (int i = named.size() - 1; i >= 0; i--) {
            if (named.get(i).id.equals(id)) named.remove(i);
        }
        writeIndex(named);
        if (wasActive) setActive(MAIN);
    }

    // ---- what is on a card ----

    /** The save folders of a card, "BASLUS-21782Save0".."15", in slot order. */
    List<String> slots(String id) {
        final List<String> out = new ArrayList<>();
        final File[] dirs = mc0(id).listFiles();
        if (dirs != null) {
            for (File d : dirs) {
                if (d.isDirectory() && SLOT.matcher(d.getName()).matches() && !ModArchive.isLink(d)) out.add(d.getName());
            }
        }
        Collections.sort(out, (a, b) -> Integer.compare(slotNumber(a), slotNumber(b)));
        return out;
    }

    static int slotNumber(String folder) {
        return Integer.parseInt(folder.substring("BASLUS-21782Save".length()));
    }

    int saveCount(String id) {
        return slots(id).size();
    }

    /** Modification time (ms) of the newest save folder, 0 when the card is empty. */
    long newest(String id) {
        long newest = 0;
        for (String slot : slots(id)) newest = Math.max(newest, new File(mc0(id), slot).lastModified());
        return newest;
    }
}
