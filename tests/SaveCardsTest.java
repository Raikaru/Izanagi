package org.p4pc.game;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Date;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

/** Memory cards, the save zip and the import orchestration of issue 48, on a host JDK: no device, no game, a fake importer. */
final class SaveCardsTest {
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }

    private static File temp() throws IOException {
        return Files.createTempDirectory("p4pc-savecards").toFile();
    }

    private static void write(File file, String text) throws IOException {
        file.getParentFile().mkdirs();
        try (FileOutputStream out = new FileOutputStream(file)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
        }
    }

    private static byte[] zip(String... namesAndText) throws IOException {
        final ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        try (ZipOutputStream out = new ZipOutputStream(bytes)) {
            for (int i = 0; i < namesAndText.length; i += 2) {
                out.putNextEntry(new ZipEntry(namesAndText[i]));
                if (!namesAndText[i].endsWith("/")) out.write(namesAndText[i + 1].getBytes(StandardCharsets.UTF_8));
                out.closeEntry();
            }
        }
        return bytes.toByteArray();
    }

    private static void makeSave(File mc0, int slot, String data) throws IOException {
        final File dir = new File(mc0, "BASLUS-21782Save" + slot);
        write(new File(dir, "BASLUS-21782Save" + slot), data);
        write(new File(dir, "icon.sys"), "sys" + slot);
        write(new File(dir, "icon.ico"), "ico" + slot);
    }

    private static String refusal(byte[] archive) throws IOException {
        final File dir = temp();
        try {
            SaveArchive.unzip(new ByteArrayInputStream(archive), dir);
            return null;
        } catch (ModArchive.Refused e) {
            return e.getMessage();
        } finally {
            ModArchive.deleteTree(dir);
        }
    }

    public static void main(String[] args) throws Exception {
        names();
        indexAndCards();
        exportAndUnzip();
        sourcesAndImport();
        System.out.println("SaveCardsTest: ok");
    }

    private static void names() {
        check(SaveCards.clean("  Old   save\t\u0007x ").equals("Old save x"), "spaces and control characters");
        check(SaveCards.clean("").isEmpty() && SaveCards.clean(null).isEmpty() && SaveCards.clean(" \t ").isEmpty(), "empty names");
        check(SaveCards.clean("abcdefghijklmnopqrstuvwxyz0123456789").length() <= SaveCards.NAME_MAX, "name cut");
        check(SaveCards.validId("main") && SaveCards.validId("c2") && SaveCards.validId("c123456"), "good ids");
        check(!SaveCards.validId("../x") && !SaveCards.validId("c") && !SaveCards.validId("c1234567") && !SaveCards.validId("C2") && !SaveCards.validId(null), "bad ids");
        check(SaveArchive.isSlotFolder("BASLUS-21782Save0") && SaveArchive.isSlotFolder("BASLUS-21782Save15"), "slot folders");
        check(!SaveArchive.isSlotFolder("BASLUS-21782Save16") && !SaveArchive.isSlotFolder("BASLUS-21782Save") && !SaveArchive.isSlotFolder("mc0"), "not slot folders");
        final String name = SaveArchive.exportName("Mémoire/\"card\" 2", new Date(1700000000000L));
        check(name.startsWith("Izanagi-M_moire__card_ 2-2023") && name.endsWith(".zip") && !name.contains("/"), "export name: " + name);
    }

    private static void indexAndCards() throws Exception {
        final File files = temp();
        try {
            final SaveCards cards = new SaveCards(files);
            // a fresh install: only Memory card 1, in the folder every earlier version used
            check(cards.list().size() == 1 && cards.list().get(0).id.equals("main") && cards.list().get(0).name.equals("Memory card 1"), "fresh list");
            check(cards.root("main").equals(new File(files, "saves")), "main root is files/saves");
            check(cards.mc0("c2").equals(new File(files, "cards/c2/mc0")), "extra root");
            check(cards.activeId().equals("main") && cards.active().name.equals("Memory card 1"), "default active");
            check(cards.saveCount("main") == 0 && cards.newest("main") == 0, "empty");

            // saves on card 1 are seen where the game has always put them
            makeSave(cards.mc0("main"), 0, "A");
            makeSave(cards.mc0("main"), 3, "B");
            write(new File(cards.mc0("main"), "BASLUS-21782Save16/x"), "not a slot");
            write(new File(cards.mc0("main"), "other.txt"), "x");
            check(cards.slots("main").equals(Arrays.asList("BASLUS-21782Save0", "BASLUS-21782Save3")) && cards.saveCount("main") == 2, "slots " + cards.slots("main"));
            check(cards.newest("main") > 0, "newest");

            // making cards: numbered ids, unique names, nothing for the game to trip on
            final SaveCards.Card a = cards.create("Old save");
            check(a.id.equals("c2") && a.name.equals("Old save") && cards.mc0("c2").isDirectory(), "first new card");
            final SaveCards.Card b = cards.create("old SAVE");
            check(b.id.equals("c3") && b.name.equals("old SAVE 2"), "unique name: " + b.name);
            final SaveCards.Card c = cards.create("  ");
            check(c.id.equals("c4") && c.name.equals("Memory card 4"), "default name: " + c.name);
            check(cards.list().size() == 4 && cards.list().get(1).name.equals("Old save"), "list order");
            check(cards.get("c3") != null && cards.get("c9") == null && cards.get("../c2") == null, "get");

            // the index survives a restart (a new object), a damaged line is skipped
            check(new SaveCards(files).get("c2").name.equals("Old save"), "reload names");
            write(new File(files, "cards/index.txt"), "c2\tOld save\nbogus line\n../evil\tx\nc3\t\nc2\tduplicate\nmain\tMy first card\nc4\tThird\n");
            check(new SaveCards(files).list().get(0).name.equals("My first card"), "main can be renamed");
            check(new SaveCards(files).get("c2").name.equals("Old save") && new SaveCards(files).get("c4").name.equals("Third"), "damaged lines skipped");
            check(new SaveCards(files).get("c3").name.equals("Memory card 3"), "a card without a name row is named by its number");
            final List<SaveCards.Card> parsed = SaveCards.parseIndex(SaveCards.formatIndex(cards.list()));
            check(parsed.size() == 4, "format/parse round trip");

            // choosing
            cards.setActive("c2");
            check(new SaveCards(files).activeId().equals("c2"), "active persists");
            boolean refused = false;
            try {
                cards.setActive("c99");
            } catch (IOException e) {
                refused = true;
            }
            check(refused && cards.activeId().equals("c2"), "an unknown card cannot be chosen");
            write(new File(files, "cards/active"), "c77\n");
            check(cards.activeId().equals("main"), "an active card that is gone means Memory card 1");
            write(new File(files, "cards/active"), "../saves\n");
            check(cards.activeId().equals("main"), "a path in active is not an id");
            cards.setActive("c2");

            // renaming
            cards.rename("c2", "Journey");
            check(cards.get("c2").name.equals("Journey"), "renamed");
            cards.rename("main", "Original");
            check(cards.list().get(0).name.equals("Original"), "card 1 renamed");
            cards.rename("c2", "original"); // collides with card 1's new name
            check(cards.get("c2").name.equals("original 2"), "rename keeps names unique: " + cards.get("c2").name);
            refused = false;
            try {
                cards.rename("c2", " \t");
            } catch (IOException e) {
                refused = true;
            }
            check(refused, "an empty name is refused");

            // deleting: card 1 never, an extra card with its files, the active one falls back to card 1
            makeSave(cards.mc0("c2"), 1, "C");
            refused = false;
            try {
                cards.delete("main");
            } catch (IOException e) {
                refused = true;
            }
            check(refused && cards.mc0("main").isDirectory() && cards.saveCount("main") == 2, "Memory card 1 is never deleted");
            cards.delete("c2");
            check(!cards.root("c2").exists() && cards.get("c2") == null, "deleted with its files");
            check(cards.activeId().equals("main"), "deleting the active card falls back to card 1");
            check(cards.saveCount("main") == 2, "other cards' saves are untouched");
            refused = false;
            try {
                cards.delete("c2");
            } catch (IOException e) {
                refused = true;
            }
            check(refused, "deleting a card that is not there says so");
            check(cards.create("Next").id.equals("c5"), "ids are never reused while a higher one exists");
        } finally {
            ModArchive.deleteTree(files);
        }
    }

    private static Set<String> entries(byte[] zipBytes) throws IOException {
        final Set<String> names = new HashSet<>();
        try (ZipInputStream in = new ZipInputStream(new ByteArrayInputStream(zipBytes))) {
            ZipEntry e;
            while ((e = in.getNextEntry()) != null) names.add(e.getName());
        }
        return names;
    }

    private static void exportAndUnzip() throws Exception {
        final File files = temp();
        try {
            final SaveCards cards = new SaveCards(files);
            final File mc0 = cards.mc0("main");
            makeSave(mc0, 0, "AAAA");
            makeSave(mc0, 2, "CCCC");
            write(new File(mc0, "BASLUS-21782Save2/.p4save-meta"), "meta");
            write(new File(mc0, ".p4-journal"), "bookkeeping");
            write(new File(mc0, "notes.txt"), "not a save");

            // export: only the chosen save folders, every file of each, nothing of the card's bookkeeping
            final ByteArrayOutputStream out = new ByteArrayOutputStream();
            final int n = SaveArchive.export(mc0, Arrays.asList("BASLUS-21782Save2", "BASLUS-21782Save0"), out);
            final Set<String> names = entries(out.toByteArray());
            check(n == 7 && names.size() == 7, "seven files: " + names);
            check(names.contains("BASLUS-21782Save0/icon.sys") && names.contains("BASLUS-21782Save2/.p4save-meta") && names.contains("BASLUS-21782Save2/BASLUS-21782Save2"), "entries " + names);
            check(!names.contains(".p4-journal") && !names.contains("notes.txt"), "no bookkeeping");
            boolean refused = false;
            try {
                SaveArchive.export(mc0, Arrays.asList("../evil"), new ByteArrayOutputStream());
            } catch (IOException e) {
                refused = true;
            }
            check(refused, "a folder name that is not a save is refused");
            check(SaveArchive.export(mc0, Arrays.asList("BASLUS-21782Save9"), new ByteArrayOutputStream()) == 0, "a missing slot exports nothing");

            // the export is what the importer reads: unpacked, it holds save folders at its top
            final File back = temp();
            check(SaveArchive.unzip(new ByteArrayInputStream(out.toByteArray()), back) == 7, "round trip unzip");
            check(new File(back, "BASLUS-21782Save0/BASLUS-21782Save0").isFile() && new File(back, "BASLUS-21782Save2/.p4save-meta").isFile(), "round trip files");
            check(SaveArchive.sources(back).equals(Arrays.asList(back)), "a folder of save folders is one source");
            ModArchive.deleteTree(back);

            // an archive is never trusted
            check(refusal(zip("../evil", "x")).contains("leaves its folder"), "dotdot");
            check(refusal(zip("/abs/evil", "x")).contains("absolute"), "absolute");
            check(refusal(zip("C:/evil", "x")).contains("absolute"), "drive");
            check(refusal(zip("a", "1", ".//a", "2")) != null, "the same name twice");
            check(refusal(zip("a/", "")).contains("empty"), "only a folder");
            check(refusal("not a zip".getBytes(StandardCharsets.UTF_8)).contains("empty"), "not a zip");
            final String[] many = new String[(SaveArchive.MAX_FILES + 1) * 2];
            for (int i = 0; i <= SaveArchive.MAX_FILES; i++) {
                many[2 * i] = "f" + i;
                many[2 * i + 1] = "x";
            }
            check(refusal(zip(many)).contains("more than"), "too many files");
            final StringBuilder big = new StringBuilder();
            final byte[] chunk = new byte[1 << 20];
            Arrays.fill(chunk, (byte) 'z');
            final ByteArrayOutputStream bomb = new ByteArrayOutputStream();
            try (ZipOutputStream z = new ZipOutputStream(bomb)) {
                z.putNextEntry(new ZipEntry("big.bin"));
                for (int i = 0; i < 80; i++) z.write(chunk); // must exceed SaveArchive MAX_BYTES (72 MiB)
                z.closeEntry();
            }
            check(bomb.size() < (1 << 20) && refusal(bomb.toByteArray()).contains("MB"), "a small zip that unpacks huge is refused");
            check(big.length() == 0, "unused");
            check(refusal(zip("BASLUS-21782Save0/icon.sys", "x", "__MACOSX/._x", "junk")) == null, "mac junk is skipped, a save is fine");
        } finally {
            ModArchive.deleteTree(files);
        }
    }

    /** An importer that accepts a source the way save_import.c would: a folder with save folders, or a file whose first byte says what it is. */
    private static final class Fake implements SaveImporter.Native {
        final List<String> calls = new ArrayList<>();
        final File mc0Seen[] = new File[1];
        int nextSlot;

        @Override
        public String importSave(String source, String mc0) {
            calls.add(new File(source).getName());
            final File s = new File(source);
            if (s.isDirectory()) {
                final List<Integer> slots = new ArrayList<>();
                final File[] dirs = s.listFiles();
                Arrays.sort(dirs);
                for (File d : dirs) {
                    if (d.isDirectory() && SaveArchive.isSlotFolder(d.getName())) slots.add(nextSlot++);
                }
                if (slots.isEmpty()) return "ERR\tNo Persona 4 saves found";
                final StringBuilder text = new StringBuilder("OK\tImported " + slots.size() + " save(s) to /private/card; slots");
                for (int slot : slots) text.append(' ').append(slot);
                return text.toString();
            }
            try {
                final byte[] head = Files.readAllBytes(s.toPath());
                if (head.length > 0 && head[0] == 'P') return "OK\tImported 1 save(s) to /private/card; slots " + nextSlot++;
            } catch (IOException e) {
                return "ERR\tCannot read save container";
            }
            return "ERR\tNot a Persona 4 save";
        }
    }

    private static void sourcesAndImport() throws Exception {
        check(SaveImporter.slotsOf("Imported 2 save(s) to /x/mc0; slots 0 3").equals(Arrays.asList(0, 3)), "slots parsed");
        check(SaveImporter.slotsOf("Imported 1 save(s) to /x/mc0; slots 15").equals(Arrays.asList(15)), "one slot");
        check(SaveImporter.slotsOf("No Persona 4 saves found").isEmpty(), "no slots in a refusal");

        final File stage = temp();
        final File mc0 = temp();
        try {
            // what the picker gave: two loose files, a zip of a card, one folder of save folders, a junk file
            write(new File(stage, "pick0/one.psu"), "Psu bytes");
            write(new File(stage, "pick1/two.max"), "Pmax bytes");
            write(new File(stage, "pick2/junk.txt"), "hello");
            new File(stage, "pick3").mkdirs();
            final byte[] card = zip("mc0/BASLUS-21782Save1/BASLUS-21782Save1", "x", "mc0/BASLUS-21782Save1/icon.sys", "y",
                    "mc0/BASLUS-21782Save4/BASLUS-21782Save4", "z");
            try (FileOutputStream o = new FileOutputStream(new File(stage, "pick3/card.zip"))) {
                o.write(card);
            }
            write(new File(stage, "pick4/Picked card/BASLUS-21782Save7/BASLUS-21782Save7"), "d");
            write(new File(stage, "pick4/Picked card/_pcsx2_superblock"), "ignored");
            new File(stage, "pick5").mkdirs();
            Files.write(new File(stage, "pick5").toPath().resolve("broken.zip"), "PK\u0003\u0004 truncated".getBytes(StandardCharsets.ISO_8859_1));

            final Fake fake = new Fake();
            final List<SaveImporter.Outcome> outcomes = SaveImporter.importAll(fake, stage, mc0);
            final String all = SaveImporter.describe(outcomes, "Old save");
            check(fake.calls.contains("one.psu") && fake.calls.contains("two.max") && fake.calls.contains("junk.txt"), "loose files are sources: " + fake.calls);
            check(fake.calls.contains("mc0") && fake.calls.contains("Picked card"), "zip contents and folders are card-style sources: " + fake.calls);
            check(!fake.calls.contains("card.zip") && !fake.calls.contains("_pcsx2_superblock"), "a zip is unpacked, bookkeeping is not a source: " + fake.calls);
            check(SaveImporter.importedCount(outcomes) == 5, "five saves arrived: " + SaveImporter.importedCount(outcomes) + "\n" + all);
            check(all.startsWith("5 saves imported into Old save:"), all);
            check(all.contains("junk.txt") && all.contains("Not a Persona 4 save") && all.contains("broken.zip"), "refusals are named with their reason:\n" + all);
            check(all.contains("slot 1") && all.contains("Old save is now the active card"), "slots are shown as LOAD GAME numbers them:\n" + all);
            check(SaveImporter.importAll(new Fake(), temp(), mc0).get(0).label.equals("Nothing picked"), "an empty pick says so");
            final SaveImporter.Native broken = (s, m) -> {
                throw new UnsatisfiedLinkError("no libmain");
            };
            final List<SaveImporter.Outcome> unavailable = SaveImporter.importAll(broken, stage, mc0);
            check(!unavailable.isEmpty() && !unavailable.get(0).ok, "an importer that cannot load is a refusal, not a crash");
            check(SaveImporter.describe(new ArrayList<SaveImporter.Outcome>(), "X").startsWith("Nothing was imported"), "nothing imported");
        } finally {
            ModArchive.deleteTree(stage);
            ModArchive.deleteTree(mc0);
        }
    }
}
