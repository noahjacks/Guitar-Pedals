# Grunge Wall

An Audio Unit for GarageBand on the Mac. Play one guitar, hear a stack of six: two high-gain amp takes, two distortion-pedal takes, one fuzz take and one clean take. The layout follows the six guitar tracks producer Butch Vig described for Nirvana's "Drain You".

![The Grunge Wall controls](docs/controls.png)

[Demo](docs/demo.wav): a computer-made guitar riff played dry, through one amp, then through the full wall.

## Install
1. Download this repo (Code > Download ZIP), unzip it, and quit GarageBand.
2. Open Terminal, type `bash ` (with a space), drag `install.sh` from the `GrungeWall` folder onto the window, and press Return.
3. Wait for "Done. Grunge Wall passed.", then open GarageBand.
4. Click the guitar track and press B. Click an empty Plug-ins slot, then Audio Units > Noah Jackson > Grunge Wall.

## Controls
| Control | What it does |
|---|---|
| Boogie x2 | Two high-gain amp takes, panned hard left and right |
| Pedal x2 | Two pedal-into-amp takes, panned part way. The menu picks a DS-1 or Rat style |
| Fuzz | One thick, scooped fuzz take in the middle |
| Clean | One clean take in the middle, for pick attack |
| Drive | Distortion on all five dirty takes |
| Tightness | How closely the takes are played together. Lower is looser and bigger |
| Width | 0 is mono, 100 is full stereo |
| Tone | Darker or brighter |
| Gate | Silences hum between notes. Lower it if notes cut off early |
| Speaker | Guitar cabinet tone. Turn it off if the recording already went through an amp |
| Output | Volume |

Works best with a dry guitar plugged straight into an audio interface, with GarageBand's own amp turned off.

These are original circuits in the style of the named gear, not measured copies.

## How it works
Copies of one recording only get louder, not bigger. So each distorted take gets its own wandering delay, which also bends its pitch slightly, plus its own drive and speaker tone. The clean take stays exactly on time. Distortion runs at up to 4x the sample rate to keep it free of digital harshness.

- `Source/WallEngine.h`: all the sound. Start with the comment at the top, then `distort`.
- `Source/Plugin.cpp`: the knobs, the window and the connection to GarageBand.
- `Tests/Tests.cpp`: checks on width, the gate, aliasing, levels and CPU. Build with `-DWALL_TESTS=ON`.

## Remove
Delete `Grunge Wall.component` from `~/Library/Audio/Plug-Ins/Components`, and `~/Library/Caches/GrungeWallBuild`.

## Licence
Free to use, change and share under the [GNU AGPLv3](../LICENSE). Built with JUCE 9.0.7, used under the AGPLv3.
