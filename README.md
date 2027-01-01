# VIcious Cycle

My unofficial, free and open-source fan project for Windows PCs. I make it together with Claude.

I started it in Rust, as a megafork: the best of every build, merged into one, and beside that a lot of code that came from no other build, written from research alone. The merges held my code together, but they were bloat too, so I rewrote it all in pure Rust. Then I tried to merge larp, and that is why I translated everything to C++, piece by piece, which is what I build on now. The whole story, and my thanks, are in `CREDITS.md`.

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

The longer list for each version is on its [release page](https://github.com/BvtterFvcker/VIcious-Cycle/releases).

### 4.0

- Car windows, wet ground and shiny surfaces get their full reflection in every frame. A bounds check cut the reflection shaders off at 512 of their 1,025 dwords of group memory, so the pixels around each one counted as nothing and only older frames filled the glass in.
- Shaders: 6,633 mesh shaders run their group as one wave, the zero test is gone from multiplications wherever it is proven not to matter, and lookups that are the same for four neighbouring pixels are done once. Same picture, less work.
- Graphics card: shaders write straight into depth textures, depth copies nobody reads are not made, and big submissions go out in two halves so the card starts sooner.
- Processor: waiting jobs are counted eight at a time, texture streaming has its own thread, and only data that changed is sent to the card.
- Memory: when the card is full, city geometry moves to the PC's memory and comes back, and small buffers share their space.
- Stability: missing models, full lists, broken links and scripts that reach for things that are not there no longer close the game. A save in the making is finished first, and the one before it is kept.

### 3.0

- Textures on roads, signs and buildings no longer change in front of you while you drive fast.
- The game stays inside the card's memory and gives back what nothing shows.
- A broken piece of the map, or a drive that goes away for a moment, no longer ends the game.
- The ground on the Series X profile's Medium preset is right. It came out far too bright and smeared.
- New: first person, free camera, gas and brake on the mouse wheel, copies of your saves before a start, and a search for settings.

### 2.0

- When the card runs out of memory, what stands unused is given back and the request is tried again.
- PCs without Resizable BAR no longer crawl.
- Lamp shadows are whole, and the dark squares on lit walls and the bright bars on shaded water are gone.
- Textures that stayed blurry sharpen again, and the picture keeps its shape on every screen.
- The frame rate limit holds its number exactly, and generated frames are paced better.
- New: achievements, and keys you can change for walking, driving, menus and the phone.

### 1.0

- The first full release.
- An update fixed the keys for jump, run, crouch and punch, so they do what the launcher says.

## Legal

- VIcious Cycle is not affiliated with, endorsed by or sponsored by any company.
- I include none of the files you have to bring, and no tools to get, copy or decrypt them. Don't ask me for them.
- You need your own legally obtained copy of whatever you use with it, and you are responsible for following the laws where you live.
- All product names and trademarks belong to their owners.
- I give no warranty, as the license says.

## License

GNU General Public License, version 3: see `LICENSE`. Credits and outside code: see `CREDITS.md`.

The language bar counts only my own code. The outside libraries (`third_party`) and the shader files (`shaders`) are in this repository too, but the bar leaves them out.
