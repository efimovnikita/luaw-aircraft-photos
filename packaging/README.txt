LUAW Aircraft Photos — Steam Companion App & GDExtension Proxy
===============================================================

Adds a compact Photo Trigger button and a non-modal, draggable Photo Window
with real-world aircraft photos and a concise Tech Summary to Line Up and Wait
(Godot 4.8) without modifying Line Up and Wait.exe.

Archive contents
----------------
  luaw-aircraft-photos.exe
  payload/libluawgeometry.windows.template_release.x86_64.dll
  payload/aircraft_photos/*.jpg          (68 baseline aircraft photos)
  payload/aircraft_photos/attribution.json
  README.txt

Quick start
-----------
1. Extract this entire ZIP to any folder (do NOT delete the payload/ folder).
2. Run luaw-aircraft-photos.exe.
   - It opens the Companion App UI in your default web browser.
   - It exits automatically about 7 seconds after you close the browser tab.
     Nothing stays running in the background or system tray while you play.
3. Verify the detected Line Up and Wait game folder (or pick it with Browse)
   and click "Install / Enable".
   - The original DLL is safely backed up as:
     libluawgeometry.windows.template_release.x86_64.orig.dll
   - The proxy DLL and all missing baseline photos + attribution.json are
     copied without overwriting any existing customized files.
4. Optionally open the Photo Manager to browse all 68 aircraft types, upload
   custom photos or Operator Overrides (<ICAO>_<OPERATOR>.<ext>), or click
   "Find Online" to fetch 3 landscape previews from Wikimedia Commons.
5. Close the browser tab and launch Line Up and Wait from Steam.

After a Steam game update
-------------------------
If Steam updates the game and overwrites the proxy DLL with a new original
file, open luaw-aircraft-photos.exe and click "Re-apply". The backup
(.orig.dll) is safely updated with the new original while your photos and
aircraft_photos.json settings are preserved.

To restore the original game files
----------------------------------
Open luaw-aircraft-photos.exe and click "Restore Original", or use:
Steam -> Properties -> Installed Files -> Verify integrity of game files.

Privacy
-------
- In-game proxy DLL (libluawgeometry.windows.template_release.x86_64.dll):
  100% offline. Makes zero network requests and has no telemetry.
- Companion App (luaw-aircraft-photos.exe):
  Listens strictly on 127.0.0.1. Contacts Wikimedia Commons ONLY when you
  explicitly click "Find Online" or choose a preview image to download.

Verification
------------
Check SHA256SUMS.txt on the GitHub Release page to verify archive and binary
integrity. Both binaries are built cleanly with MSVC x64 from public source
without UPX packing.
