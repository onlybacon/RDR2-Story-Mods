# Horse Autopilot — GaryG's Preset

A settings preset for **Horse Autopilot v1.3.1** (Nexus Mods, mod 11478). The mod itself is not included — download it from its Nexus page:
https://www.nexusmods.com/reddeadredemption2/mods/11478

This preset makes the autopilot ride smoother and more confidently: it looks further ahead, steers more gently, slows properly for corners, sees traffic earlier, and goes around riders, wagons and crowds at speed instead of braking or following them.

## Install
1. Install Horse Autopilot v1.3.1 from Nexus as normal (needs ScriptHook RDR2).
2. Back up your own `HorseAutopilot.ini` in the game folder.
3. Copy this `HorseAutopilot.ini` into the game folder, replacing it.

## What's changed from the defaults

| Setting | Default | Preset | Effect |
|---|---|---|---|
| **[Steer]** LookAheadFeet | 50 | 75 | Looks further down the road; smoother turns |
| SteerGain | 1.5 | 1.2 | Gentler steering, less weaving |
| PivotAngle | 70 | 110 | Takes sharper turns before stopping to turn around |
| CornerAngle | 70 | 55 | Slows for gentler bends too |
| CornerMph | 29 | 22 | Slower through corners |
| CriticalMph | 25 | 20 | Slower through sharp corners |
| **[Avoid]** ReactSeconds | 2.5 | 4 | Spots riders and wagons sooner |
| BrakeSeconds | 1.3 | 0.8 | Brakes later and less often |
| PassMarginFeet | 1.5 | 3 | More room when passing |
| OncomingPace | 60 | 100 | Keeps full speed past oncoming traffic |
| CrowdCaution | true | false | Doesn't slow down near groups of people |
| FollowSlowTraffic | true | false | Overtakes slow riders instead of following them |
| **[Steer]** RideDownEnemies | true | false | Stays on the road in a fight instead of riding at enemies |
| AimSteering | Horse | Gentle | Aiming barely steers the horse, so it keeps to the trail |

Everything else is the mod's default, including the keys (0 on keyboard, hold L3 on controller).

## Credits
Horse Autopilot is by its original author on Nexus Mods — all credit for the mod goes to them. This is only a settings file.
