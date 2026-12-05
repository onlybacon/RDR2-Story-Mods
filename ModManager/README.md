# rdr2-mods

A one-command switch between **modded Red Dead Redemption 2 story mode** and a **clean, vanilla game folder for Red Dead Online**, on Linux (Steam/Proton).

Mods aren't allowed in Red Dead Online, and with a dozen mods installed it's easy to forget a `.asi` or a loader DLL. `rdr2-mods` records what a clean install looks like once. After that it moves every extra file out of the game folder, or back in, with a single command, and checks that nothing was left behind.

## Features

- **`off`** moves every file that isn't part of the vanilla game into a stash, keeping folder paths. Then it verifies the game folder is clean, so it's safe for Red Dead Online.
- **`on`** puts all your mods back exactly where they were.
- **Instant:** the stash lives on the same drive as the game, so files are renamed, not copied. That's quick even with large mods.
- **Two safety checks:** a manifest of the real vanilla files, plus a list of known mod file names, such as `version.dll`, `dinput8.dll`, `ScriptHookRDR2.dll`, `*.asi`, ReShade and Lenny's Mod Loader.
- **`check`** exits with 0 when the folder is clean, so other scripts or launchers can refuse to start Online with mods present.
- **`unhang`:** game stuck on the loading screen? It works out whether the game is still loading or really hung, offers to close it and its launcher, and resets the Vulkan shader cache. Try this before verifying game files.
- **Finds your game automatically** in any Steam library (`libraryfolders.vdf`, including Flatpak Steam).
- **Dry run:** `--dry-run` shows exactly what would happen without changing anything.
- Refuses to run while the game is open, and uses a lock so two copies can't run at once.

## Requirements

- Linux with bash, GNU coreutils/findutils, `flock` (util-linux) and `pgrep` (procps). All are standard on most distros.
- Red Dead Redemption 2 installed through Steam.

## Installation

```bash
install -Dm755 rdr2-mods ~/.local/bin/rdr2-mods
```

Make sure `~/.local/bin` is on your `PATH`.

## First-time setup

1. In Steam, choose **Red Dead Redemption 2 > Properties > Installed Files > Verify integrity of game files**. This gives you a clean folder.
2. Before installing any mods, run:
   ```bash
   rdr2-mods init
   ```
   This records the vanilla file list.
3. Install your mods into the game folder as usual.

## Everyday use

```bash
rdr2-mods off      # before Red Dead Online: mods out, folder verified clean
rdr2-mods on       # back to modded story mode
rdr2-mods status   # current mode and what counts as a mod
rdr2-mods unhang   # game stuck loading? kill it and reset the shader cache
```

| Command | What it does |
|---|---|
| `init` | Record the vanilla file list. Run once, on a freshly verified install |
| `off` / `online` | Stash mods, then verify the folder is clean |
| `on` / `modded` | Restore mods from the stash |
| `status` | Show the mode, mod files in the game folder and files in the stash |
| `check` | Exit 0 if the folder is clean, 1 if mods are present |
| `update-manifest` | After a game update: verify files in Steam, switch to `off`, then re-record the vanilla list |
| `unhang` (`fix`) | Stuck-loading helper (see above) |

Add `--dry-run` (or `-n`) to any command to preview it.

**After a game update:** run `rdr2-mods off`, verify files in Steam, then `rdr2-mods update-manifest`. New files from the update are added to the vanilla list.

## Paths

| | Default | Override |
|---|---|---|
| Game folder | Found automatically in your Steam libraries | `RDR2_DIR=/path/to/Red Dead Redemption 2` |
| Stash | `rdr2-mods-stash` next to `steamapps` in the same library | `RDR2_STASH=/path` |
| Shader cache (for `unhang`) | The game's Proton prefix, `Documents/Rockstar Games/Red Dead Redemption 2/Settings` | `RDR2_SETTINGS=/path` |

Example: `RDR2_DIR="/games/SteamLibrary/steamapps/common/Red Dead Redemption 2" rdr2-mods status`

## Good to know

- **Mod log files** are rewritten on every launch, so duplicates are handled automatically and the newest copy wins.
- **Running mods:** for ASI/ScriptHook mods under Proton, the game usually needs this Steam launch option:
  ```
  WINEDLLOVERRIDES="dinput8,version,ScriptHookRDR2=n,b" %command%
  ```
  It's harmless when the game folder is vanilla, because the overrides only apply if those DLLs exist.
- **It only manages files** in the game folder. It doesn't change saves, settings or anything online.

## Disclaimer

Unofficial and not affiliated with Rockstar Games or Take-Two. It moves files, but always keep backups of mods you care about, and use it at your own risk.

## License

Free software under the **GNU General Public License v3.0** (GPL-3.0). See [LICENSE](LICENSE). You may use, study, change and share it for any purpose. Modified versions you share must also be GPL-3.0, with their source.
