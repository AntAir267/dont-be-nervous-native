# Don't Be Nervous Talking To Girls: Native, technical notes

How the original game works, the formats the port reads, and how the port is checked against the
original. [verified] marks what a test or the original's own code showed; [guess] what wasn't
checked. The README has building and playing.

## What the game is [verified 2026-11-18 unless marked]
- Xbox Live Indie Game, released 8 Dec 2009. Package: Xbox 360 STFS `LIVE` file, title ID
  0x584E07D2 (content folder `584E07D1`). src/pkg.c reads it directly, or an unpacked folder.
- Program: `Don't Be Nervous Talking To Girls.exe`, 94,208 bytes, a .NET (CIL, IL-only) assembly,
  metadata v2.0.50727, built for XNA Game Studio 3.1 on the Xbox 360 .NET Compact Framework
  [verified: its metadata; XNB headers]. Tiny: 17 types, 69 methods, 187 fields.
  No native code and no obfuscation [verified: decompiled].
- XNA APIs it uses (from metadata strings): Graphics (SpriteBatch-era 2D), Audio (XACT),
  Media (VideoPlayer), Input, Storage (StorageDevice/StorageContainer, XML-serialised save),
  GamerServices (Guide, SignedInGamer, GamerServicesComponent, ShowMarketplace: Xbox sign-in and
  trial/marketplace). The Xbox-only parts get native replacements; trial mode is not kept.
- Content (all the player's own files, never in the repo):
  - 77 `.xnb` files: XNB version 4 (XNA 3.1), platform `x` (Xbox 360), LZX-compressed (flag 0x80).
    Textures (backgrounds, stage art, icons, buttons), two SpriteFonts (Font, Font_Large).
    `Content/SDG/`: 22 "cover" images plus sdg_* UI [guess: the publisher's other-games screen].
  - 110 `.wmv` clips in `Content/video/` (8 locations: Airport, Amusement, Coffee, Concert,
    Library, Office, Park, Pub): WMV3 Main 400x384 29.97 fps + WMA v2 48 kHz stereo, ~6 s each.
  - XACT: `audio.xgs`, `Sound Bank.xsb`, `Wave Bank.xwb` (big-endian, version 45): 6 waves,
    one XMA (bank entry 0, ~641 KB, probably the music [guess]) and five PCM.

## How the game works [verified: decompile, work/decomp, unless marked]
- One class, Game1 (XNA Game, 1280x720, fixed 60 Hz update). States: Load, Splash (Silver Dollar
  Games coin, 120 frames), Title (Intro video in a window, PRESS START, menu: A Play, X How To
  Play, Y Silver Dollar Games, LB music on/off, Back new profile/exit), Help, SDG (the publisher's
  22-game cover carousel), Map, Play.
- Screen changes go through FadeTo(): FadeScreen() runs inside Draw(), 15 alpha per frame, and
  switches State (calling Init_Title/SDG_Init/Map_Init/Init_Level) at full black. The port runs it
  once per update, which is what the original does whenever it isn't dropping frames.
- 8 stages (location enum: Library, Coffee, Park, Amusement, Pub, Concert, Office, Airport), each a
  graph of clips (Girl[s].Clip[n]: Talk line, Option_A/B, Response_A/B, minigame fields). Clip counts
  10/14/14/12/16/12/16/20; stages 2,3,4,6,7 (0-based) start with an "OPENING" clip with no video.
  Option_A is a marker for special clips: "WRONG" (wrong answer clip: A goes back to Response_A),
  "MINIGAME" (4-answer question on A/B/X/Y, answers shuffled per stage start), "WIN".
  The dialogue data (Init_Clips, 610 lines) is plain data: the port will generate its table from
  the player's own program at build/first run, never ship it.
- A/B answers are swapped at random per clip (Flipped). Wrong answers: Wrong_Answers list (unique
  clip numbers) plus a "WRONG" banner for 120 frames and the "boo" cue.
- Win: phone-number test. "about to tell you" box (says "Jessica" in every stage: original text),
  a random 10-digit number (digits 0,3,6 are 1-9) shown for 300 frames, then the Xbox on-screen
  keyboard; wrong entry adds a wrong answer. Input over 15 chars is cut to 10 (original quirk).
- Score: Stage_Score = (Stage_Score_Max[s] - wrong) / max, max = {6,8,8,7,9,7,9,11}. Grade =
  {"F","D","C","B","A"}[(int)Lerp(0,4,score)]. Best score saved per stage when beaten or equalled.
- Unlocks (Map, report card): stage s needs stage s-1 complete and the grade average of completed
  stages at least D (stages 2-3), C (4-5), B (6-7), A (8). Completed stages are always replayable.
- New profile data (CreateData) marks stages 1-3 complete with best score 0 (F): an original
  quirk, kept as is.
- Map_Init divides by the completed count: 0/0 = NaN when none are complete, then Grades[(int)NaN]
  is computed when a report card opens. Modern .NET (9+) saturates (int)NaN to 0 ("F"); the Xbox
  360 .NET CF result is [guess: 0 too, since the game shipped without crashing there; can't happen
  anyway while CreateData marks 3 stages complete]. The port defines the conversion as 0.
- Randomness: MyMath's unseeded System.Random (.NET's legacy subtractive generator; the port
  implements the same algorithm). Uses: playlist shuffle (Next(0,1)), minigame answer shuffle,
  per-clip Flipped, phone digits. Test runs seed it (--seed, default 1).
- Xbox-only parts and their replacements in the port: sign-in/Gamertag (the player's name appears
  in 8 dialogue options: a profile name, asked once, editable in options), storage device selector
  (a save in ~/.local/share/dontbenervous-native, same XML fields), Guide message boxes ("QUIT
  GAME?" with Keep Playing / Return To Title Screen, controller disconnected, corrupt save) drawn
  in the game's own style, the on-screen keyboard for her number (an in-game digit entry, pad and
  keyboard), trial mode and Marketplace (off: full game, so the "Unlock Full Game" rows never show,
  exactly as in a bought copy).

## Lockstep (reference vs port)
- Video clock: a clip's position advances 1/60 s per game update, counted after the game's own
  Update; the clip stops (State Stopped, position 0) on the update where position >= the duration
  in its video .xnb. Pause/Resume stop and restart the count. Both builds use this model.
- Video picture in test runs: a solid colour (FNV-1a of the asset name, low two bytes; frame number
  & 255), so whole-frame hashes compare between builds. Real video is checked separately.
- Audio in test runs: cue events logged per frame (cue/play/stop/pause/resume). XACT keeps a paused
  cue "playing" with a paused flag [verified: FAudio FACT.c], which Play_Music depends on.
- Dump line per frame: frame number, then the fields listed in ref/shim/Harness.cs (floats as hex
  bits), then video name/state/position; `draw=` hash with --hash-draw; an events line when any.
- Route files: "<frame> <buttons>" (held from that update), "msgbox <n>", "kbd <text>|@her".

## Lockstep format [verified 2026-11-18, smoke route]
- dump.txt: one line per game update: frame, the fields in ref/shim/Harness.cs order (floats as hex
  bits, bools 1/0, strings quoted, null), `video="asset",state,position_ticks`, `dl=` FNV-1a 64 of
  the frame's draw lines; plus "<frame> events: a | b" when cues/video/Guide events happened.
- draws.txt: "F <frame>" then the frame's SpriteBatch calls: D (Draw with position: texture,
  x, y, src|-, packed RGBA, rotation, origin x/y, scale x/y, effects, depth), R (Draw into a
  rectangle), S (DrawString: font, "text", same fields). Texture names are the asset names.
- The reference exits at the frame limit before drawing its last frame (one line fewer).
- Collections the original creates late print null until then (Wrong_Answers before a stage, the
  Icon objects before Init_Game).

## Reference build (ref/)
- ref/make-ref.sh: .NET SDK into work/dotnet, ilspycmd, SDL3 3.4.18 + FNA3D +
  FAudio from third_party, decompile game/584E07D1's program, ref/patch.py swaps the Xbox-only
  APIs (Storage, Media, Audio, GamePad, Random seed) for ref/shim, dotnet build into work/ref-build.
- FNA reads the Xbox XNA 3.1 content as is: XNB v4, platform 'x', LZX, X360TexUtil byte swaps
  [verified: smoke run, every texture/font/video .xnb loads]. Its VideoReader reads
  the video .xnb metadata without opening the .wmv (which FNA can't play anyway).
- FAudio has no XMA decoder. FFmpeg's own XMA decoder needs XMA frames, so the
  port wraps the wave in a RIFF/XMA2WAVEFORMATEX header and uses stock FFmpeg's xma2 decoder
  (vgmstream's method) [verified: decodes, see Status].
- Drawing: test runs force FNA3D's OpenGL driver on Mesa llvmpipe (tests/run-ref.sh): the same
  pixels on every PC, no GPU needed (`--share`, not `--share-gpu`). The off-screen SDL window can't
  present Vulkan on NVIDIA ("surface does not support presenting"), lavapipe has no SDL_GPU backend,
  and the off-screen GL surface stays at FNA's default 800x480; so RefGame (Harness.cs) draws each
  frame into its own 1280x720 render target and hashes/saves that.
- XNA 3.1's SpriteBatch.Begin() blended non-premultiplied and 3.1 content isn't premultiplied; FNA
  (XNA 4.0) assumes premultiplied, which drew white boxes round every sprite. ref/patch.py makes the
  game's Begin() use BlendState.NonPremultiplied, which is 3.1's SpriteBlendMode.AlphaBlend.
- FNA, FNA3D and FAudio forbid AI-written contributions (their CLAUDE.md). This project uses them
  unchanged, as the reference only, and sends them no patches.
- llvmpipe must run single-threaded (LP_NUM_THREADS=0, tests/run-ref.sh): its threads race the
  render-target read-back and leave random undrawn strips. That was the black rectangles in the
  first map shots [verified: gone single-threaded; the C decoder's map texture is clean].
- No sorting anywhere in the game (SpriteSortMode.Deferred only, no List.Sort), so .NET CF's old
  sort order doesn't matter here [verified: grep of the decompile].

## Sound and video notes [verified 2026-11-18, bank dumps and tests/audio.sh, tests/video.sh]
- audio.xgs: categories Global, Default, Music, all volume byte 180 (0 dB), instance limit 255.
- Sound Bank.xsb: 6 simple cues, category 1 (Default), no complex cues, no loops:
  track0 -> wave 0 (volume byte 57, -19.8 dB), click/nav/boo/card/silverdollar -> waves 1-5 (byte 90,
  -11.9 dB). Volume byte -> dB: 3969*log10(b/28240)+8715 hundredths (FAudio's note of the XACT curve).
- Wave Bank.xwb: wave 0 XMA mono, rate field 22049, 1,879,040 samples (85.2 s); waves 1-2 PCM16
  stereo 44.1 kHz; waves 3-5 PCM16 mono 22.05 kHz; PCM is big-endian. Data is segment 4.
- So the music is not looped by XACT: it plays once and Game1.Play_Music starts it again when
  IsPlaying goes false. Both builds use the cue clock in ref/shim/Audio.cs.
- Videos: WMV3 Main 400x384 29.97 fps + WMA2 48 kHz stereo. The port reads each .wmv whole into
  memory; the soundtrack is decoded at open by a second demuxer.

## Asset layer notes [verified 2026-11-18 by tests/assets.sh unless marked]
- XNB v4 Xbox files: LZX chunks (2-byte block size, or 0xFF + frame size + block size), 64 KiB
  window, bit reader restarts per chunk (src/lzx.c, written from the format description).
- Texture formats used: Color (XNA 3.1 enum 1, Xbox ARGB words -> BGRA bytes) and DXT3 (enum 30,
  16-bit words swapped); no tiling to undo.
- SpriteFont: the default character is a raw flag byte + char, not a ReadObject (Font.xnb has '*',
  Font_Large none). Lists of Rectangle/char/Vector3 are raw after the ListReader index + count.
- Video .xnb: path string, duration ms, width, height, fps (float), soundtrack type (each a
  ReadObject).
- The script reader (src/script.c) parses .NET metadata (PE -> CLI header -> #~/#Strings/#US/#Blob)
  and runs Init_Clips through a tiny symbolic IL interpreter; the player's name (gamertag) becomes
  SCRIPT_NAME_MARK. UI strings inside rewritten functions stay in our code; the dialogue and titles
  never do.

## Options screen (port, 2026-11-23)
- Opened with B from the title's main menu: a fifth row "B Options" under Music, where the original's
  B row (Unlock Full Game) sits in a trial copy; a bought copy's B does nothing there. The row and the
  screen are drawn by the port after the game's frame (src/options.c), never through game.c's draw
  calls, so lockstep doesn't see them; the row is darkened by the game's own fade amount.
- While it is open the game waits as it does for the Guide (guide_visible() is true): music plays on.
  On close the game sees no buttons until all are released (main.c pad_hold_off), so B or Back
  doesn't also reach the title menu (Back there = NEW PROFILE).
- Rows (title picture, small font, the menu's columns; focus = black text and the A icon): Name,
  Display (Window/Fullscreen), Vsync, Music, Effects (0-10 bars). D-pad/stick up/down picks, left/right
  or A changes, B or Back closes. Each change applies at once and is saved to settings.ini (never in
  test runs). The master `volume` stays in settings.ini only.
- Name: A opens a letter keypad (A-Z, 0-9, space, case, DEL, OK; START done, B delete, X space,
  Y case, BACK cancel), or type on the keyboard (SDL text input; keyboard-as-controller is off while
  typing). 15 characters, letters/digits/space. game_profile_renamed() keeps the signed-in profile
  (otherwise Check_Profile takes a new name for another gamertag and never reloads); the dialogue
  uses the new name from the next Play.
- Test runs: --port-ui shows and drives it from the route (the game freezes while open, so such a
  route is not a lockstep route).

## Controls (port)
- Any controller: as the original (A, B, X, Y, Start, Back, LB, D-pad, left stick). The game asks for
  XNA's default dead zone (GetState with no GamePadDeadZone), so input.c applies IndependentAxes.
- Unplugging the controller in use (the one last pressed or pushed) brings up the original's CONTROLLER
  DISCONNECTED message, also when others stay connected, as a handheld's own does; one plugged in,
  another one used, or a key ends it. Unplugging one that is not in use does nothing.
- Keyboard: Enter/Space = A, Backspace = B, X = X, Y = Y, P or Tab = Start, Escape = Back, Q = LB,
  arrows or WASD = left stick (arrows also the D-pad). F11 or Alt+Enter: fullscreen.
  With nothing chosen yet (no settings file, no --windowed/--fullscreen), a screen of 1280x800 real
  pixels or smaller, such as the Steam Deck's, starts in full screen; the game is fitted with bars.
- Title menu: B (Backspace) opens Options (port addition; see "Options screen").
- The phone-number keypad (the Xbox keyboard's stand-in): D-pad/arrows + A, or type digits; B or
  Backspace deletes; Start or Enter finishes.

## Checks, by what a change touches
- Per change (what the change can touch):
  - game logic (src/game.c, media.c, assets.c measuring): tests/lockstep.sh tests/routes/smoke.route 3200
    (~1 min); the four-stage route when the change reaches stages/phone/save.
  - loaders (pkg/lzx/xnb/script/audio/video): tests/assets.sh, tests/texcompare.sh, tests/script.sh,
    tests/audio.sh, tests/video.sh as relevant.
  - renderer/program (vk.c, main.c, out.c, input.c, guide.c): tests/gpu.sh on one real GPU (no
    validation), plus tests/pixels.sh when drawing changed.
  - Steam Deck: tests/deck.sh routes (in its container), tests/deck.sh screen (on SteamOS: a player's
    first start on a hidden 1280x800 gamescope screen).
  - controllers (input.c): tests/pads.sh (SDL's virtual controllers: input.c by itself, then routes played
    through it) and lockstep on unplug.route; tests/pads-live.sh (an Xbox 360 pad, a DualSense and a
    Switch Pro Controller through /dev/uinput) only on a PC nobody is using.
  - Several lockstep routes at once: ref/make-ref.sh and make first, then BUILT=1 tests/lockstep.sh each.
- Before a release:
  lockstep on smoke + stages4, texcompare, pixels (lavapipe), gpu.sh on an AMD and an NVIDIA card,
  with Vulkan validation on.

## Dead ends
- The FNA reference on NVIDIA off-screen: SDL's off-screen window can't present Vulkan there, and
  FNA3D's SDL_GPU has no backend on lavapipe. FNA3D's OpenGL on llvmpipe works (tests/run-ref.sh).
- An XMA decoder that needs a patched FFmpeg: stock FFmpeg's xma2 decoder through a RIFF wrapper
  works instead.
- libswscale for the video picture: not needed; src/out.c converts YUV to BGRA itself.
- Window tests without a screen: the off-screen window (SDL_VIDEODRIVER=offscreen,
  SDL_AUDIO_DRIVER=dummy) on a Mesa driver covers the swapchain, the sound callback and
  controllers (tests/gpu.sh).
