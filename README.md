# VIcious Cycle

An unofficial, free and open-source fan project for Windows PCs.

Nothing to run with it is included. You bring your own legally obtained files.

## Installing

You need Windows 10 or 11, 64-bit.

### The full release

1. Download `VIcious-Cycle-12-19.zip` from the [releases page](https://github.com/BvtterFvcker/VIcious-Cycle/releases/latest).
2. Unpack it anywhere.
3. Double-click `VIcious Cycle.cmd`.

### From source

1. Install the [Build Tools for Visual Studio 2022](https://visualstudio.microsoft.com/downloads/) with "Desktop development with C++" ticked.
2. Download the source (Code, then Download ZIP) and unpack it.
3. Double-click `Build from source.cmd`.
4. Double-click `VIcious Cycle.cmd`.

## First start

The launcher asks once for the folder with your own files, then gets everything ready. The first start takes a while; after that it starts right away.

## Settings

Everything is set in the launcher, and the "?" beside a setting says what it does.

- **High** is the best tuned preset and the one to use.
- **Lowest, Low and Medium** are for weaker PCs.
- **Higher, Ultra and Custom** are experimental and need much stronger PCs.

A faster processor helps the most, then the graphics card. It was made and tested on a laptop with an 8 GB graphics card and 24 GB of RAM.

An option that reads "Needs your file" uses a file you bring yourself: `build\release\dlss5\nvngx_dlssnr.dll` or `build\release\mfg\MFGUnlocker.dll`.

## Add-ons you own

No add-on content is included. If you own an add-on, turn it on like this:

1. In the `launch` folder, make a text file called `extra-env.txt`.
2. Put this line in it, with the add-on's own Store ID: `VICIOUS_OWNED=<Store ID>`. The ID is in the address of its store page.
3. Save it and start from the launcher.

It stays off until you do this. Only list add-ons you have bought.

## Legal

- VIcious Cycle is not affiliated with, endorsed by or sponsored by any company.
- It includes nobody else's content, and no tools to get, copy or decrypt any. Don't ask for them here.
- You need your own legally obtained copy of whatever you use with it, and you are responsible for following the laws where you live.
- All product names and trademarks belong to their owners.
- It comes with no warranty, as the license says.

## License

GNU General Public License, version 3: see `LICENSE`. Credits and outside code: see `CREDITS.md`.

The language bar counts only the program's own code. The outside libraries (`third_party`) and the shader files (`shaders`) are in this repository too, but the bar leaves them out.
