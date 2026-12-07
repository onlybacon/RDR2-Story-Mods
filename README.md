# RDR2 Story Mode Mods

Small ScriptHookRDR2 mods for **Red Dead Redemption 2 story mode**, built to run on Linux/Proton as well as Windows.
Written with the help of Claude (Anthropic); designed and tested by me.

> **Story mode only.** Don't use mods in Red Dead Online.

| Folder | What it is |
|---|---|
| [NeckLock](NeckLock/) | Aim assist: locks onto the neck of hostile people and the head of animals, with smart target priority ([own repo](https://github.com/onlybacon/RDR2-Neck-Lock)) |
| [AutoHealthCure](AutoHealthCure/) | Automatically uses your best health cure, stamina tonic (bitters) or snake oil when a bar runs low, with miracle tonics as backup |
| [KnockoutNotDeath](KnockoutNotDeath/) | Black out instead of dying: lose some cash, wake up with some health, keep what's on your horse |
| [SlowTime](SlowTime/) | Makes the in-game clock run slower (half speed by default), F2 to switch |
| [ModManager](ModManager/) | `rdr2-mods`: one command to switch the game folder between modded story mode and a clean folder for Red Dead Online (Linux) |
| [HorseAutopilot-Preset](HorseAutopilot-Preset/) | My settings for *Horse Autopilot* by another author (the mod itself is on Nexus) |

## Requirements

- [Script Hook RDR2](http://www.dev-c.com/rdr2/scripthookrdr2/) by Alexander Blade
- An ASI loader (`version.dll` or `dinput8.dll` from Ultimate ASI Loader)

**Linux / Proton:** add to the game's Steam launch options:
```
WINEDLLOVERRIDES="dinput8,version,ScriptHookRDR2=n,b" %command%
```

## Install

Copy a mod's `.asi` and `.ini` into the game folder (next to `RDR2.exe`). Each mod writes a `.log` there when it loads. Settings are explained inside each `.ini`.

## NeckLock

Aim assist for guns and bows. Hold aim and the camera settles onto the neck of a hostile person or the head of an animal nearest your crosshair. Attackers (people or charging animals) come first, then hostile people, then animals; it never targets horses. Install `NeckLock.asi` **and** `NeckLockCore.dll` (or `NeckLock-single.asi` on its own if your ScriptHook can't run the two-file version). Full details and the changelog are in [NeckLock/CHANGELOG.md](NeckLock/CHANGELOG.md) and the [NeckLock repo](https://github.com/onlybacon/RDR2-Neck-Lock).

## AutoHealthCure

- **Health:** uses a health cure at 40% health (Special → Potent → regular → opened), restores health and boosts the core.
- **Stamina:** uses a stamina tonic at 15% stamina.
- **Dead Eye:** uses a snake oil at 15% Dead Eye, during fights.
- **Miracle tonic fallback:** when a bar's own items run out, a miracle tonic is used instead (it refills all three).
- Cooldowns between uses; on-screen "… used (N left)" message.
- The game's internal item names differ from what's on screen, so the log lists how many of each name it finds — use it to correct the `Items=` lists.

## KnockoutNotDeath

When Arthur or John is about to die, the screen fades out instead, a share of your cash is taken, and you wake up with some health. Because the game's death never runs, pelts and carcasses on your horse stay put. Damage that kills in a single frame (long falls, explosions) can still be a normal death; each case is logged.

## SlowTime

The game normally runs one in-game minute every 2 real seconds (a day is about 48 minutes). SlowTime sets that to 4 seconds, so days last about 96 minutes. Change `MillisecondsPerGameMinute` in `SlowTime.ini`; F2 switches between slow and normal. It re-applies the setting every second, because the game can reset it after loading screens and cutscenes.

## ModManager (rdr2-mods)

A bash script for Linux (Steam/Proton). It records what a clean install looks like once, then moves every mod file out of the game folder — or back in — with one command, and checks nothing was left behind, so Red Dead Online sees a vanilla game. It also has `rdr2-mods unhang` for a game stuck loading. See [ModManager/README.md](ModManager/README.md).

## Building from source

Each mod is one freestanding C++ file (no C runtime, no ScriptHook SDK). On Linux:
```bash
# Arch: sudo pacman -S --needed clang lld llvm
cd <Mod>/src && ./build.sh
```
Native hashes come from the [alloc8or RDR3 native database](https://alloc8or.re/rdr3/nativedb/).

## License

NeckLock, AutoHealthCure, KnockoutNotDeath, SlowTime and rdr2-mods are free software under the **GNU General Public License v3.0** — see [LICENSE](LICENSE).
The Horse Autopilot preset is only a settings file; all credit for Horse Autopilot goes to its author.
