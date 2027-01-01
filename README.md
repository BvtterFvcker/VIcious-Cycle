# VIcious Cycle

My unofficial, free and open-source fan project for Windows PCs. I make it together with Claude.

I started it in Rust, rewrote it from the ground up, and then moved all of it to C++, piece by piece, while it kept running. After that I went through the whole code again, line by line, and rewrote what was not good enough.

It runs natively on Direct3D 12, with a loader, a translator that turns over 19,000 console shaders into ones your graphics card runs itself, full ray tracing, texture streaming that fits an 8 GB card, sound, controls for pad, keyboard and mouse, and a launcher for all of it.

Everything I fixed and made faster is under [What changed](#what-changed), version by version. My thanks and the outside code are in `CREDITS.md`.

I include nothing to run with it. You bring your own legally obtained files.

## What it does on my PC

A laptop with a Ryzen 9 8940HX, an RTX 5060 with 8 GB, and 24 GB of RAM, on the High preset, shown at 1920x1080 and drawn at 1280x720 with DLSS Quality:

- With the limit at 30: 29.5 fps on average in normal play, without frame generation.
- No limit: 35 fps on average on my test run across the map at 180 km/h, also without frame generation. Its slowest moments are around 19.
- Memory: on that run the game uses about 10 GB of RAM, a little over 11 at most, and stays under 6.5 GB of the card's 8.

## Installing

You need Windows 10 or 11, 64-bit.

### The full release

1. Download `VIcious-Cycle-v4.0.zip` from the [releases page](https://github.com/BvtterFvcker/VIcious-Cycle/releases/latest).
2. Unpack it anywhere.
3. Double-click `VIcious Cycle.cmd`.

### From source

1. Install the [Build Tools for Visual Studio 2022](https://visualstudio.microsoft.com/downloads/) with "Desktop development with C++" ticked.
2. Download the source (Code, then Download ZIP) and unpack it.
3. Double-click `Build from source.cmd`.
4. Double-click `VIcious Cycle.cmd`.

## First start

The launcher asks once for the folder with your own files, then gets everything ready. The first start takes a while; after that it starts right away.

"Run setup" on the Tools page does every step of the first start again in one go: the NVIDIA profile, the Defender exclusion, the 2 MB pages and the shaders. It says what each one does before you press the button, and you can take them one by one.

## Settings

Everything is set in the launcher, and the "?" beside a setting says what it does.

- **High** is the recommended preset: the one I tuned best and the one to use. You get the console's own picture quality and ray tracing. The frame rate has no limit until you set one in the launcher, and with the limit at 30 the frames come evenly.
- **Lowest, Low and Medium** are for weaker PCs and go below the console's picture.
- **Higher, Ultra and Custom** are experimental and need much stronger PCs.

The world keeps real time at every frame rate. When the card's memory is full, far textures lose some detail until there is room again.

A faster processor helps the most, then the graphics card.

An option that reads "Needs your file" uses a file you bring yourself: `build\release\dlss5\nvngx_dlssnr.dll`. One that reads "Not there" has "Get the file" in its list: the launcher gets it from its maker's own page.

## Driving on keyboard and mouse

These work from the start, there is nothing to set up:

- W is the gas. Hold it for full gas, and turn the mouse wheel down while you hold it to give less, 2% a notch. Turn it up for more. The next press is full gas again. Good for slow driving and for moments that need a soft press.
- S is the brake, and reverse once you stand. The mouse wheel works on it the same way.
- In planes and helicopters the wheel works on the keys that set your throttle.

A purple bar over the minimap shows how much gas you are giving, and a white one how much brake. It comes up when you give less than full and fades away by itself.

On the launcher's Controls page you can change the keys and how much one notch is, and turn the bar off. All of it works in first person too.

On foot, R reloads, Q is melee and G takes cover.

## Free camera

F4 lets the camera fly on its own, and F4 or B brings you back.

| | Keyboard and mouse | Controller |
|---|---|---|
| Fly | W A S D | Left stick |
| Look | Mouse | Right stick |
| Up and down | Space and Q | Triggers |
| How fast it flies | Mouse wheel | D-pad left and right |
| Full speed, slow | Hold Shift, hold C | Hold RB, hold LB |
| Slow the world down | Hold the right mouse button and turn the wheel | Click the right stick: 50, 25, 10%, regular |
| Freeze the world, let it go on | Click the wheel | Click the left stick |
| Zoom | + and - | D-pad up and down |

Past 50 m the world loads around the camera. Your character waits unseen where you left them, and comes back when you do.

The camera keeps the speed you set. The purple bar shows it, and a white one shows how fast the world runs. Both fade away after a second, so they stay out of your pictures. The world never runs faster than regular speed, and it goes back to that when you leave the camera.

## Achievements

They pop up in the corner of the picture as you earn them, each with its own icon. The launcher, and F3 in the game, list them all, with how to get them and a bar for the ones under way. Story ones stay hidden until you have them. 45 are my own, and Achievement guide.txt in the folder says how to get each of them.

## Add-ons you own

I include no add-on content. If you own an add-on, turn it on like this:

1. In the `launch` folder, make a text file called `extra-env.txt`.
2. Put this line in it, with the add-on's own Store ID: `VICIOUS_OWNED=<Store ID>`. The ID is in the address of its store page.
3. Save it and start from the launcher.

It stays off until you do this. Only list add-ons you have bought.

## What changed

Everything that matters, version by version. Downloads for each one are on the [releases page](https://github.com/BvtterFvcker/VIcious-Cycle/releases).

- [4.0](#40): reflections, shaders, card work, processor, card memory, stability
- [3.0](#30): texture popping, 1080p on 8 GB, default shaders, first person, free camera, launcher
- [2.0](#20): every part of my code gone over again, achievements, frame pacing, keys
- [1.0](#10): the whole thing, rebuilt in C++

### 4.0

**Picture**

- Car windows: the glass reflection filter is a compute shader with 1,025 dwords of group memory, and my bounds check stopped it at the 512 it declares. Every neighbour past that read as 0, every weight came out 0, and only older frames filled the glass in. The check uses the real size now. Replayed on two captured frames, the share of glass that gets a new reflection went from 0% to 99.7% and 99.6%.
- Wet ground and hard, shiny surfaces had the same fault in their own filter, and have the same fix.
- Multiplications follow the console's zero rule to the last bit, with infinities, NaN and the sign of zero.
- Far textures lose and regain detail by the clock, not by frames: as fast at 30 fps as at 60.
- A video frame that is skipped or not decoded yet shows black, not green.
- The highlight masks are written at the shown size under the game's own upscaler.

**Shaders**

- Mesh shaders: on cards with 32-lane waves, a group of 64, 96 or 128 is one wave that loops over its corners and triangles. What the whole group shares is worked out once, small groups end sooner, and copies of one tree share their work. 6,633 of 6,708 mesh shaders.
- Mesh shaders walk their work once, not twice, and keep what they made.
- The zero test on multiplications is gone wherever range analysis proves that a number is never zero or infinite. 17,196 shaders changed.
- Values no later stage reads are not made or handed on, and two small ones share a slot between mesh and pixel shaders.
- Lookups that are the same for all four pixels of a quad are done once. 9,735 shaders.
- Lane reads go by number and constants are kept together. 1,886 shaders.
- The program that sorts lights into tiles and six far scenery sorters make their halves wait only where they have to.
- Three foliage shaders throw cut-out pixels away before the expensive part, and four more shaders skip the work behind a branch not taken.
- Sizes of smaller mip levels come from halving, and small buffer offsets from one packed list.
- Ray tracing hit shaders take triangle corners from the places the game itself named.
- On NVIDIA the skinning shaders try the form that splits its work better first.
- All the shader steps together: 31.4 fps without them, 34.5 to 34.8 with them, on my test route during development.

**Graphics card**

- A long submission goes out in two parts, so the card starts on the first while the second is still being recorded.
- Barriers name the stages that really read next, not everything.
- Where the card can, shaders write straight into single-plane depth textures (shadow maps, the scaled-up depth). Before, a copy beside each took the writes and was copied back.
- Depth copies nobody reads are never made. A depth texture waits with its copy until it is known who comes next.
- Of buffers that last from frame to frame, only the parts that changed are uploaded.
- Ray tracing structures that only move are updated where they lie.
- Textures are unpacked where they are first used, with more of them at once on cards from 10 GB.
- Texture uploads nobody reads again go through 32 MB of the card's own memory, and one submission takes at most 48 MB of textures.
- Resource tables are filled from the record beside each slot, and an entry is looked up only when a shader reads it.
- Very large indirect dispatches: 98 programs are known, and a new one runs in parts for its first 60 frames.
- The inputs for DLSS are made once, and only while DLSS draws.

**Processor**

- Job system: who waits on whom is counted eight at a time with SIMD. 6 ns where it took 15, and 28 where it took 77.
- When a job ends, the ones that waited for it are fetched before the shared lock is taken, not inside it.
- Eight groups of the game's own math rewritten, each with the same result to the last bit: curves (1.1 to 3.9 times as fast), occlusion tiles (1.3 to 1.8), finished jobs (1.4), bounding spheres (2.3), animation keys (1.2), visibility (up to 1.2), small plants in view (2.2 to 3.5) and finished pieces (1.1).
- Texture streaming runs on a thread of its own. A long job is cut after 3 ms and goes on in the next frame.
- Descriptors of streamed textures are written by their own thread.
- Lookups of streamed geometry no longer wait for each other, nor for the thread that loads the city.
- Optional 2 MB pages for the game's large memory pools.
- No frame limit means none: a hidden wait for 60 fps is gone.
- Traffic distance has its own row, at 50, 75 or 100 percent.
- Rows for how finely people decide, think and move, and for how finely things fall and break. They start at the console's level.

**Card memory**

- When the card is full, city geometry moves to the PC's memory piece by piece and comes back when there is room. On an overfull card that took one test from 8.6 and 6.1 fps to 11.2 and 11.6.
- The streaming pool keeps its size while the game can't give anything back, and grows in slices of about 62 MB, where a step of 248 MB used to need 512 MB free.
- A load the full pool has refused for two seconds is let in, whole or not at all. Small loads keep 32 MB of their own.
- Small buffers share card memory in steps of 256 bytes, where each took 64 KB.
- A texture takes over the memory of an old one of the same size and format.
- Small textures get their room from blocks made ahead, so none is created while the game waits.
- Half empty blocks are cleared only when every texture in them fits elsewhere, and a cleared block rests before it is used again.
- Textures no longer give way while there is room on the card.

**Loading**

- A file the game stands waiting for is read first, and a read that has waited 50 ms goes ahead of the other threads.
- Shaders and files are opened by up to eight threads, not five.
- Black screens run at up to 240 frames a second, and loading doesn't wait for their pictures.
- The thread that loads the city gets its turn when it is late, on processors with fewer than 24 threads.
- Places the scripts name now and then stay loaded in between.

**Stability**

- Vehicles and things without a model, weather that isn't in the table, emptied requests, draws without a pipeline and broken list links no longer end the game. A script that asks for something that is gone reads nothing.
- Full lists turn new entries away. There is room for at least 3,000 whole objects and 60,000 names.
- The list of memory returns holds 262,144 entries a frame. It wrote past its end after the 40,000th.
- More than 255 doors in view are gone through once, not for ever.
- Two threads can't free the same object any more.
- A lost animation lock is found after 15 seconds and passed on.
- The streaming counter never falls below zero.
- Shaders that share code never reach the driver for the first time at the same moment.
- A shader the driver has lost is noticed and made again before the next start.
- Saved pipelines belong to one version of the Direct3D runtime and are made again after a new one.
- A save being written gets up to five seconds to reach the disk when the program has to end. The save before it is replaced only when the new one is whole, and a damaged one is set aside, not written over.

**Controls and sound**

- Very short button presses are never lost, and one that opens a menu doesn't reach the game as well.
- A map marker lands where you clicked.
- Smooth steering with keys, even slow mouse turns, a camera that looks ahead, and 75 percent mouse speed while aiming. Your own settings win.
- Speakers get a speaker mix even with a headset plugged in. Stereo and 5.1 each get their own, and an output that shows up late is found.
- Sounds that belong to a room are there again when you come back to it.

**Other PCs**

- Older Windows 10 versions start: the newer Direct3D runtime is in the package, and binding tables are written in the form that Windows knows.
- Cards without Resizable BAR get card copies of the tables the processor keeps writing.
- A card that can't run the game is named in a message, not a silent exit.
- On cards that aren't AMD's, updates of ray tracing structures go without a flag and a size question they don't need.

**New options, all off until picked**

- First person: its own field of view, seat place for each vehicle, head movement, the feel of driving, and a way in from the controller.
- Ray Reconstruction with a choice of model, and AMD Anti-Lag 2.
- Weather and seasons: pick a weather, rain in free roam, more changing weather, seasons that follow the story, and snow.
- HUD and menu size, the HUD in the middle of a wide screen, and no black bars in cutscenes.
- Sun shadow distance, clearer and calmer water, reflections on rough surfaces, smoother fog and smoke, and softer changes of far models and trees.
- Ray-traced reflection size, distance and smoothing, and how long light keeps its trails.
- Even frame times, a frame limit in the background, and Potato Mode.
- Different keys for each kind of vehicle.

**Launcher**

- One button, Run setup, does the NVIDIA profile, the Defender exclusion, the 2 MB pages and the shaders. Or one by one.
- Sandbox: play on a copy of your story that is deleted afterwards.
- Upscaler rows by their names: Native upscaler (default), No upscaler, DLSS.
- Lowest, Low and Medium keep ray tracing on, at Low.
- Logs are short: speed, warnings and errors.
- About 1,500 lines of dead code went out over 230 files.

### 3.0

**Textures and card memory**

- Textures on roads, signs and buildings no longer change in front of you at speed.
- 1080p fits an 8 GB card: half empty texture heaps are cleared all the time, not only when the card is full. Streamed textures held 1,988 MB on my test drive where they held 1,495.
- Every streamed texture takes only the card memory it needs, about 30 KB less for each larger one.
- The first start at 1080p lays out 520 MB of shared targets, where it took 754.
- Ultra shares the memory of its depth copies: 1.1 GB less.
- Two spare texture heaps stay ready on 8 GB cards, so a cut to a new scene doesn't have to make them.
- A buffer the processor wrote goes up only in the 64 KB pages that changed.
- One refusal for lack of memory no longer makes every later heap a slower, zeroed one.

**Shaders**

- Out of the box you get the game's own shaders, its own upscaler and depth of field. Everything else is a choice.
- The game's own ray tracing and water shaders run: the walk through the console's ray structure is the card's own ray query now, in 397 places.
- Every shader reads constants and raw buffers straight from the root signature. The middle shader took 3.5 percent less time.
- Mesh shaders store results where they work them out: up to 36 percent off a mesh shader, none slower.
- The translator writes shorter programs: 4 to 19 percent off seven pixel shaders on the card.
- Two halves of a console wave that swap values wait once, not twice.
- Sixteen sun shadow pipelines that differed only in depth offset are one.
- Shaders are made and checked before the game opens, and a compile that was cut off goes on where it stopped.
- The compile looks whether the driver still has its own cache, and makes again what is gone.

**Picture**

- No more black specks at night around bright signs. The last pass took the logarithm of a colour a hair below zero.
- No more dark boxes, patches or streaks around cars under lamps at night. Seven shaders read the order of a shadow tile the wrong way round.
- Bullet holes and blood: both halves of a tile reach every wait together.
- The ground on Series X Medium is right. It came out far too bright and smeared.
- The game's own upscaler moves the camera through 18 places, not 8, at two thirds size.
- Glass seen from under water keeps its picture, and water foam finds its own pass.
- No more black bodywork and no floor flicker from an empty constant buffer.
- Half precision rounds like the console at exact halves.
- Brightness no longer jumps when the phone comes up, and phone photos have no white veil over 30 fps.
- Sharpening skips a bad pixel, where it used to spoil the whole block.
- No bright or empty frame when the render size changes.
- Lighting, brightness and occlusion passes wait for what they read.
- On screens that aren't 16:9, frame generation keeps the picture's shape.

**Speed**

- Up to ten recording threads on processors with 24 threads or more.
- My hand-over of what a draw changed is the only one: 40.1 and 40.5 fps on a night street, where the game's own gave 38.9.
- Free room in streamed geometry is found about 13 times as fast.
- Views, constants and root buffers are looked up once a list, not at every draw.
- Textures are registered, made and streamed without holding the lock of all textures.
- A resting worker wakes on its own flag, and finished objects wait in sixteen lines, not one.
- Texture copies are split over the threads, and copies within the card's memory ride along with a list that goes out anyway.
- A read Windows answers at once is unpacked at once by the same worker.
- Textures are unpacked behind the picture, so a burst of them holds up fewer frames.

**Stability**

- The job pool may run dry, waiting events are handed out once, and fast bodies that hit each other are looked up safely.
- Hair, cloth, feet and broken car parts do without a body that is already gone.
- A person, task or place that vanished in the middle of a step ends the step, not the game.
- A broken piece of the map stays out, and a file whose drive went away for a moment is waited for and read again.
- Leaving a pause no longer hangs for half a minute.
- Every index is checked before a ray tracing structure is built from it, and a build's memory stays until the card is done.
- GPU crash reporting in the launcher names what the card was working on.
- The launcher checks your files before a start, and every save knows how many parts it has.

**Sound**

- The decoder is built for AVX2 and gives the same samples to the bit. Two threads decode.
- Only voices that play are visited, and the reverb leaves silent parts out.
- Sound goes on through long frames, is found again after the output was gone, and falls back to plain stereo when an output refuses it.

**Controls**

- Gas and brake on the mouse wheel: scroll while you hold W or S, with a bar over the minimap.
- Melee has its own key, and the reload key only reloads.
- Keys for next and last weapon, headlights, aim in a car, throw, shoulder and dive.
- Presses are kept through long frames, pads can be swapped or lost without stuck motors, and menus are known with any input.

**New**

- First person on foot and in vehicles (F5).
- Free camera (F4) that loads the world in full around itself.
- A mods folder: each file is switched on by itself, after a warning.
- The MFG unlocker is in the package.
- Camera shake and field of view rows.

**Launcher**

- Pages for tools, ray tracing and performance, and a search that finds any setting.
- Copies of your saves before a start, with a page to put one back.
- Updates straight from a zip: only what differs, with one step back.
- Settings to and from a file, past runs, folder sizes, and a report as one zip without names.
- Missing files are fetched from their makers' own pages when you click, and checked by fingerprint.
- Exclusive fullscreen, and a picture in the screen's own shape.

### 2.0

**All of my code, line by line**

- I read and rewrote every part: loader, shader translator, memory, storage, graphics layer, launcher. About 5,900 lines of dead code went out in one step alone.
- Every draw and dispatch waits for its pipeline, and no picture is shown before the card has finished it.

**Picture**

- No more dark 8x8 squares on lit walls. The mask of a light tile can have the same bits as a NaN, and cleaning NaNs away turned it into "no lamps here". Whole numbers are told from floats now.
- No more short bright bars on shaded water. They were in 83 of 159 pictures of one spot, and in 2 of 151 after the fix.
- Lamp shadows are whole: lanes that hand each other values wait for one another, and a tile has room for 48 lamps on Higher and Ultra, not 16.
- Road light at night takes its texture steps above the branches, as it should.
- Textures that stayed blurry sharpen again. The watch only ever looked at the first 256.
- The picture keeps its shape on every screen, with bars where Windows used to stretch it.

**Processor**

- The pass over buffers that shaders pick by index takes 1.3 to 2.3 ms a frame, down from 5.5 to 9.1.
- Long render phases are recorded by several threads, with lighting in five parts.
- A draw looks up only what was set since the last one and sends only constants that changed.
- The mark for a wanted texture is written only where it is missing: 2.3 ns, down from 54 with eight threads.
- Waits use the processor's timed wait where there is one.
- Cleaning up views, slots and old lists happens on threads of its own.

**Graphics card**

- PCs without Resizable BAR: the biggest heap lies in the card's memory now. 9.77 fps became 30.29 on my test drive.
- Barriers ask for no more than they need, and neighbouring tiles are mapped as one.
- Uploads in front of the lists cost the card 0.01 ms a frame, down from 0.13.
- The buffers and structures of a ray tracing build are found in sorted lists.

**Card memory**

- One figure for how much the game may use, read from Windows once a second.
- Whoever is refused memory has what stands unused given back and asks again, everywhere.
- Textures that are only read leave first. Render targets, depth and ray tracing leave last.
- Memory that Windows moved off the card is noticed and brought back.
- Texture heaps of 32 MB on smaller cards, with the smallest free piece that fits.

**Memory and loading**

- A read that waits for room lets others past, and plain reads land in the texture's own memory with no copy between.
- The unpacker is about 1.3 times as fast.
- The start went from 16.7 to 13.7 seconds: finding places in the game's program takes 55 ms, down from 1,009.
- 64 MB stand ready where 160 to 190 did, and a PC short of memory gets its stocks back.
- Nothing of mine is compiled during play.

**Frames**

- One clock for every wait, exact to the moment. At a limit of 30, uneven frames fell from 18 to 12.3 percent.
- With V-sync the limit follows the screen's own beat.
- Frame generation at 5x and 6x is real where the driver offers it, pauses for the menu and restarts by itself.
- Low latency mode is checked every five seconds and switched on again if the driver dropped it.
- Frame generation keeps going while another window is in front.

**Sound and input**

- Sound takes 0.24 ms of processor time a frame, down from 0.67.
- New keys, each on the function the game gives it, with their own sets for walking, driving, menus and the phone.

**New**

- 100 achievements with icons, 45 of them my own, in a list with progress.
- An overlay with a window of its own, and a choice that shows the camera's position.
- A row that turns on Windows HDR for the run.

### 1.0

**The base, rebuilt in C++**

- The loader reads the program, lays it out in memory and connects every system call.
- The shader translator turns over 19,000 console shaders into DXIL, with waves, mesh shaders and ray tracing.
- The graphics layer runs on Direct3D 12: command lists, barriers, tiled and streamed textures, shared memory, async compute and ray tracing.
- Textures, movies and compressed data have their own readers, and storage reads and unpacks on many threads.
- Sound, saves, pads, keyboard and mouse.
- Shaders are compiled before the game opens, on every thread.

**Picture**

- Full ray tracing: shadows, reflections and bounced light.
- High is the console's own level of every setting, on both Series S and Series X.
- Square blocks around people on Higher and Ultra are gone, and so are the coloured dots on ceilings, walls and glass on Ultra.
- Mirrors are sharp and follow their setting.
- No more flicker on still surfaces, nor in bounced light below High.
- Lamp shadow tiles are whole, and far street lamps use their real light shapes.

**Speed**

- Fires and explosions: a frame went from about 50 ms to 200 with fire on screen, because a loop never ended for helper pixels. It ends now.
- Uploads go out with the game's own lists, and submissions are joined.
- Small reads happen without a trip through Windows.
- Ray tracing structures and textures are made beside the drawing.
- Draw records have twice the room.

**Options**

- DLSS from Ultra Performance to DLAA, frame generation, Reflex and frame limits that count the frames you see.
- Six presets from Lowest to Ultra, and a Custom one.
- HDR brightness, black level and menu brightness.
- A performance overlay with graphs for the card and the processor.
- A launcher with settings, key bindings and a report button.

**Update to 1.0**

- The keys do what the launcher says: Space jumps, Shift runs, Ctrl or C crouches, R punches. There are two button layouts, Standard and Classic.

## Legal

- VIcious Cycle is not affiliated with, endorsed by or sponsored by any company.
- I include none of the files you have to bring, and no tools to get, copy or decrypt them. Don't ask me for them.
- You need your own legally obtained copy of whatever you use with it, and you are responsible for following the laws where you live.
- All product names and trademarks belong to their owners.
- I give no warranty, as the license says.

## License

GNU General Public License, version 3: see `LICENSE`. Credits and outside code: see `CREDITS.md`.

The language bar counts only my own code. The outside libraries (`third_party`) and the shader files (`shaders`) are in this repository too, but the bar leaves them out.
