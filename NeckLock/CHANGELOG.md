# NeckLock — Changelog

Short summaries of each update. Newest first.

## 1.88
- Charging and running-animal aim shifts now apply only on horseback; on foot it stays on the head.
- Separate horseback height offsets: HorseAimHeightOffsetCm, HorseAnimalAimHeightOffsetCm.

## 1.87
- From horseback, small animals are aimed at the middle of the body: their head is smaller than the gun's spread in the saddle. Setting SmallAnimalBodyOnHorseback.

## 1.86
- No body-part steps on horseback: steering from the saddle read as flicks and hopped the aim between shoulders. Setting StepOnHorseback.

## 1.85
- Horseback: follow-through eases off for close targets and when aiming steeply down, so the aim no longer runs ahead of animals below you.

## 1.84
- ExactAim no longer applies on horseback: the raw head point shook the camera and trailed 1.5-2 m to the side at a gallop.

## 1.83
- ExactAim leaves flying birds, snakes and small animals on their own tuning (bird lead, small-animal smoothing, snake handling).

## 1.82
- New ExactAim setting: aims at exactly where the target point is this frame, with no lead, no smoothing lag and no up/down correction.

## 1.81
- Fixed: horseback bounce cancel made the aim run off sideways when the horse slowed or turned. It now cancels only the up-down stride rocking, at a trot or faster (default 40%).

## 1.80
- Horseback: cancels the camera rocking from the horse's stride as it happens (HorseBobCancelPercent).
- Horseback: steady zone, no small twitchy corrections near the aim point (HorseSteadyZoneCm).
- Horseback: squeezing the controller trigger pulls the crosshair fully onto the target before the shot (HorseTriggerSqueezeAssist).

## 1.79
- Running animals (over 7 m/s) are aimed between neck and chest instead of the bobbing head. Settings FastAnimalAimPercent, FastAnimalSpeed.
- No body-part steps while the target is running, so tracking it with the stick doesn't move the aim.

## 1.78
- Dead Eye: first lock goes to an enemy, then you can switch to anyone. Dead Eye is also detected from the draining meter (the game flag alone missed it).

## 1.77
- Focus without a weapon no longer shakes: once the game's own focus has the target, NeckLock stops pulling the camera.

## 1.76
- Focus without a weapon: aiming empty-handed follows any person or animal you look at, to study pelts or watch people. The game's own prompts stay. Setting FocusWithoutWeapon.

## 1.75
- In Dead Eye, locks on to anything you point at: calm people, any animal, horses. Nearest the crosshair wins, no priorities. Setting DeadEyeAnyTarget.

## 1.74
- Animals charging you up close (cougar, wolf, bear) are aimed at the neck/chest with no delay, instead of the bobbing head. Settings ChargingAnimalAimPercent, ChargingAnimalDistance.

## 1.73
- Bows are free aim now (no lock). New setting LockWithBow=1 turns it back on.

## 1.72
- Target choice: after you take down an animal, NeckLock prefers another of the same kind in your sights. The gun's kick no longer switches you to a different animal, and the crosshair has to rest on a new target for a quarter second before it switches.

## 1.71
- New option StickStepsHitboxes: a quick flick of the look stick moves the aim to the next body part (people: chest, neck, head, either shoulder; animals: body, upper body, neck, head) instead of free-aiming. Holding the stick still free-aims. Off by default.

## 1.70
- Horseback: the aim keeps pace with running animals again (1.68 had weakened the keep-pace part along with the pull, so the aim trailed by 40-70 cm at speed).

## 1.69
- New horseback option for animals: aim at the upper middle of the body instead of the head (HorsebackAnimalAimPercent), and keep any stick adjustment for the whole lock (HorsebackKeepAdjustment). Both off by default.

## 1.68
- Horseback: the aim no longer circles the target. Steering is now gently weakened instead of smoothed (smoothing added delay, which made the aim orbit), and weakens more the faster you ride.

## 1.67
- Horseback: steering smooths more the faster the horse goes (replaced by 1.68).

## 1.66
- Big game up close: the aim catches up with head movements faster under 30 m (head settle eases from 350 ms down to about a third at 10 m).

## 1.65
- Log only: each shot's error is now measured just before the gun kicks, so shots no longer look 20-50 cm high in the log.

## 1.64
- Rapid fire: after the kick, full-strength pull-back now lasts until the aim is within ~15 cm (1.63 eased off too early, so follow-up shots went high).

## 1.63
- Rapid fire at range: after the gun kicks, the aim eases back onto the target instead of overshooting and bouncing up and down between shots.

## 1.62
- Log only: each lock also records how fast your horse was turning, to check whether horse turns drag the aim off big game.

## 1.61
- Log only: each lock now records which way the target was crossing your view and how fast you were moving, to track down the sideways misses on running animals from horseback.

## 1.60
- Animals running at you: the aim no longer sits above their head (the 1.58 lead cap was holding it behind them).
- Bow: shots are logged when the arrow is released, not when you start drawing.

## 1.59
- Big game: the aim follows the animal's body and eases onto the head, so grazing and head turns no longer bounce the crosshair (AnimalHeadSettleMs, default 350; 0 = old behaviour).

## 1.58
- Running animals that zig-zag (boars): the aim no longer swings side to side trying to predict them (new AnimalMaxLeadCm, default 50).

## 1.57
- Snake head lock (SnakeAim=Head) no longer aims a few cm into the ground, and settles tighter on the head.

## 1.56
- Small animals (rabbits, squirrels): the aim settles right on the head instead of sitting 10-20 cm off it.

## 1.55
- Animals up close (charging boars, wolves) are tracked more quickly, so the aim stops swinging behind them.

## 1.54
- Sitting still on your horse, the aim now holds as firmly as on foot (it was drifting about a metre off standing animals).

## 1.53
- Mix aim (people): the spot now moves only after you stop shooting for a second, never between quick shots.

## 1.52
- Steadier aim on animals from horseback: their stride no longer shakes the crosshair.
- Mix aim (people) keeps the same spot during rapid fire instead of jumping between head and shoulders.
- Snappier tracking on birds.

## 1.51
- From horseback, animals on the ground are led by your own movement, so shots no longer trail to one side.

## 1.50
- Birds in flight are aimed at the body (a songbird's head is about 2 cm).
- Snappier tracking on birds, and a little more lead on them from horseback.

## 1.49
- Quicker tracking on small animals (rabbits, squirrels), so the aim doesn't trail behind them when they zig-zag.

## 1.48
- New AimAt=Mix for people: head, neck or a shoulder, a new spot after every shot (now the default).
- Small animals back to head shots - a clean head shot with the right weapon is what gives a perfect pelt.

## 1.47
- Small animals on the ground (rabbits, squirrels…) are aimed at the body, a much bigger target when they dart about. Big game keeps head shots.

## 1.46
- Switch targets with the aim stick: steer well off your target and let go, and it locks what you're now pointing at. Small pushes still fine-adjust.
- Stick adjusting now works on horseback too.

## 1.45
- Narrower lock-on circle (12°), so it takes what you're actually pointing at.
- Bigger game first: a distant deer wins over a sparrow or crow near the crosshair.

## 1.44
- Longer recovery from gun kick between quick shots (follow-ups were landing high).
- Bows: much less aim-high for arrow drop (it was aiming ~90 cm over a target at 26 m).
- Controller on/off is now LB + RB held together for 1 second (adjustable), so it can't be switched by accident.

## 1.43
- Never locks onto fish.
- If a snake is under your crosshair, NeckLock lets go so the game's own aim can take it.

## 1.42
- Birds on foot: no more aiming ahead of them (rifle shots arrive instantly, so the lead made shots land in front of small birds).
- The shot log now records whether you used a bow or a gun, and the camera angle, to help tune bird shots.

## 1.41
- Steadier aim on horseback: no more swinging in arcs around the target.

## 1.40
- In a gunfight, it leaves harmless animals alone and stays on the people shooting at you.

## 1.39
- Steadier aim on animals from horseback — no more bouncing around the head.
- When you let go of a lock, the camera eases back up instead of staying pointed at the ground.

## 1.38
- Locks onto armed enemies far away, before they start shooting.
- Range raised to 150 m.

## 1.37
- Anything attacking you — person or animal — is top priority; whichever is nearest your crosshair wins.

## 1.36
- Charging animals (bears, wolves, cougars) take priority over harmless ones nearby.

## 1.35
- Leads flying birds a little on foot, so shots don't land behind the head.

## 1.34
- Never locks onto horses, mules or donkeys (wagon teams, loose horses).

## 1.33
- Recognizes mission enemies (e.g. O'Driscolls) as hostile.
- Hostile people take over from an animal you're locked on.

## 1.32
- Leads flying birds from horseback, so shots don't trail behind them.

## 1.31
- People before animals: attackers first, then hostile people, then animals.

## 1.30
- Small animals (muskrats, rabbits, squirrels…) are aimed straight at the head.

## 1.27 – 1.29
- Shows the animal's name and pelt quality (Poor / Good / Perfect) while locked on.

## 1.26
- Pulls back from gun kick right after a shot, so follow-up shots don't go over their head.
- Tighter aim on distant animals.

## 1.25
- Never locks onto your own horse, or a horse whose rider was just shot.

## 1.24
- Updates load while the game is running — no restart needed.

## 1.23
- Records each shot to the log so the aim can be tuned from real play.

## 1.22
- Flying bird mode: quick, direct aim on birds in the air.
- Ignores unarmed people (e.g. a prisoner in chains you need to shoot free).

## 1.11 – 1.21
- Leads moving targets, on foot and on horseback.
- Fixed aim drifting up-right and shaking on horseback.
- Fixed aim sitting under targets when you're up high.
- Nudge: flick the stick to adjust the aim; it returns to the lock shortly after.
- Snakes left to the game's own aim.
- No longer interferes with fist fights or grappling.
- Animals aimed at the head, people at the neck.
- Only locks onto hostile people; normal game aim everywhere else.
