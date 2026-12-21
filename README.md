# TFCam

A free camera overhaul for Skyrim SE / AE (SKSE plugin, no ESP): camera roll, an attached camera light, time freeze,
FOV control, screenshot keys, a cell-entry camera, and the Scene Camera below. Settings live on the SKSE Menu Framework
pages under **TFCam** and in `Data/SKSE/Plugins/TFCam.ini`, which TFCam creates on first launch (it is never part of
the download). The Nexus page text is in `nexus_description.txt`; build steps are in `BUILD.md`.

## Idle camera and Furniture camera (0.11.0, routines reworked in 0.11.1)

Page: **SKSE Menu Framework > TFCam > Idle and furniture**. Both drive TFCam's free camera and give it back with a short
blend.

**Idle camera.** After a set time without input (default 25 s; not in menus, combat, SexLab scenes or while another free
camera is on) the camera circles you, playing these routines in turn:

- *Dolly zoom*: the camera moves in while the lens zooms out (distance = framing / (2 tan(FOV / 2))), so you keep your
  size while the world stretches. It sits low near the ground (*Camera height above the ground*, default 25 units) and
  tilts up at your face while it circles you (*Speed round you*, default 10 degrees a second, negative = the other way).
  When it comes too close to stay that low, it rises just enough to keep the zoom exact.
- *Spiral*: it opens on your face from the front, pulls back, drops slowly and comes in again near the floor; it does
  not stop at the feet but swings straight into the spiral, from the floor to your face in two loops round you,
  slowing down on four areas only: the bum (from behind),
  the genitals, the breasts and the face (from the front). It swings out between areas and comes in close on them.
  *Seconds per area* sets the pace of the whole path, opening included (higher = slower); *Go round the other way*
  flips the direction. The blend into it goes round you, not through you. Heights follow the player's own
  skeleton, so it fits any scale.

Any key, click or mouse movement gives the camera back. It works in first and third person. After *Runs for* seconds it
hands over to **Sandbox When Idle** (po3): that mod starts when the engine's idle timer passes `fAutoVanityModeDelay`, so
TFCam sets `PlayerCamera::idleTimer` past it as the camera is given back. Keep *starts after* + *runs for* below
`fAutoVanityModeDelay` (120 s by default). *Distances in interiors* shrinks the radii indoors; walls are handled on the
*Walls* page (below).

**Furniture camera.** A camera shot saved per furniture (its base form, in the player's frame). Sit on the furniture,
turn on free-fly, fly to where the camera should be and press the Scene Camera **Save camera shot** key (bind it on the
Scene camera page; **Go to saved shot** and **Delete saved shot** work the same way). From then on, sitting on that
furniture, by hand or through Sandbox When Idle, blends the camera there after a short delay, and standing up gives it
back. Movement, jump and activate keys also give it back (not TFCam's own roll / reset / freeze / screenshot / slow keys).
Shots are kept in `SceneShots.tsv` under `furn:<plugin>|<local id>`.

**Walls** (page **SKSE Menu Framework > TFCam > Walls**). The automatic cameras keep out of walls: the idle camera (and its blend back), the Scene Camera orbit
and every blend to a saved shot (scene stage, pose, furniture). Each frame TFCam casts rays from the point the camera
looks at to the camera (one on the camera, one either side of it, level with it, as wide apart as the corners of the
camera's near plane). If a wall is in between, the camera is moved out along the wall's own direction to *Distance kept
from a wall* in front of it, so a camera that passes a wall slides along it and keeps looking at the same point. It
eases in over *Ease in to a wall*; when the way is clear again it waits a quarter of a second and then eases back out
over *Ease back out*. People are passed through, and so are loose clutter and objects smaller than *Ignore objects
smaller than* (sconces, things on a table). Two tick boxes let the camera pass through *large items* (furniture and
other big props) and through *walls* (the upright surfaces of buildings; floors and ceilings still stop it). Your own
free-fly and the eye view are never stopped. A shot that ends behind a wall stays at the safe spot, and you fly on from
there. The rays use the camera-sphere collision layer (`iLayer=36` in `[Collision]`; 41 = line of sight). Each push is
logged in `TFCam.log` ("CamCollision: ... moved N units off the wall of <ref> (layer L ...)"), and the first one logs the
camera's frustum.

Settings: `TFCam.ini` sections `[Idle]`, `[Furniture]` and `[Collision]` (written by the page; an older file uses the
defaults).

## Conversation camera (0.16.0)

Page: **SKSE Menu Framework > TFCam > Conversation camera**. Off by default (tick *Conversation camera on*).
When you talk to an NPC in third person, TFCam's free camera takes over and films the conversation like a film scene:

- *Over your shoulder* while the NPC speaks (the NPC sits off to one side of the frame), and a *reverse shot* while it is your turn:
  over the NPC's shoulder, or a wide two-shot from the side (*Wide two-shot*). A shot stays at least *A shot stays at least* seconds.
- A change of shot **cuts**, as films do (*Change of shot: Cut*), or swings round the pair (*Swing*, taking *Swing takes* seconds). The
  camera is held in cylindrical coordinates (angle, radius, height) round the midpoint of the two speakers and each is damped, so a swing
  goes round the two instead of through them. *Handheld sway* adds a slow drift.
- When you pick a line, the camera stays on you until the NPC's own voice starts, so a player-voice mod's line (and its lip sync) is on
  screen; a reply with no sound at all turns the camera after 10 s.
- *Turn me to face who I talk to* turns you to face the NPC (you can talk to someone standing behind you).
- Trade menus (barter, gift, training) pause the game; the camera sits on the *Trade menus* shot until the menu closes. *Face to face*
  (the default) looks from just in front of your face at the NPC from head to hips, so they stand in the middle of the screen, clear of
  a trade menu's lists; *Distance*, *Height*, *Side*, *Turn round the two* and *FOV* move it.
- The camera starts on the **release** of the Activate tap, once the game has started the dialogue (the game acts on the release; starting the
  free camera before it kept the dialogue from opening), and ends after the Dialogue Menu closes, easing back behind the player. It is
  not started for a bark with no dialogue menu, for dead / hostile / in-combat NPCs, while sneaking, in a SexLab scene, with a menu open or
  while another free camera is on. First person keeps the game's view (*Third person only*).
- Walls: the framed look point goes through the same wall handling as the other automatic cameras.
- The game's mouse edge-pan in dialogue (`fPCDialogueLookSpeed`) is held at 0 while the camera films, and put back after. *No mouse edge-pan
  in any dialogue* (`bNoEdgePan`) holds it at 0 for every dialogue.

A dialogue the NPC starts by itself (a courier or a quest NPC that walks up to you and talks), or one the game opens on
the Activate press rather than its release, opens its menu before TFCam can see the talk, and the free camera has to
begin before that menu opens. TFCam holds the Dialogue Menu's open request at the game's menu queue until the camera is
in, then lets it through (never more than 2 s; a talk it may not film goes through at once). This needs another mod to
have already jumped the menu queue function (`UIMessageQueue::AddMessage`) elsewhere: TFCam only chains onto such a
jump. Without one (`TFCam.log` says so at the first frame) those talks keep the game's own view.

Settings: `TFCam.ini` section `[Conversation]`: `bEnabled`, `bThirdPersonOnly`, `fBlendIn`, `fBlendOut`, `fShotSwitch`, `fMinShotSeconds`,
`fDistance`, `fShoulder`, `fHeight`, `fLookShift`, `fFovNpc`, `fFovWide`, `bAlternate`, `iReverseKind`, `bSwapSide`, `fDrift`, `bNoEdgePan`,
`bCutShots`, `bFaceSpeaker`, and for trade menus `iTradeShot` (0 over your shoulder, 1 both from the side, 2 close on the NPC, 3 face to
face), `fTradeDistance`, `fTradeHeight`, `fTradeSide`, `fTradeTurn`, `fTradeFov`, `bTradeLive`.

## Action FOV, archer camera and aim dot (0.18.0)

Page: **SKSE Menu Framework > TFCam > Action FOV and archery**. Action FOV is off by default (tick *On*).

- **Action FOV**: drawing a bow pulls the view in, letting the arrow go snaps it out, power attacks punch in, big spells
  (from a chosen skill level) and shouts warp it out, and moving fast stretches it wide. It is an offset on the render
  camera's view, on top of whatever FOV you or another mod use; the game's own FOV value is never written.
- **Archer camera** (part of Action FOV, *Archer camera* tick box): while the string is drawn the third-person camera
  glides on an arc to a spot close round your head, so your face, the drawn bow and where the arrow flies are all in the
  shot. It moves in as the string is pulled (not when the arrow is nocked) and back out after the shot. The offset turns
  with your aim, so looking up or down keeps you in frame, and it holds steady against the bow-hold animation's sway.
  Walls pull it in front of anything solid. *Round to your face* (0 behind, 90 side-on), *Distance from your head*
  (10..400) and *Up / down* (-80..80) place it.
- **Aim dot**: a tiny white dot with a dark rim where your arrows and spells go. With TFCam's own aim on (below), or
  with Hit Where You Aim installed and Action FOV on, it sits in the middle of the screen whenever a bow, crossbow,
  staff or spell is out, in first and third person. Otherwise it only shows in the archer camera, where the arrow's
  own line meets the world. Never in the free camera. *Dot size* sets it. While the dot sits in the middle like that,
  the game's own crosshair is switched off (`[AimDot] bHideGameCrosshair`, on), so the only crosshair is the dot and it
  only shows with something ranged out.
- **Arrows and spells go where the dot is** (`[AimDot] bHitTheDot`, **off by default**): arrows, bolts,
  fire-and-forget spells, flames, beams, runes, summons and Target Actor spells are aimed at what the middle of the screen looks at, from whatever camera
  renders the picture (the archer camera included); arrows still drop, the game's own ballistic solver is used. Adapted
  from Hit Where You Aim by tossaponk (GPL-3.0-or-later, see `NOTICE.txt`), without its options. `TFCam.log` says how
  many of its 5 hooks went in ("AimDot: ...").
- While the string is drawn, optionally: the Background blur's edge blur (*Blur round the edge*) and darker corners
  (*Vignette*, 0..1).
- **Background blur** (now on the Image and video page) has a new default style, *Blurry round the edge, sharp in the middle*: TFCam's
  own image pass blurs the picture more and more toward the screen's edge, the sharp middle on the subject, before the
  HUD and without ENB. The ENB depth of field stays as the other style.

The dot, the edge blur and the vignette are drawn by TFCam's own pass at the game's menu draw (after ENB, before the
HUD and menus). Not on VR.

**With Hit Where You Aim** (Nexus 193960): keep it, both work together. TFCam's own aim switches itself off whenever
`HitWhereYouAim.dll` is loaded (the menu and `TFCam.log` say "Hit Where You Aim is loaded - it aims the projectiles,
TFCam stays out"), so the two never aim the same shot. Hit Where You Aim aims through the middle of the picture the game
renders, which is the archer camera's view while the string is drawn, and the dot sits there. TFCam's box is for players
without Hit Where You Aim.

**With True Directional Movement**: while its target lock is on, arrows, bolts, flames and beams go where TDM aims them
(at the locked target), not at the dot, as Hit Where You Aim 1.4 does - when TDM aims them. TDM's Target Lock page has
an aim mode for arrows and one for spells; with **Free Aim** TDM leaves the shot alone, so the dot aims it. Without the
lock, the dot aims as usual.

**With SmoothCam**: its arrow prediction, arc line, 3D crosshair and world crosshair options move the crosshair to
SmoothCam's own guess of the vanilla arrow, which is not where either aim sends it. Turn those off in SmoothCam when you
use the dot.

Settings: `TFCam.ini` section `[ActionFOV]`: `bEnabled`, `fStrength`, `bBow`, `bPowerAttacks`, `bSpells`, `iSpellLevel`,
`bShouts`, `bSpeed`, `bCameraSpeed`, `bArcherCamera`, `fArcherTurn`, `fArcherDistance`, `fArcherUp`, `bArcherDot`,
`fArcherDotSize`, `bArcherBlur`, `fArcherVignette`; `[AimDot]` `bHitTheDot` (0), `bHideGameCrosshair` (1); `[Blur]` `iStyle` (0 edges, 1 ENB),
`fSharpMiddle`, `bKeepSubjectSharp` (1), `fSubjectDepth` (25), `fBlurRampDepth` (150).

## Scene Camera (0.10.0, extended in 0.13.0)

TFCam's free camera can work as a scene camera for SexLab P+ scenes (with SexLab P+'s automatic free camera on, a scene
starts in TFCam free-fly as usual). Page: **SKSE Menu Framework > TFCam > Scene camera**.

- **Orbit** circles the actors of your SexLab scene (outside a scene: the actor SLUI posed, else you), always looking at
  the smoothed centre of their torsos. *Orbit round* = **You only** always circles you instead. Radius, tilt (the
  elevation the camera looks down from; `fOrbitHeight` in the ini), speed (negative = the other way) and FOV are
  settings. *Aim height* (-60..60 units) moves the point the orbit circles and looks at up or down, so the camera can
  frame faces or feet while the tilt stays the angle it looks down at. *Sway* (0..15 degrees, default 8 as before) is
  how far the tilt slowly rises and falls; 0 keeps it level. While orbiting: the mouse wheel changes the FOV, Shift +
  wheel the radius, mouse up / down tilts the orbit and mouse left / right turns it round (*Mouse left / right turns the
  orbit round*, `bOrbitMouseTurn`, on; with Speed 0 the camera stays where you turn it). WASD does nothing. The *Focus*
  keys move what the orbit circles and looks at from the middle to one body part: each actor's head, chest, hips, bum,
  groin and feet in turn, then back to the middle (the HUD names it; the preset views follow it too). Turning it off
  leaves the camera where it is and puts your FOV back.
- **Eye view** (your SexLab scene only) looks out of a partner's eyes. The mouse looks around up to 85 degrees each way,
  *Next partner* cycles through the partners, the mouse wheel changes the eye-view FOV. The partner's head is hidden and
  the near clip pulled in while it lasts; both are put back on every way out (off, partner change, scene end, free camera
  off, the partner unloading, loading a save). Turning it off blends back to the camera you had before.
- **Saved shots**: *Save* stores the free camera (position, direction, roll, FOV) for the current scene stage and your
  position slot in it, or, outside a scene, for the pose SLUI is playing. The position is kept relative to you (stage
  shots) or the posed actor (pose shots), so the same framing comes back wherever the scene plays. *Go to* blends there,
  *Delete* removes it; the page (and SLUI) also deletes every shot of the current scene. With the automatic options on,
  the camera blends to a stage's shot at scene start and on every stage change, and to a pose's shot when SLUI starts
  that pose - only in plain free-fly (orbit and eye view stay on across stages).
- **Automatic free camera for saved shots** (0.13.0, *Turn the free camera on for a saved shot*, `bAutoEnterShots`,
  **on by default**). When a stage that has a saved shot starts and the free camera is off, TFCam turns its free-fly on
  by itself and blends to the shot. It waits while SLUI, the console, a dialogue, a message box, a loading screen or any
  pausing menu is open and does it within 5 s after they close; it never takes the camera from an FCFW timeline / SLCC
  and never runs while another Scene Camera request is waiting. Once per stage change at most; if you leave the free
  camera during a scene it stays off for the rest of that scene. The same goes for a pose SLUI starts on an **NPC** with
  a saved shot (never for your own poses: you end those by moving), and TFCam turns that free camera off again when the
  pose ends (unless you switched it to orbit or eye view, or a SexLab scene of yours started: it is that scene's camera
  then). Needs the matching *Go to a stage's / pose's shot*
  option. **This changes what happens for anyone who already has saved shots**: before 0.13.0 a saved shot only played
  when the free camera was already on. Turn the option off to get the old behaviour.

Orbit, eye view and *Go to* turn TFCam free-fly on first when the free camera is off. All eight keys (orbit, eye view,
next partner, save, go to, delete, next / previous focus) are **unset by default**; bind them on the page. SLUI (SexLab UI) drives the same
functions through `RequestTFCamAPI(3)` (`src/TFCamAPI.h`; version 2 stays available unchanged for older SLUI builds).

Stage keys: TFCam reads the scene and stage ids of your SexLab P+ thread through the Papyrus VM. P+ sets a new scene
before its stage, so since 0.13.0 a new key also has to pass `SexLabRegistry.StageExists(scene, stage)` before it
counts; a shot can no longer be saved under the new scene paired with the previous scene's stage.

Files (TFCam writes both; neither is ever shipped, so with MO2 they appear in `overwrite`):

- `Data/SKSE/Plugins/TFCam.ini` section `[SceneCam]`: `iSceneOrbitKey`, `iSceneEyeKey`, `iSceneEyeNextKey`,
  `iSceneShotSaveKey`, `iSceneShotRecallKey`, `iSceneShotDeleteKey`, `fOrbitRadius`, `fOrbitHeight` (tilt),
  `fOrbitSpeed`, `fOrbitFOV`, `fOrbitAim` (0), `fOrbitSway` (8), `iOrbitTarget` (0 = auto, 1 = you only), `fEyeFOV`,
  `fEyeNearClip`, `fEyeForward`, `bEyeHideHead`, `bAutoStageShots`, `bAutoPoseShots`, `bAutoEnterShots` (1),
  `fShotBlend`. An older TFCam.ini without a key uses its default until a setting is changed.
- `Data/SKSE/Plugins/TFCam/SceneShots.tsv`: one shot per line,
  `key  x  y  z  yawRel  pitch  roll  fov  savedAt  label`, keys `stage:<scene id>|<stage id>|<player slot>` and
  `pose:<animation event>`. Lines TFCam cannot read (or with a value that is not a finite number) are kept as they
  are and not used; a shot's FOV is held inside TFCam's FOV limits.

What it does is logged to `TFCam.log` in SKSE's log folder (`Documents/My Games/Skyrim Special Edition/SKSE/` on Special Edition / Anniversary Edition) (mode changes, stage changes with
the scene / stage ids, shots saved / recalled / deleted, refusals, automatic free camera waits and drops).

## Camera Path, fixed camera, image effects and video (0.19.0)

Film anything: put cameras round the world with TFCam's free camera and play them back as one moving shot.
Page: **SKSE Menu Framework > TFCam > Camera path** (keys) and **Image and video**.

- **The editor.** With PrismaUI installed the editor key opens a small bar at the bottom of the screen (else the SKSE
  Menu Framework window, `bPrismaEditor=0` keeps that one). Fly the free camera to a spot, press **Add camera** (or +),
  repeat, then Play. The bar: play backwards, play / pause, stop, freeze the world, the timeline (click or drag to any
  moment; the numbered circles are your cameras), +, record, and the path menu (open, save as, loop, follow moving,
  smoothness, clear). The **(i)** at the end of the bar lists every control and has a short guide. **Esc**, **Tab** or
  the editor key close it; closing it yourself ends a playing or paused path and gives you the free camera back.
- **A camera** keeps a **pivot** (what the screen centre points at: a body part of you, whoever you click in the
  console, or nothing), how it moves on to the next one (Straight, Curve, Orbit left / right with extra turns, Cut),
  bends, a speed curve, *Slow down here* for part of a move, and what happens while it waits: *Dolly* (the camera
  pushes in or pulls back while the zoom keeps the subject the same size), shake, background blur, slow motion. Dolly
  and blur work without a pivot too: whatever is at your distance is the subject.
- **Saving.** Paths are saved under a name in `Data/SKSE/Plugins/TFCam/Paths/*.tsv` (MO2: `overwrite`). Every game
  session starts with an empty editor; the path you had last time is in the Open list as **Last session**. A path
  stays in the editor while you play, across loads, until you clear it or quit. A camera made in another cell is never
  flown to (the screen used to go black) - unless it follows a pivot that is here: with *Follow* on, a camera whose
  pivot (you, or a loaded actor or object) was set where the camera was made plays round that pivot anywhere. So a
  path made round yourself with *Follow* on plays wherever you are.
- **SexLab scene paths** (SexLab P+). In a scene the path menu has a *SexLab scene* part: *Save this path for this
  stage* keeps the cameras against the scene, not the world (relative to you, with your partners as scene positions),
  in `Data/SKSE/Plugins/TFCam/ScenePaths/`. That stage then plays its path wherever the scene runs, looping until you
  change the stage - the last camera's move takes it back to camera 1. *Save this path for every stage of this
  animation* keeps one path for the whole animation: every stage without a path of its own plays it, and it plays on
  from stage to stage. A saved path made somewhere else can be opened in the scene and saved this way when its cameras
  follow a pivot (*Follow* on). *Play stage paths by themselves* (`bSceneAutoPlay`, on) starts it when the stage
  starts; *Open* puts its cameras in the editor; *Delete* asks for a second click. Normal paths stay where you put them
  in the world.
- **Keys** (page *Camera path*, all unset): *Next camera* / *Previous camera* go to the path's cameras in turn (Go
  here, for editing); *Next saved path* / *Previous saved path* open the saved paths in the Open list's order. They
  also work while the editor is open.
- **Fixed camera.** *Fix the camera here* (path menu) ends the free camera and keeps its view while you play on with
  the normal controls; *The fixed camera turns to watch me* keeps the spot and turns to follow you.
- **Image effects** (`[ImageFX]`, page *Image and video*): motion blur when the camera turns, zoom blur, lens distortion,
  colour fringes, vignette, light streaks, cinema bars. They are drawn before the game's UI, so they are in videos and
  screenshots but never on the menus.
- **Video.** The record key (or ● in the editor) records the game's picture, without TFCam's or the game's UI, to an
  MP4 (H.264 High profile, variable bit rate, a keyframe every 2 s, the game's sound as AAC). Size (1080p by default, or
  the game's own size, e.g. 4K), 24 / 30 / 60 fps and three quality levels are settings; *Start and stop with Camera Path
  playback* records exactly the shot. Videos go to `Data/Movies` (MO2: `overwrite/Movies`) or the *Folder* you set; the
  message when it stops names the folder. While it records it is a fragmented MP4 (playable after a crash); when it
  stops TFCam rewrites it, without re-encoding, as a plain MP4 every player can seek in. What a recording costs (ms a
  frame, dropped frames) is in `TFCam.log`.

Settings: `TFCam.ini` sections `[CameraPath]` (`iOpenWindowKey`, `iAddCameraKey`, `iPlayKey`, `iRecordKey`,
`iNextCameraKey`, `iPrevCameraKey`, `iNextPathKey`, `iPrevPathKey`, `fSmoothness`, `fAimHeight`, `bShowPath`, `bPrismaEditor`, `bSceneAutoPlay`), `[ImageFX]` (`iMotionBlur`, `fShutter`,
`fLongestSmear`, `bZoomBlur`, `iLens`, `fDistortion`, `fFringe`, `fVignette`, `fStreaks`, `fStreakFrom`, `bCinemaBars`)
and `[Video]` (`iKey`, `iHeight`, `iFps`, `iQuality`, `bSound`, `bWithCameraPath`, `sFolder`). All keys are unset by
default.

## Changelog

**0.20.5** (a test build)
- *Keys can be mouse buttons*: every TFCam key field now takes a mouse button as well as any keyboard key: right,
  middle, or buttons 4-8 (and Caps Lock, Pause, Print Screen, the Windows keys, F13-F15 now show their names). The left
  button and the wheel stay what they were: the left button clicks the menus (clicking the field again or Esc still
  cancels), the wheel zooms. A mouse button bound to a key does that job instead of its own: the right button's action and
  the middle button's screenshot / freeze stop for it. In `TFCam.ini` a mouse button is 256 + its number (257 right,
  258 middle, 259-263 buttons 4-8), the numbering SKSE and MCM menus use.
- *Free camera sinking through the floor*: after a mouse-wheel scroll the free camera could start to sink and go on
  sinking. The game's own free-camera up / down input could be left set by a wheel notch with nothing to clear it; TFCam
  never uses the game's own up / down (its Move Up / Down keys are its own), so that input is now cleared every frame
  TFCam drives the free camera.

**0.20.4** (also has CageTV's 0.20.3 below; the first three items are CageTV's 0.18.1 and 0.18.2, by CageTV)
- *Free camera nobody asked for*: when the game or another mod switches the vanilla free camera on and it is not TFCam's own toggle,
  its free-fly key, the console or a FreeCamera Framework / SLCC timeline, TFCam now logs it and gives the camera back after a
  short grace. Seen with Instincts' pet training: the free camera came on when the player stood up from the training seat and
  held the player until the Wait menu was opened. `TFCam.ini` `[Camera]` `bExitUnrequestedFreeCam=1` (default) and
  `iUnrequestedFreeCamGraceMs=3000`; set `bExitUnrequestedFreeCam=0` to switch it off. Not in the settings menu.
- `TFCam.log`: every free-camera entry now also lists the modules found on the call stack (the old call chain stops at stubs
  without unwind data) and the game state at that moment (camera state, sit state and furniture, open menus, dialogue, last key).
- *Idle camera*: it no longer starts while you are sitting down, getting up, lying down or waking up (a sit / sleep state
  on the way); seen with Instincts' pet training, where the seat never finished seating the player and the idle
  camera's dolly zoom started over it. Seated, riding and asleep are unchanged.
- *Conversation camera, face to face*: your head (and hair) is now also hidden while the camera passes through it on
  the way in and out of a trade menu.
- *Camera path, played somewhere else*: a path is no longer locked to the place it was made when its cameras follow a
  pivot. With *Follow* on, a camera whose pivot is here (you, or a picked actor or object that is loaded) plays round
  that pivot wherever it is now. Cameras with no pivot, or with *Follow* off, still only play where they were made, and
  the message now says which camera holds the path there and what to do. A pivot picked away from where its camera was
  made cannot carry that camera (there is no real offset); the editor says so when you pick it. Path files keep where
  each pivot was set as a new last column; older files are read as before.
- *Camera path keys*: *Next camera* / *Previous camera* step through the path's cameras (Go here), and *Next saved
  path* / *Previous saved path* open the saved paths one after another. Unset by default; they also work while the
  editor is open.
- *SexLab scene paths for a whole animation*: *Save this path for every stage of this animation* - one path that every
  stage without its own plays, and that plays on from stage to stage. A saved path made somewhere else comes round the
  scene when its cameras follow a pivot.
- *Scene Camera focus*: two new keys step what the orbit (and the preset views) circle and look at from the middle to
  one body part of each actor in turn - head, chest, hips, bum, groin, feet - and back.
- *Scene Camera orbit*: mouse left / right now turns the orbit round (as mouse up / down tilts it); with Speed 0 it
  stays where you turn it. *Mouse left / right turns the orbit round* (`[SceneCam] bOrbitMouseTurn`, on) switches it off.

**0.20.3** (CageTV)
- *Conversation camera swung through a view straight down at the floor* for the first second of a dialogue, and again when it ended
  (seen in Dragonsreach, talking to Irileth). The wall push treated an Actor Zone (collision layer 22, an invisible volume round the
  throne) as a wall and threw the camera 168 units up and forward in one frame. The walls now let the camera pass through zones,
  triggers and pick-only volumes (layers Trigger, Actor Zone, Projectile Zone, Acoustic Space, Portal, Cloud Trap, Gas Trap,
  Shell Casting, Avoid Box, Collision Box, Door Detection, Cone Projectile, Item Pick, Line of Sight, Path Pick, Custom Pick 1 and 2,
  Spell Explosion, Dropping Pick, Non Collidable). Real walls, floors and props still count. This also applies to the archer camera.
  Conversations with NPCs added by other mods (Auri, Elder Glondalas) were affected too, and are fixed by the same change.

**0.20.0**
- *Archer camera*: new defaults - further out, lower and with darker corners (the values tuned in game).
- *Conversation camera*: a change of shot **cuts** by default (*Change of shot: Cut*); *Swing* keeps the turn round the
  two of you. When you pick a line the camera stays on you until the NPC's own voice starts, so your voiced line (a
  player-voice mod) is on screen; before, it turned to the NPC the moment the line was picked. *Turn me to face who I
  talk to* (on by default) turns you to face the NPC.
- *Conversation camera, trade menus*: a **Face to face** shot (the new default) looks from just in front of your face
  at the NPC, who then stands in the middle of the screen, clear of a trade menu's lists. New *Side* slider. With
  *Over your shoulder* or *Close on the NPC* and a wall in the way, that menu gets the face to face shot instead.
  With *Distance* moved out past your face, your head (and hair) is hidden while the camera is in or behind it.
- *Walls*: under a trade menu the push off a wall now eases on real time like the trade shot itself; it froze where
  it was when the menu opened, so near walls the push pointed the wrong way.
- *Idle camera*: a **Speed** slider (Idle and furniture page, Routines; `[Idle] fSpeed`, 0.25x to 3x) plays the spiral
  round you and the dolly zoom slower or faster. How long it runs and the blends between routines stay in real seconds.
- *Conversation camera, trade menus*: with Keep moving on, the camera now glides to the trade shot like a change of shot
  instead of jumping there; and over your shoulder it moves out to the side until the line to the NPC clears your head
  (the default shoulder offset put your head over the NPC when the two of you stand close).
- *Archer camera*: the bow's zoom now follows the camera's own move into the shot, and the camera keeps up with your
  head while it moves in, so both finish together - before, the zoom ran on about a third of a second after the camera
  had arrived. The move starts as the arrow comes out of the quiver, goes most of the way while your head moves, and
  lands once the arrow is on the string and your head has stopped, so the shot is in as the pull begins (some bow
  animations turn the head late, and the camera used to drift on after it had arrived). Through the pull the camera
  keeps your head where it is in the frame; the slow steadying against the hold's sway starts once the string is back.
- *Conversation camera*: a change of shot now takes the time **Change of shot takes** says. A speed limit made the half
  turn round the two of you take about 3 s whatever it was set to.
- *Conversation camera*: talks the NPC starts, and talks the game opens on the Activate press, are filmed too: the
  Dialogue Menu's open request waits at the menu queue until the free camera is in (where another mod's jump on
  `UIMessageQueue::AddMessage` lets TFCam chain on; see Conversation camera).
- *Settings pages*: the SKSE Menu Framework section is now **TFCam** (was FreeCam), with ten pages, one subject
  each: Free camera, Camera light, Walls, Conversation camera, Idle and furniture, Cell entry, Scene camera, Action FOV
  and archery, Camera path, Image and video. The camera light, the walls and the conversation camera have their own
  pages, Background blur is on Image and video, and the archer camera and the dot are no longer folded away. Every
  setting keeps its `TFCam.ini` key, so nothing resets.
- *Arrows and spells go where the dot is*: while True Directional Movement's target lock is on, arrows, bolts, flames
  and beams keep TDM's aim at the locked target instead of being turned to the dot (Hit Where You Aim 1.4 does the
  same). Before, the lock-on shot went to the middle of the screen. Only when TDM aims that kind of shot: with its aim
  mode for arrows or for spells set to Free Aim, TDM leaves the shot alone and the dot aims it.
- *Conversation camera*: when the talk opens a menu (barter, a gift, the NPC's things, training), the camera goes at
  once to the shot over your shoulder, facing the NPC, and stays there until the menu closes. Before, the menu stopped
  the camera wherever it was on its way between shots, so each barter was framed differently.
- *Conversation camera, Trade menus*: new settings for that shot - over your shoulder, both from the side or close on
  the NPC, with its distance, height, turn round the two and lens. *Keep moving under the menu* (on by default) runs
  the shot on real time while the menu pauses the game, so its sway goes on and it follows the two.

**0.19.0**
- **Camera Path** (see above): cameras round the world played back as one shot, a PrismaUI editor bar, pivots per
  camera, Straight / Curve / Orbit / Cut moves, bends, speed curves, *Slow down here*, waits with Dolly, shake, blur and
  slow motion, play backwards, rewind, put a camera in while playing, the path drawn in the world, saved paths.
- Paths start empty each game session (the last one is kept as *Last session*); SexLab scene paths saved per stage
  against the scene, looping until the stage changes.
- Editor: Tab closes it; closing it while a path plays or is paused ends the path and frees the view; its clicks and
  the right mouse button no longer move the free camera; an (i) with every control and a guide; Dolly and background
  blur work on a camera without a pivot.
- **Fixed camera**, **image effects** (motion / zoom blur, lens) and a **video recorder**: saved to `Data/Movies` or a
  folder you choose, as a seekable MP4 on H.264 High profile (Windows' default Baseline / constant bit rate smeared fast
  moves into blocks).
- *Freeze the world* stops everything (people, hair, grass); unfreezing writes the current time multiplier back.
- API v6: another mod (Bye Sky UI's Tween menu) can pause TFCam's free-fly for a menu and resume at the same pose,
  roll and FOV.
- *Background blur*, edge style: *Keep the subject sharp* (on by default) blurs only what is behind the subject, read
  from the game's depth buffer - the subject, her hair and clothes and anything in front of her stay sharp, the eye-shaped
  edge blur fades in behind her (`[Blur]` `bKeepSubjectSharp`, `fSubjectDepth`, `fBlurRampDepth`). Not for the archer
  camera. Without a readable depth buffer it blurs the whole edge as before (one line in `TFCam.log`).

**0.18.1**
- *Arrows and spells go where the dot is*: the middle-of-the-screen ray no longer stops on invisible collision (it
  uses the line-of-sight layer, as Hit Where You Aim 1.3.1 does), so a shot is not sent at a point nobody can see.
- *Arrows and spells go where the dot is* now also aims Target Location spells (runes, summons) and Target Actor spells
  through the dot; a Target Actor spell with nobody under the dot misses where the dot misses (Hit Where You Aim 1.2's
  spell aim, without its desired-target hook, which 1.3.1 turned off because it put weapon poison on the player).
- While the aim dot is the crosshair, the game's own crosshair is off: with a sword or bare hands there is none, with a
  bow, crossbow, staff or spell out there is the dot (`[AimDot] bHideGameCrosshair=0` keeps the game's crosshair).
- Idle and furniture camera: a menu key (Tab and the others) brings the normal camera back at once. Before, Tab's menu
  took the free camera and the game gave it back when the menu closed, so you stayed in the free camera through the
  inventory (Show Player In Inventory could not show you).

**0.18.0**
- *Action FOV* (`[ActionFOV]`, off by default): the view reacts to bow draws and releases, power attacks, big spells,
  shouts and speed.
- *Archer camera*: close round your head while the bow string is drawn, gliding in on an arc as the string is pulled;
  keeps you in frame when aiming up or down, steady against the hold sway, walls respected.
- *Aim dot* and *arrows and spells go where the dot is* (off by default; adapted from Hit Where You Aim, stays out of
  its way when it is loaded); optional edge blur and vignette while the string is drawn.
- *Background blur*: a new default style, blurry round the edge and sharp in the middle, drawn by TFCam itself (no ENB
  needed); the ENB depth of field is the other style.
- Walls: the game's own camera collision sphere no longer counts as a wall (it sits where the camera was last frame,
  so the archer camera kept bumping into it).
- Settings: changes made on TFCam's pages are kept again under Mod Organizer 2. `TFCam.ini` is now written with plain
  file writes; the Windows INI call TFCam used before never reached the file under MO2, so changes were lost at the
  next start.

**0.16.0** (fork by CageTV)
- *Conversation camera* (`[Conversation]`, off by default): a film-style camera for dialogue in third person. Over-the-shoulder shot while the
  NPC speaks, reverse shot (over the NPC's shoulder or a wide two-shot) on your turn, smooth swings round the pair, optional sway, back behind
  the player when the conversation ends. It starts on the release of the Activate tap once the game has opened the dialogue, and works for
  NPCs that are in a scene. Not filmed yet: dialogue an NPC starts by itself.
- The game's mouse edge-pan in dialogue is held off while the camera films; `bNoEdgePan` turns it off for every dialogue.
- A conversation camera page on *Idle & Furniture* with a sliders / tick box for every setting.

**0.15.1** (fork by CageTV)
- *Walls* rework: the camera slides along a wall instead of being pulled toward the player, so passing a wall no longer
  dips in and swings back out; it keeps looking at the same point. The pull eases in (`[Collision] fApproachSeconds`, 0.3 s; 0 = at
  once). The side probes run parallel to the camera line and reach as far as the near plane's corners (from the live near clip, FOV and
  aspect), and the camera keeps at least the near clip plus 4 units off a wall.
- Walls ignore loose clutter and objects whose bounding sphere is under `fIgnoreSmallerThan` (50): sconces and things on tables no
  longer bump the camera. New tick boxes `bPassLargeItems` (bounding sphere up to `fLargeItemRadius`, 200) and `bPassWalls` (upright
  surfaces of anything bigger; floors and ceilings still count), both off by default. All of them are on the Walls page.
- Idle camera, dolly zoom: the close end stops at `[Idle] fDollyMinDistance` (90 units, scaled in interiors) and stays at least 0.7 of that
  to the side of the body, so the near plane and the body's edge are not in view; the wide FOV is capped to keep the framing.

**0.14.1** (fork by CageTV)
- The download is now an installer (FOMOD) with one `TFCam.dll` per game version: **AE 1.6.x / 1.7.x**, **SE 1.5.97**, and **All versions**
  (SE + AE + VR in one DLL, the build of 0.14.0 and older; it is the one for Skyrim VR). The installer picks the matching one from your game's
  version, so pressing Next installs the right one. The SE and AE DLLs are the same code built for one runtime only (`TFCAM_RUNTIME=SE|AE`,
  see `BUILD.md`); a DLL that finds itself on another runtime stays inert, logs it and shows a message instead of calling wrong addresses.
- `package_release.py` builds the installer zip from the three builds; the `fomod/` folder is its source.

**0.14.0** (fork by CageTV)
- *Smooth FOV changes* (`[FOV] bSmooth`, default on, `fSmoothTime` 0.12 s): the mouse wheel and the FOV in / out click actions ease the FOV toward
  a target instead of jumping, and scrolling fast adds up on the target. The easing is frame-rate independent, also runs with time frozen,
  and lets go as soon as anything else changes the FOV (the Scene Camera, a menu restore, reset, leaving the free camera). Turn it off to get
  the old instant steps.
- *Fast movement* key (`[Hotkeys] iFastKey`, unset by default; `[Camera] fFastMultiplier`, 4, range 1.5 to 10): hold it to fly at that many times the
  speed. The slow key (1/5) wins when both are held.
- **Ctrl + mouse wheel** in free-fly changes the base fly speed by 15% a notch (0.5 to 50, the slider's range) and saves it to TFCam.ini; the slow /
  fast factor stays applied on top. Each change is logged.

**0.13.1** (fork by CageTV)
- A TFCam.ini with values outside what the menu allows (or text that is not a number) no longer reaches the camera: speed, FOV step,
  FOV limits, roll speed, light radius / fade / colour, the click actions and the cell-entry camera values are brought back inside the
  slider ranges at load, and the change is logged. A FOV minimum above the maximum no longer feeds `std::clamp` (undefined behaviour);
  both limits go back to 10 / 150 then.
- `TFCam.log` goes to SKSE's own log folder, so on Skyrim VR and the GOG edition it is next to the other SKSE logs instead of
  in a "Skyrim Special Edition" folder that does not exist there. Special Edition and Anniversary Edition are unchanged.
- `build_tfcam.bat` also finds Visual Studio 18 (and asks for its 14.44 toolset, as BUILD.md pins); `NOTICE.txt` added.

**0.13.0**
- Scene Camera API v3 (`RequestTFCamAPI(3)`, `ITFCam3`): orbit aim, sway and target, the automatic free camera switch,
  a status with the free-camera state and the scene's shot count, and "delete every shot of this scene". v1 and v2
  are unchanged.
- Orbit: *Aim height*, *Sway* (replaces the fixed +-8 degrees) and *Orbit round: You only*; "Height" is shown as
  "Tilt". New ini keys `fOrbitAim`, `fOrbitSway`, `iOrbitTarget`.
- Automatic free camera for saved shots (`bAutoEnterShots`, on by default; see above).
- Stage keys are checked with `SexLabRegistry.StageExists` before they count (fixes a stage key that paired a new scene
  with the previous scene's stage for about a second).

## License
GPL-3.0, as the original TFCam by StinkyPumpkin (`LICENSE`, unchanged). `NOTICE.txt` has the copyright statements of the original and of this fork, the GPL notice and the source links. TFCam.dll links alandtse's CommonLibSSE-NG (GPL-3.0 with a modding exception).
