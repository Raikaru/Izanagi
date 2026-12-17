# Android

Izanagi runs on Android using an SDL3 activity and a native `libmain.so`.
The phone build uses `arm64-v8a`; the build also supports emulator ABIs. You
need your own USA game disc image to play. No game data is included in the APK.

## Build

The Android image contains the SDK, NDK and Gradle. From the repository root,
with Docker installed and the `decomp` submodule initialized:

```sh
docker build -t p4pc-android ci/android
docker run --rm -v "$PWD:/lane/src" -v "$PWD/build/android-out:/lane/out" -v p4pc-android-cache:/android-cache \
  -e P4PC_ANDROID_ABI=arm64-v8a -e P4PC_ANDROID_BUILD=debug \
  -e P4PC_ANDROID_VERSION_NAME="$(git describe --tags --always)" -e P4PC_ANDROID_VERSION_CODE="$(git rev-list --count HEAD)" \
  p4pc-android sh /lane/src/tools/android_ci_run.sh
```

The output directory receives the APK and an unstripped native library for
symbolizing crashes. `P4PC_ANDROID_ABI` accepts `x86`, `x86_64` or `arm64-v8a`.
For release packages and signing, see [release packaging](platform/packaging.md).

## Install and play

Install the APK on your device, launch it and choose your disc image with the
system document picker. The app retains permission to access the selected image.
The launcher can also select the game's executable; when omitted, the app obtains
it from the disc image. Keep the image available: the game reads it while playing.
See [Bring your own ISO](bring_your_own_iso.md).

Debug and release builds have separate application IDs and storage. Saves and
settings are kept in app storage, not in the APK. Back up your saves before
uninstalling. Use the on-screen controls or a supported controller; display,
audio and input options are available from the game's Config screen.

**On-screen controls.** The touch pad is shown whenever no real game controller is in use. With a Bluetooth or USB controller connected it hides after your first button
press and comes back at the next touch of the screen. To choose yourself, tap **Touch controls** in the launcher or open Config (the **CONFIG** pill on the pad, or hold two fingers on
the screen for a second) and change **Touch controls**: *Auto*, *Always show* or *Hidden* (`touch_pad` under `[input]` in `p4pc.ini`, [settings](platform/settings.md)). **Edit touch layout** in
Config moves, resizes and hides individual controls. If the pad is missing, export the logs from the launcher: the boot log's `p4pc touchpad:` lines list the phone's input devices.

## Memory cards, importing and exporting saves

The launcher's **Memory cards: choose, import, export** screen is where saves are managed; nothing there needs a storage permission, because the system's own file picker does
the access, and you never have to find the app's private folder.

- **Memory cards.** A card is a whole set of 16 save slots. **Memory card 1** is the one every earlier version used (`files/saves`: an update changes nothing, your saves are
  already on it). **New memory card** makes another, so a fresh run and an old save never mix: tap a card to make it **ACTIVE**, and the game starts with it (the launcher's
  status line says which). **Rename** and **Delete** act on the active card; deleting asks first and names how many saves go with it, and Memory card 1 is never deleted.
  Switching cards takes effect at the next **Start**, because the game opens its card when it boots.
- **Import save...** asks which card the save goes on (the active one, or a new one), then opens the picker: **Choose file(s)** (a `.psv`, `.psu`, `.max`, `.cbs`, `.sps`, `.xps` or
  PCSX2 `.ps2` image; several at once; or a `.zip` of them) or **Choose folder** (a PCSX2 folder card, or one `BASLUS-21782SaveN` folder). The picks are copied into the app's cache,
  checked and imported by the game's own importer (the same code as `p4pc --import-save`, [saves](platform/saves_memcard.md#importing-ps2-saves): it recognises the format by content, checks sizes, names
  and checksums, accepts only NTSC-U Persona 4 saves, never overwrites a slot in use and writes through the journaled save transaction), and a dialog says which slots arrived (as LOAD GAME
  numbers them) or why a file was refused. The card that received a save becomes active; a new card that received nothing is not kept. The cache copy is deleted afterwards.
- **Export...** lists the active card's saves (all ticked), then asks where to put one zip (the picker's save dialog: Downloads, a cloud folder). The zip holds `BASLUS-21782SaveN/` folders with every
  file of each save, the layout of a PCSX2 folder card and of what Import reads: import it on another phone, or unzip it on a PC and use `p4pc --import-save` or copy the folders into a PCSX2 folder card.
- The in-game **Config > Import save** row still reads `Android/media/org.p4pc.game/files/import` (for files copied there with a computer); the launcher screen is the easier way.

Code: `SaveCards.java` (the cards: `files/saves`, `files/cards/<id>/`, names in `files/cards/index.txt`, the active card in `files/cards/active`), `SaveArchive.java` (the export zip and the checks on an
imported one: no path outside its folder, at most 512 files and 64 MB), `SaveImporter.java` (what goes to the importer and the result text), `SaveNative.java` and `android_main.c`
(`nativeImport`, the JNI call into `libmain.so` as for mod checks), `P4CardsActivity.java` (the screen) and `P4Activity.java` (the active card becomes `P4PC_SAVE_DIR`; a test launch's own `env=P4PC_SAVE_DIR=...`
still wins). The Java logic runs on a host JDK in `tests/SaveCardsTest.java` (with `android_pad_layout`); the importer itself is covered by `save_import_formats` and, on a phone, by the witness in
[saves](platform/saves_memcard.md).

## Mods

The APK carries the bundled mods (the committed `mods/` tree, as assets). The first start after an install or
update unpacks them, read-only, to `files/bundled-mods` in the app's storage, and the game lists them in
CONFIG > MODS beside your own. The launcher's **Import mod (.zip)** and **Mods: import, update, remove** buttons
install, update and remove mods of your own through the system file picker, after the game's own package parser has
checked them; see [installing mods on Android](modding/start/install.md#android). The Luau runtime is compiled into
`libmain.so` for every ABI, so mods run on a phone exactly as on the desktop: they use no files or libraries beyond
their own folder, and the only per-device limits are the game's [memory budgets](modding/budgets.md).

## Implementation

The Gradle project and Java activity are in `android/`; native entry and JNI glue
are in `src/platform/android/`. `ci/android/build_deps.sh` builds SDL3 and FFmpeg
for the selected ABI. Android uses position-independent native code and the
Storage Access Framework to access the selected disc image. Log output goes to
logcat under the `p4pc` tag and to the app's `files/boot.log`; the run before is kept as
`boot.prev.log` (`boot.unclean.log` when it did not end by itself). The launcher's
**Export logs** button saves the logs, the settings without paths and the device facts as
one zip through the system file dialog (`LogExport.java`, `LogBundle.java`); **Export screenshots (to share)**
saves the game's screenshots as one zip the same way (F8 on a hardware keyboard, or your bound gamepad combo;
the PNGs are in the app's `screenshots/` folder beside `p4pc.ini`, see [Screenshots](platform/diagnostics.md#screenshots),
`ScreenshotExport.java`); after a native crash the launcher shows a **Save crash report** banner (not a dialog) that
saves the same zip, with a hint to attach it to a GitHub issue and a button to the Downloads folder. The launcher also checks GitHub Releases for a newer version about once a
day (`UpdateCheck.java`; **Check for updates once a day** turns it off; there is no store to update the app): the app's only network use, which needs the `INTERNET` permission,
sends no identifier, and ends with the launcher. [diagnostics](platform/diagnostics.md) lists what the logs hold and has the [privacy note](platform/diagnostics.md#privacy).
