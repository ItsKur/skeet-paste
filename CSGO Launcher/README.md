# Legacy CS:GO Launcher

Run `CSGOLauncher.exe`. It automatically finds legacy `csgo.exe` beside the launcher or in installed Steam libraries, including custom library locations, without manual setup. Nothing starts until you click **Load**, which launches the game and loads the DLL. Launch and load progress is written to `loader.log`, not the status panel. A valid manually saved path takes priority; stale paths are rediscovered. If no legacy installation is found, click **Load** or the game entry to select one. **Load** retries manually; a matching running executable is not started twice.

For a standalone legacy Steam app, the launcher reads the matching installed app manifest and launches that app through Steam so Steam initializes the game correctly. It never uses Steam app 730 as a fallback, since that launches CS2. Unmanaged copies are launched directly.

The interface is custom-drawn at the reference image's 520 x 398 size: borderless frame, textured background, thin gradient accent, inset panels, and the same two-button layout. The game icon and texture are cropped from the user-supplied reference. Status messages reflect actual local launcher state, not fabricated accounts or subscriptions. Drag the outer border to move; **Exit** or Escape closes. Ctrl+O changes the game location.

This is a game launcher only, not a DLL injector. It does not download a game, change Steam branches, start CS2, or add launch flags. Keep Steam running if your legacy installation requires it. The launcher cannot make a missing or incompatible legacy installation work.

The saved path is in `%LOCALAPPDATA%\LegacyCSGOLauncher\game-path.txt`. Choose a new executable by clicking the game entry (or pressing Ctrl+O), or delete that file to reset.

Build and run the isolated tests:

    powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Test

Requires Windows with .NET Framework 4.x. No third-party packages or administrator privileges are needed. The build uses the installed .NET Framework compiler. Tests compile a harmless `csgo.exe` fixture in the Hermes scratch directory; they do not launch a real game or modify your saved game path.
