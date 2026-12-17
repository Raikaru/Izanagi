package org.p4pc.game;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.text.InputType;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.text.DateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;

/**
 * Memory cards (issue 48): choose which memory card the game starts with, make, rename and delete cards, import a save from a file or folder the
 * player picks, and export a card's saves as a zip. The picker is the system's own (the Storage Access Framework), so the app needs no storage
 * permission and the player never has to find the app's private folder. The cards themselves are SaveCards (files/saves and files/cards/*), the
 * import is the game's own importer through SaveNative, and everything that could write wrongly is in classes a host test runs (SaveArchive, SaveImporter).
 *
 * A card is only ever changed by a button here; the game opens the active card when it starts, so a switch takes effect at the next Start.
 */
public class P4CardsActivity extends Activity {
    private static final String TAG = "p4pc";
    private static final int REQ_FILES = 30;
    private static final int REQ_TREE = 31;
    private static final int REQ_EXPORT = 32;

    private SaveCards cards;
    private LinearLayout list, actions;
    private TextView status;
    private boolean busy;
    /** The card an import in progress is for: an id, or null when the import makes a new card. */
    private String importTarget;
    /** The save folders chosen for the export that is waiting for its destination. */
    private List<String> exportSlots;
    private String exportCard;

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        cards = new SaveCards(getFilesDir());
        final LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setPadding(48, 48, 48, 48);
        final TextView title = new TextView(this);
        title.setText("Memory cards");
        title.setTextSize(28);
        col.addView(title);
        final TextView help = new TextView(this);
        help.setPadding(0, 16, 0, 16);
        help.setText("The game starts with the memory card marked ACTIVE: tap a card to choose it. A new game or an imported save goes on that card, so an old "
                + "save never mixes with a fresh run. Import a save from a file (.psv .psu .max .cbs .sps .xps .ps2, or a .zip of them) or a folder, "
                + "and export saves to a zip to back them up or move them. Nothing needs storage permission: the system file picker does the access.");
        col.addView(help);
        status = new TextView(this);
        status.setPadding(0, 8, 0, 8);
        col.addView(status);
        list = new LinearLayout(this);
        list.setOrientation(LinearLayout.VERTICAL);
        col.addView(list);
        actions = new LinearLayout(this);
        actions.setOrientation(LinearLayout.VERTICAL);
        col.addView(actions);
        col.addView(button("Back", v -> finish()));
        final ScrollView scroll = new ScrollView(this);
        scroll.addView(col);
        setContentView(scroll);
        refresh();
    }

    private Button button(String label, View.OnClickListener click) {
        final Button btn = new Button(this);
        btn.setText(label);
        btn.setOnClickListener(click);
        return btn;
    }

    private void refresh() {
        list.removeAllViews();
        actions.removeAllViews();
        final String active = cards.activeId();
        final DateFormat date = android.text.format.DateFormat.getMediumDateFormat(this);
        for (SaveCards.Card c : cards.list()) {
            list.addView(row(c, c.id.equals(active), date));
        }
        final SaveCards.Card current = cards.active();
        status.setText("Active: " + current.name + " (" + saves(cards.saveCount(current.id)) + ")");
        actions.addView(button("New memory card", v -> askName("New memory card", "", this::makeCard)));
        actions.addView(button("Import save...", v -> askImport(current)));
        actions.addView(button("Export \"" + current.name + "\"...", v -> askExport(current)));
        actions.addView(button("Rename \"" + current.name + "\"", v -> askName("Rename memory card", current.name, name -> rename(current, name))));
        final Button delete = button("Delete \"" + current.name + "\"", v -> confirmDelete(current));
        delete.setEnabled(!SaveCards.MAIN.equals(current.id));
        actions.addView(delete);
    }

    private static String saves(int n) {
        return n == 0 ? "no saves" : n == 1 ? "1 save" : n + " saves";
    }

    private View row(final SaveCards.Card c, boolean active, DateFormat date) {
        final LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(16, 20, 16, 20);
        box.setBackgroundColor(active ? 0x3333AA55 : 0x11888888);
        final TextView name = new TextView(this);
        name.setTypeface(null, Typeface.BOLD);
        name.setTextSize(18);
        name.setText((active ? "\u25CF " : "\u25CB ") + c.name + (active ? "   ACTIVE" : ""));
        box.addView(name);
        final TextView detail = new TextView(this);
        final long newest = cards.newest(c.id);
        detail.setText(saves(cards.saveCount(c.id)) + (newest > 0 ? ", last saved " + date.format(new Date(newest)) : ""));
        box.addView(detail);
        box.setOnClickListener(v -> {
            try {
                cards.setActive(c.id);
            } catch (IOException e) {
                Toast.makeText(this, "Could not choose it: " + e.getMessage(), Toast.LENGTH_LONG).show();
            }
            refresh();
        });
        final LinearLayout.LayoutParams gap = new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        gap.setMargins(0, 8, 0, 8);
        box.setLayoutParams(gap);
        return box;
    }

    // ---- names ----

    private interface Named {
        void accept(String name);
    }

    private void askName(String title, String initial, final Named done) {
        final EditText input = new EditText(this);
        input.setInputType(InputType.TYPE_CLASS_TEXT);
        input.setText(initial);
        input.setSelectAllOnFocus(true);
        input.setHint("Name (up to " + SaveCards.NAME_MAX + " letters)");
        new AlertDialog.Builder(this).setTitle(title).setView(input)
                .setPositiveButton("OK", (d, w) -> done.accept(input.getText().toString()))
                .setNegativeButton("Cancel", null).show();
    }

    private void makeCard(String name) {
        try {
            final SaveCards.Card card = cards.create(name);
            cards.setActive(card.id);
            Toast.makeText(this, card.name + " is ready and active.", Toast.LENGTH_LONG).show();
        } catch (IOException e) {
            Toast.makeText(this, "Could not make a card: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
        refresh();
    }

    private void rename(SaveCards.Card card, String name) {
        try {
            cards.rename(card.id, name);
        } catch (IOException e) {
            Toast.makeText(this, "Could not rename: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
        refresh();
    }

    private void confirmDelete(final SaveCards.Card card) {
        final int n = cards.saveCount(card.id);
        new AlertDialog.Builder(this).setTitle("Delete \"" + card.name + "\"?")
                .setMessage((n == 0 ? "It holds no saves." : "It holds " + saves(n) + ", which are deleted with it. Export them first if you want a copy.")
                        + "\n\nThis cannot be undone. Memory card 1 is never deleted.")
                .setPositiveButton("Delete", (d, w) -> {
                    try {
                        cards.delete(card.id);
                    } catch (IOException e) {
                        Toast.makeText(this, "Could not delete: " + e.getMessage(), Toast.LENGTH_LONG).show();
                    }
                    refresh();
                })
                .setNegativeButton("Cancel", null).show();
    }

    // ---- import ----

    /** Which card the save goes on, then the picker: a file (or several), or a folder. */
    private void askImport(final SaveCards.Card current) {
        final String[] items = {current.name + " (active)", "A new memory card"};
        final int[] choice = {cards.saveCount(current.id) == 0 ? 0 : 1};
        new AlertDialog.Builder(this).setTitle("Import a save into...")
                .setSingleChoiceItems(items, choice[0], (d, which) -> choice[0] = which)
                .setPositiveButton("Choose file(s)", (d, w) -> {
                    importTarget = choice[0] == 0 ? current.id : null;
                    pickFiles();
                })
                .setNeutralButton("Choose folder", (d, w) -> {
                    importTarget = choice[0] == 0 ? current.id : null;
                    startPicker(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), REQ_TREE);
                })
                .setNegativeButton("Cancel", null).show();
    }

    private void pickFiles() {
        final Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        pick.addCategory(Intent.CATEGORY_OPENABLE);
        pick.setType("*/*");
        pick.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        startPicker(pick, REQ_FILES);
    }

    private void startPicker(Intent pick, int req) {
        try {
            startActivityForResult(pick, req);
        } catch (RuntimeException e) {
            Toast.makeText(this, "No file manager is available: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
    }

    @Override
    protected void onActivityResult(int req, int result, Intent data) {
        super.onActivityResult(req, result, data);
        if (result != RESULT_OK || data == null || busy) return;
        if (req == REQ_EXPORT) {
            if (data.getData() != null) writeExport(data.getData());
            return;
        }
        final List<Uri> picks = new ArrayList<>();
        if (data.getData() != null) picks.add(data.getData());
        final ClipData clip = data.getClipData();
        for (int i = 0; clip != null && i < clip.getItemCount(); i++) {
            final Uri u = clip.getItemAt(i).getUri();
            if (u != null && !picks.contains(u)) picks.add(u);
        }
        if (picks.isEmpty()) return;
        runImport(picks, req == REQ_TREE);
    }

    private void runImport(final List<Uri> picks, final boolean tree) {
        busy = true;
        status.setText("Importing...");
        final String target = importTarget;
        final File staged = new File(getCacheDir(), "save-import");
        new Thread(() -> {
            String error = null;
            String text = null;
            String cardName = null;
            String madeId = null;
            int imported = 0;
            try {
                ModArchive.deleteTree(staged);
                if (!staged.mkdirs()) throw new IOException("cannot create " + staged);
                int n = 0;
                for (Uri uri : picks) {
                    final File dir = new File(staged, "pick" + (n++));
                    dir.mkdirs();
                    if (tree) copyTree(uri, DocumentsContract.getTreeDocumentId(uri), new File(dir, displayName(uri, true)), new int[1], 0);
                    else copyFile(uri, new File(dir, displayName(uri, false)));
                }
                String id = target;
                if (id == null) {
                    final SaveCards.Card made = cards.create("Imported " + new java.text.SimpleDateFormat("MMM d", java.util.Locale.getDefault()).format(new Date()));
                    id = made.id;
                    madeId = made.id;
                }
                final SaveCards.Card card = cards.get(id);
                cardName = card.name;
                final File mc0 = cards.mc0(id);
                mc0.mkdirs();
                final List<SaveImporter.Outcome> outcomes = SaveImporter.importAll(new SaveNative(), staged, mc0);
                imported = SaveImporter.importedCount(outcomes);
                text = SaveImporter.describe(outcomes, cardName);
                if (imported > 0) {
                    cards.setActive(id);
                    madeId = null; // the new card has what it was made for
                }
            } catch (ModArchive.Refused | IOException | RuntimeException e) {
                Log.w(TAG, "save import failed", e);
                error = e.getMessage() == null ? e.toString() : e.getMessage();
            } finally {
                ModArchive.deleteTree(staged);
                if (madeId != null) {
                    try {
                        cards.delete(madeId); // an import that brought nothing leaves no empty card behind
                    } catch (IOException e) {
                        Log.w(TAG, "cannot remove the unused card", e);
                    }
                }
            }
            final String shown = error != null ? "The save could not be imported: " + error + "\n\nNothing was changed." : text;
            final boolean good = error == null && imported > 0;
            runOnUiThread(() -> {
                busy = false;
                refresh();
                new AlertDialog.Builder(this).setTitle(good ? "Save imported" : "Not imported").setMessage(shown)
                        .setPositiveButton("OK", null).show();
            });
        }, "save-import").start();
    }

    private String displayName(Uri uri, boolean tree) {
        String name = null;
        try {
            if (tree) {
                final String id = DocumentsContract.getTreeDocumentId(uri);
                name = id.substring(Math.max(id.lastIndexOf('/'), id.lastIndexOf(':')) + 1);
            } else {
                try (Cursor c = getContentResolver().query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
                    if (c != null && c.moveToFirst()) name = c.getString(0);
                }
            }
        } catch (RuntimeException e) {
            Log.w(TAG, "cannot read the picked name", e);
        }
        return safeName(name == null || name.isEmpty() ? (tree ? "picked-folder" : "picked-file") : name);
    }

    /** A picked name as a single folder or file name: no separators or leading dot. */
    static String safeName(String name) {
        final StringBuilder out = new StringBuilder();
        for (int i = 0; i < name.length() && out.length() < 120; i++) {
            final char c = name.charAt(i);
            out.append(c < 32 || c == '/' || c == '\\' || c == ':' || c == '"' || c == '*' || c == '?' || c == '<' || c == '>' || c == '|' ? '_' : c);
        }
        String s = out.toString().trim();
        while (s.startsWith(".")) s = s.substring(1);
        return s.isEmpty() ? "picked" : s;
    }

    private void copyFile(Uri uri, File target) throws IOException, ModArchive.Refused {
        final long limit = SaveArchive.MAX_BYTES;
        long total = 0;
        final byte[] buffer = new byte[64 * 1024];
        try (InputStream in = getContentResolver().openInputStream(uri); OutputStream out = new FileOutputStream(target)) {
            if (in == null) throw new IOException("a picked file could not be opened");
            int n;
            while ((n = in.read(buffer)) > 0) {
                total += n;
                if (total > limit) throw new ModArchive.Refused("a picked file is larger than " + (limit >> 20) + " MB: that is not a save");
                out.write(buffer, 0, n);
            }
        }
    }

    /** Copies a picked folder (a document tree) below `dir`: at most SaveArchive.MAX_FILES files and MAX_BYTES bytes, names checked as in a mod import. */
    private void copyTree(Uri tree, String documentId, File dir, int[] files, int depth) throws IOException, ModArchive.Refused {
        if (depth > 6) throw new ModArchive.Refused("the folder is nested more than 6 deep: that is not a memory card");
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("cannot create " + dir);
        final ContentResolver resolver = getContentResolver();
        final Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, documentId);
        final List<String[]> entries = new ArrayList<>();
        try (Cursor c = resolver.query(children, new String[] {DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_DISPLAY_NAME, DocumentsContract.Document.COLUMN_MIME_TYPE}, null, null, null)) {
            if (c == null) throw new IOException("the folder could not be read");
            while (c.moveToNext()) entries.add(new String[] {c.getString(0), c.getString(1), c.getString(2)});
        }
        for (String[] entry : entries) {
            final String name = safeName(entry[1] == null ? "" : entry[1]);
            final File target = new File(dir, name);
            if (DocumentsContract.Document.MIME_TYPE_DIR.equals(entry[2])) {
                copyTree(tree, entry[0], target, files, depth + 1);
            } else {
                if (++files[0] > SaveArchive.MAX_FILES) throw new ModArchive.Refused("the folder holds more than " + SaveArchive.MAX_FILES + " files: that is not a memory card");
                copyFile(DocumentsContract.buildDocumentUriUsingTree(tree, entry[0]), target);
            }
        }
    }

    // ---- export ----

    private void askExport(final SaveCards.Card card) {
        final List<String> slots = cards.slots(card.id);
        if (slots.isEmpty()) {
            Toast.makeText(this, card.name + " has no saves to export.", Toast.LENGTH_LONG).show();
            return;
        }
        final DateFormat date = android.text.format.DateFormat.getMediumDateFormat(this);
        final String[] labels = new String[slots.size()];
        final boolean[] checked = new boolean[slots.size()];
        for (int i = 0; i < labels.length; i++) {
            labels[i] = "Save " + (SaveCards.slotNumber(slots.get(i)) + 1) + "  (" + date.format(new Date(new File(cards.mc0(card.id), slots.get(i)).lastModified())) + ")";
            checked[i] = true;
        }
        new AlertDialog.Builder(this).setTitle("Export from \"" + card.name + "\"")
                .setMultiChoiceItems(labels, checked, (d, which, isChecked) -> checked[which] = isChecked)
                .setPositiveButton("Choose where to save", (d, w) -> {
                    final List<String> chosen = new ArrayList<>();
                    for (int i = 0; i < checked.length; i++) {
                        if (checked[i]) chosen.add(slots.get(i));
                    }
                    if (chosen.isEmpty()) {
                        Toast.makeText(this, "No save was ticked.", Toast.LENGTH_LONG).show();
                        return;
                    }
                    exportSlots = chosen;
                    exportCard = card.id;
                    final Intent save = new Intent(Intent.ACTION_CREATE_DOCUMENT);
                    save.addCategory(Intent.CATEGORY_OPENABLE);
                    save.setType("application/zip");
                    save.putExtra(Intent.EXTRA_TITLE, SaveArchive.exportName(card.name, new Date()));
                    startPicker(save, REQ_EXPORT);
                })
                .setNegativeButton("Cancel", null).show();
    }

    private void writeExport(final Uri uri) {
        final List<String> slots = exportSlots;
        final String id = exportCard;
        if (slots == null || id == null) return;
        busy = true;
        new Thread(() -> {
            String message;
            try (OutputStream out = getContentResolver().openOutputStream(uri)) {
                if (out == null) throw new IOException("the destination could not be opened");
                final int n = SaveArchive.export(cards.mc0(id), slots, out);
                message = slots.size() + (slots.size() == 1 ? " save (" : " saves (") + n + " files) written to " + shown(uri)
                        + ".\n\nKeep the zip somewhere safe. To use it again, choose Import save and pick it.";
            } catch (IOException | RuntimeException e) {
                Log.w(TAG, "save export failed", e);
                message = "The saves could not be exported: " + e.getMessage();
            }
            final String text = message;
            runOnUiThread(() -> {
                busy = false;
                new AlertDialog.Builder(this).setTitle("Export").setMessage(text).setPositiveButton("OK", null).show();
            });
        }, "save-export").start();
    }

    private String shown(Uri uri) {
        final String last = uri.getLastPathSegment();
        return last == null ? "the file you chose" : last.substring(last.lastIndexOf('/') + 1);
    }
}
