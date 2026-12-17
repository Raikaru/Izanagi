package org.p4pc.game;

import android.app.Activity;
import android.app.DownloadManager;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
/**
 * Setup screen: the user picks the disc image (and, optionally, the game executable) through the Storage Access Framework document
 * picker. The grants are persisted, so the next launch starts without asking. Nothing is copied; the game reads the picked documents
 * through descriptors (P4Activity). A launch with an `iso` extra (tests) skips this screen and forwards its extras to the game.
 *
 * Two notices live here, never in the game and never as a dialog: after a native crash a banner offers the crash report (the same zip as "Export logs"),
 * and the update line says when a newer release exists on GitHub (UpdateCheck.java: at most once a day, off with its box, no telemetry).
 */
public class P4Launcher extends Activity {
    private static final int REQ_ISO = 1;
    private static final int REQ_ELF = 2;
    private static final int REQ_LOGS = 3;
    private static final int REQ_SHOTS = 4;
    private static final String PREFS = "p4pc";

    private SharedPreferences prefs;
    private TextView status;
    private Button start;
    private Button touchPad;
    private LinearLayout crashBanner;
    private TextView reportInfo;
    private Button openDownloads;
    private TextView updateText;
    private Button updateOpen;
    private CheckBox updateBox;
    private UpdateCheck update;

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        prefs = getSharedPreferences(PREFS, MODE_PRIVATE);

        final Intent in = getIntent();
        if (in.hasExtra("iso")) {
            launch(in.getStringExtra("iso"), in.getStringExtra("elf"), in);
            return;
        }

        final LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        col.setGravity(Gravity.CENTER);
        col.setPadding(48, 48, 48, 48);
        col.addView(buildCrashBanner());
        final TextView title = new TextView(this);
        title.setText("Persona 4");
        title.setTextSize(28);
        col.addView(title);
        status = new TextView(this);
        status.setPadding(0, 32, 0, 32);
        col.addView(status);
        col.addView(button("Choose disc image (.iso)", REQ_ISO));
        col.addView(button("Choose SLUS_217.82 (optional)", REQ_ELF));
        start = new Button(this);
        start.setText("Start");
        start.setOnClickListener(v -> launch(prefs.getString("iso", null), prefs.getString("elf", null), getIntent()));
        col.addView(start);
        touchPad = new Button(this);
        touchPad.setOnClickListener(v -> cycleTouchPad());
        col.addView(touchPad);
        final TextView touchPadHelp = new TextView(this);
        touchPadHelp.setText("Auto shows the on-screen pad and hides it only while a game controller is in use. In the game, the same setting is in Config, "
                + "and two fingers held on the screen for a second open Config even when the pad is hidden.");
        touchPadHelp.setTextSize(12);
        col.addView(touchPadHelp);
        final Button cardsButton = new Button(this);
        cardsButton.setText("Memory cards: choose, import, export");
        cardsButton.setOnClickListener(v -> startActivity(new Intent(this, P4CardsActivity.class)));
        col.addView(cardsButton);
        final Button importMod = new Button(this);
        importMod.setText("Import mod (.zip)");
        importMod.setOnClickListener(v -> startActivity(new Intent(this, P4ModsActivity.class).putExtra("import", "zip")));
        col.addView(importMod);
        final Button mods = new Button(this);
        mods.setText("Mods: import, update, remove");
        mods.setOnClickListener(v -> startActivity(new Intent(this, P4ModsActivity.class)));
        col.addView(mods);
        final Button logs = new Button(this);
        logs.setText("Export logs (for a bug report)");
        logs.setOnClickListener(v -> exportLogs());
        col.addView(logs);
        final Button shots = new Button(this);
        shots.setText("Export screenshots (to share)");
        shots.setOnClickListener(v -> exportScreenshots());
        col.addView(shots);
        reportInfo = new TextView(this);
        reportInfo.setVisibility(View.GONE);
        col.addView(reportInfo);
        openDownloads = new Button(this);
        openDownloads.setText("Open Downloads folder");
        openDownloads.setVisibility(View.GONE);
        openDownloads.setOnClickListener(v -> openDownloadsFolder());
        col.addView(openDownloads);
        buildUpdateSection(col);
        // the buttons do not fit a phone held sideways: the screen scrolls
        final android.widget.ScrollView scroll = new android.widget.ScrollView(this);
        scroll.setFillViewport(true);
        scroll.addView(col);
        setContentView(scroll);
        refresh();
        refreshTouchPad();
        refreshCrashBanner();
        startUpdateCheck();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (status != null) { refresh(); refreshTouchPad(); } // the memory card may have been changed on the Memory cards screen
    }

    @Override
    protected void onDestroy() {
        if (update != null) update.cancel(); // the player left, or pressed Start: no request is left running
        super.onDestroy();
    }

    // ---- the crash notice: a banner in the launcher, not a dialog ----

    /** The time of the last native crash report, or 0: the notice is pending while it is newer than the one the player saved or dismissed. */
    private long crashStamp() {
        final File crash = new File(getFilesDir(), "p4pc-crash.log");
        return crash.length() > 0 ? crash.lastModified() : 0;
    }

    private LinearLayout buildCrashBanner() {
        crashBanner = new LinearLayout(this);
        crashBanner.setOrientation(LinearLayout.VERTICAL);
        crashBanner.setPadding(0, 0, 0, 32);
        final TextView text = new TextView(this);
        text.setText("The last run stopped unexpectedly. Save a crash report (the logs, your settings without any path, and your device facts; never saves "
                + "or the disc image) and attach it to an issue at github.com/Raikaru/Izanagi/issues.");
        crashBanner.addView(text);
        final Button save = new Button(this);
        save.setText("Save crash report");
        save.setOnClickListener(v -> exportLogs());
        crashBanner.addView(save);
        final Button dismiss = new Button(this);
        dismiss.setText("Dismiss");
        dismiss.setOnClickListener(v -> {
            prefs.edit().putLong("crashShown", crashStamp()).apply();
            refreshCrashBanner();
        });
        crashBanner.addView(dismiss);
        return crashBanner;
    }

    private void refreshCrashBanner() {
        final long stamp = crashStamp();
        crashBanner.setVisibility(stamp != 0 && prefs.getLong("crashShown", 0) != stamp ? View.VISIBLE : View.GONE);
    }

    private void openDownloadsFolder() {
        try {
            startActivity(new Intent(DownloadManager.ACTION_VIEW_DOWNLOADS).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        } catch (RuntimeException e) {
            Toast.makeText(this, "Open your file manager and look in Downloads (or where you saved it).", Toast.LENGTH_LONG).show();
        }
    }

    // ---- the update line ----

    private void buildUpdateSection(LinearLayout col) {
        updateText = new TextView(this);
        updateText.setPadding(0, 32, 0, 0);
        col.addView(updateText);
        updateOpen = new Button(this);
        updateOpen.setText("Open release page");
        updateOpen.setOnClickListener(v -> {
            final UpdateCheck.Status s = update.status();
            try {
                startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(s.url)));
            } catch (ActivityNotFoundException e) {
                Toast.makeText(this, "No browser found. See " + s.url, Toast.LENGTH_LONG).show();
            }
        });
        col.addView(updateOpen);
        final Button now = new Button(this);
        now.setText("Check for updates now");
        now.setOnClickListener(v -> {
            if (!update.checkNow()) Toast.makeText(this, "Cannot check now.", Toast.LENGTH_SHORT).show();
            refreshUpdate();
        });
        col.addView(now);
        updateBox = new CheckBox(this);
        updateBox.setText("Check for updates once a day");
        updateBox.setOnCheckedChangeListener((box, on) -> {
            if (update == null || on == prefs.getBoolean("updateCheck", true)) return;
            prefs.edit().putBoolean("updateCheck", on).apply();
            if (on) update.startIfDue();
            refreshUpdate();
        });
        col.addView(updateBox);
        final TextView privacy = new TextView(this);
        privacy.setText("The check sends one request to api.github.com about once a day, with no identifier of you or your device, and nothing else is "
                + "ever sent. Turn it off here and the app never connects.");
        privacy.setTextSize(12);
        col.addView(privacy);
    }

    private void startUpdateCheck() {
        String version = null;
        try {
            version = getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (Exception e) {
            // unknown: no check
        }
        update = new UpdateCheck(new PrefsStore(), new UpdateCheck.HttpFetcher(), System::currentTimeMillis, version);
        update.setOnChange(() -> runOnUiThread(this::refreshUpdate));
        update.startIfDue();
        refreshUpdate();
    }

    private void refreshUpdate() {
        final UpdateCheck.Status s = update.status();
        updateText.setText(update.versionKnown() ? UpdateCheck.describe(s) : "This build has no release number, so it does not check for updates.");
        updateOpen.setVisibility(s.available ? View.VISIBLE : View.GONE);
        if (updateBox.isChecked() != s.enabled) updateBox.setChecked(s.enabled);
    }

    /** The cached answer and the setting live in the app's preferences. */
    private final class PrefsStore implements UpdateCheck.Store {
        @Override
        public UpdateCheck.State load() {
            final UpdateCheck.State s = new UpdateCheck.State();
            s.checkedMs = prefs.getLong("updateChecked", 0);
            s.answered = prefs.getBoolean("updateAnswered", false);
            s.latest = prefs.getString("updateLatest", "");
            return s;
        }

        @Override
        public void save(UpdateCheck.State s) {
            prefs.edit().putLong("updateChecked", s.checkedMs).putBoolean("updateAnswered", s.answered).putString("updateLatest", s.latest).apply();
        }

        @Override
        public boolean enabled() {
            return prefs.getBoolean("updateCheck", true);
        }

        @Override
        public void setEnabled(boolean on) {
            prefs.edit().putBoolean("updateCheck", on).apply();
        }
    }

    private Button button(String label, int req) {
        final Button btn = new Button(this);
        btn.setText(label);
        btn.setOnClickListener(v -> {
            final Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            pick.addCategory(Intent.CATEGORY_OPENABLE);
            pick.setType("*/*");
            pick.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
            startActivityForResult(pick, req);
        });
        return btn;
    }

    @Override
    protected void onActivityResult(int req, int result, Intent data) {
        super.onActivityResult(req, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) {
            return;
        }
        final Uri uri = data.getData();
        if (req == REQ_LOGS) {
            writeLogs(uri);
            return;
        }
        if (req == REQ_SHOTS) {
            writeScreenshots(uri);
            return;
        }
        getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        prefs.edit().putString(req == REQ_ISO ? "iso" : "elf", uri.toString()).apply();
        refresh();
    }

    /** Asks where to save the logs (the system file dialog, so the player can pick Downloads or a cloud folder), then writes the zip there. */
    private void exportLogs() {
        if (!LogExport.hasLogs(this)) {
            // the device facts are still worth sending
            Toast.makeText(this, "No game log yet: start the game once, then export.", Toast.LENGTH_LONG).show();
        }
        final Intent save = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        save.addCategory(Intent.CATEGORY_OPENABLE);
        save.setType("application/zip");
        save.putExtra(Intent.EXTRA_TITLE, LogExport.suggestedName());
        try {
            startActivityForResult(save, REQ_LOGS);
        } catch (RuntimeException e) {
            Toast.makeText(this, "No file manager is available to save the logs: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
    }

    /** Asks where to save the zip of the game's screenshots (system file dialog, like Export logs), then writes it there. */
    private void exportScreenshots() {
        if (!ScreenshotExport.has(this)) {
            Toast.makeText(this, "No screenshots yet: in the game press F8 with a keyboard, or use your bound gamepad combo.", Toast.LENGTH_LONG).show();
        }
        final Intent save = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        save.addCategory(Intent.CATEGORY_OPENABLE);
        save.setType("application/zip");
        save.putExtra(Intent.EXTRA_TITLE, ScreenshotExport.suggestedName(new java.util.Date()));
        try {
            startActivityForResult(save, REQ_SHOTS);
        } catch (RuntimeException e) {
            Toast.makeText(this, "No file manager is available to save the screenshots: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
    }

    private void writeScreenshots(Uri uri) {
        try (java.io.OutputStream out = getContentResolver().openOutputStream(uri)) {
            if (out == null) throw new java.io.IOException("the file could not be opened");
            final java.util.List<String> names = ScreenshotExport.write(ScreenshotExport.folder(getFilesDir(), 0), out);
            Toast.makeText(this, "Saved " + names.size() + (names.size() == 1 ? " screenshot" : " screenshots") + ". Unzip to view or share them.", Toast.LENGTH_LONG).show();
            reportInfo.setText("Saved: " + uri.getLastPathSegment() + "\nUnzip it to view or share the screenshots. In the game: F8 or your bound gamepad combo.");
            reportInfo.setVisibility(View.VISIBLE);
            openDownloads.setVisibility(View.VISIBLE);
        } catch (Exception e) {
            Toast.makeText(this, "Could not save the screenshots: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
    }

    private void writeLogs(Uri uri) {
        try (java.io.OutputStream out = getContentResolver().openOutputStream(uri)) {
            if (out == null) throw new java.io.IOException("the file could not be opened");
            final java.util.List<String> names = LogExport.write(this, out);
            Toast.makeText(this, "Saved " + names.size() + " files. Attach the zip to your bug report.", Toast.LENGTH_LONG).show();
            // where it went, a way to its folder, and what to do with it; a saved crash report is a handled crash notice
            reportInfo.setText("Saved: " + uri.getLastPathSegment() + "\nAttach this zip to an issue at github.com/Raikaru/Izanagi/issues.");
            reportInfo.setVisibility(View.VISIBLE);
            openDownloads.setVisibility(View.VISIBLE);
            prefs.edit().putLong("crashShown", crashStamp()).apply();
            refreshCrashBanner();
        } catch (Exception e) {
            Toast.makeText(this, "Could not save the logs: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
    }

    private boolean readable(String uri) {
        if (uri == null) return false;
        try (ParcelFileDescriptor fd = getContentResolver().openFileDescriptor(Uri.parse(uri), "r")) {
            return fd != null;
        } catch (Exception e) {
            return false;
        }
    }

    private void refresh() {
        final boolean iso = readable(prefs.getString("iso", null));
        final boolean elf = readable(prefs.getString("elf", null));
        final SaveCards cards = new SaveCards(getFilesDir());
        final SaveCards.Card card = cards.active();
        final int saves = cards.saveCount(card.id);
        status.setText("Disc image: " + (iso ? "ready" : "not chosen") + "\nExecutable: " + (elf ? "ready" : "from the disc image")
                + "\nMemory card: " + card.name + " (" + (saves == 0 ? "no saves" : saves == 1 ? "1 save" : saves + " saves") + ")");
        start.setEnabled(iso);
    }

    // ---- the touch pad setting: [input] touch_pad in the game's own settings file, the same line the in-game Config row writes ----

    private File settingsFile() {
        return LogExport.findSettings(getFilesDir(), 0);
    }

    private String settingsText(File ini) {
        return ini == null ? "" : ModArchive.readText(ini);
    }

    private void refreshTouchPad() {
        final File ini = settingsFile();
        if (ini == null) {
            touchPad.setText("Touch controls: Auto (start the game once to change it)");
            return;
        }
        touchPad.setText("Touch controls: " + PadPolicy.label(PadPolicy.modeFromIni(settingsText(ini))) + " (tap to change)");
    }

    private void cycleTouchPad() {
        final File ini = settingsFile();
        if (ini == null) {
            Toast.makeText(this, "Start the game once first: the setting is kept in the game's settings file.", Toast.LENGTH_LONG).show();
            return;
        }
        try {
            final String before = settingsText(ini);
            if (before.isEmpty() && ini.length() > 0) throw new java.io.IOException("the settings file could not be read");
            final String after = PadPolicy.withMode(before, PadPolicy.next(PadPolicy.modeFromIni(before)));
            final File tmp = new File(ini.getParentFile(), "p4pc.ini.tmp");
            ModArchive.writeText(tmp, after);
            if (!tmp.renameTo(ini)) {
                tmp.delete();
                throw new java.io.IOException("the settings file could not be replaced");
            }
        } catch (java.io.IOException e) {
            Toast.makeText(this, "Could not save the setting: " + e.getMessage(), Toast.LENGTH_LONG).show();
        }
        refreshTouchPad();
    }

    private void launch(String iso, String elf, Intent from) {
        final Intent g = new Intent(this, P4Activity.class);
        if (from != null && from.getExtras() != null) {
            g.putExtras(from.getExtras());
        }
        g.putExtra("iso", iso);
        if (elf != null) g.putExtra("elf", elf);
        startActivity(g);
        finish();
    }
}
