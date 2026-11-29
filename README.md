# GimliDS
![image](./arm9/gfx_data/intro.png)

GimliDS is a C64 Emulator for the DS/DSi and is copyright (c) 2025-2026 Dave Bernazzani (wavemotion-dave)

As GimliDS is a port of the Frodo emulator for the DS/DSi/XL/LL handhelds,
any copying or distribution of this emulator, its source code and associated
readme files, with or without modification, are permitted per the original 
Frodo emulator license shown below. Hugest thanks to Christian Bauer for his
efforts to provide a clean open-source emulation base for the C64.

Numerous hacks and 'unsafe' optimizations have been performed on the original 
Frodo emulator codebase to get it running on the small handheld system. You 
are strongly encouraged to seek out the official Frodo sources if you're at
all interested in this emulator code.

The GimliDS emulator is offered as-is, without any warranty.

# Donations Welcome (but never required!)

These hobby emulators have been a labor of love. An embarassing amount of development time has gone into it as I've strived to provide an enjoyable retro experience on the DS handheld. It's free to use and always will be, however if you feel inclined to buy me a virtual coffee for the effort, that would be beyond amazing!

[<img src="https://github.com/user-attachments/assets/ab67686c-2168-46a3-b39f-77b5f5fef5d0">](https://ko-fi.com/wavemotiondave)

## Features

  * Commodore 64 with full 6510 CPU emulation, 64K of base memory, VIC II and SID chip rendering
  * PAL emulation at 50Hz provides the wide support for the C64 gaming scene.
  * REU-1764 emulated with 256K of expanded memory
  * D64 disk file support for two 1541 drives (8, 9) with TrueDrive emulation optional (slower but compatible).
  * CRT cartridge file support with writeback for EasyFlash (flash sectors) and GMOD2 (serial EE)
  * Virtual touch-screen keyboard to replicate the C64 look and feel
  * Full key mapping of C64 Keyboard / Joystick to any of the main DS keys
  * Save/Load state so you can pickup gameplay right where you left off

## BIOS Files

You must have original Commodore BIOS files to run this emulator. Place them in /roms/bios or /roms/c64
and be sure they are named exactly as follows:
```
  * KERNAL.ROM   8K  with CRC32=dbe3e7c7 (901227-03)
  * BASIC.ROM    8K  with CRC32=f833d117 (901226-01)
  * CHAR.ROM     4K  with CRC32=ec4272ee (901225-01)
  * 1541.ROM    16K  with CRC32=899fa3c5 (251968-03)
```

## Controls

  * Left Trigger + DPAD - Scale the screen in the X and Y directions
  * Right Trigger + DPAD - Offset the screen in the X and Y directions
  * START - Issue the infamous LOAD "*",8,1 (be sure the emulator is at the READY prompt)
  * SELECT - switch between port1 and port2 that the joystick is in
  * D-Pad - Joystick directions
  * A is normally FIRE but can be remapped in Configuration
  * B is normally mapped to Joy Up to help with games in which you jump but can be remapped
  * X is normally SPACE but can be remapped in Configuration
  * Y is normally mapped to RETURN but can be remapped in Configuration
  * Pressing and holding both shoulder buttons together will 'Turbo Warp' the emulator (runs as fast as it can until you release).

![image](./pngs/keyboard.png)

## Emulator Use

To use GimliDS you launch GimliDS.NDS on your DS/DSi/XL/LL. Please note that if you are running from an R4 card (or similar), you 
will be running in 'Compatibility' mode that keeps the CPU at the slower 67MHz. While GimliDS will run, it must use some level 
of light frameskip to get full speed gameplay. If you're running from the SD card on a DSi/XL/LL with something like Twilight Menu++
or Unlaunch - you will be happy to know that you are running at 134MHz and there will be no frameskip and the audio will sample at 
twice the normal rate and generally sound smoother.

When you first launch the emulator (provided you have the BIOS files in the right place), you will be greeted by the CBM BASIC 
and the famous READY prompt:

![image](./pngs/startup.png)

From here, use the DISK ICON to load up a new game from a .d64 file. Once mounted, get back to the main emulation (exit the menu)
and press the START button to automatically type in the disk load command:  LOAD "*",8,1 and RUN the game.

The *C=* key (lower right) will let you set the configuration for the game, save/load game states, etc.

And be sure to understand the SELECT key on the DS... that swaps Joystick Ports and you will be using that a LOT as every game seems to
use a different port... and sometimes the game loaders/crackers use one port when the game uses the other port. You'll get used to it.

Also understand that the DS screen resolution of 256x192 is not ideal for the Commodore screen output resolution of 320x200 plus the borders.
To that end, you will be using the L/R shoulder buttons with the D-Pad to scale and offset the screen to get it to look as good as you can.
When you save your configuration for that game, it will remember the scale/offset values you last used. Also, experiement with remapping one
of the DS keys to 'PAN UP' or 'PAN DOWN' which can be used to temporarily shift the screen by 16 pixels up/down and then the system will
smooth scroll that back into place. That works really well for games that have a high score or status indicator at the very top or bottom
of the screen... you can enjoy nearly full resolution output and just occasionally hit a PAN UP/DN button to see your score. Experiment and
have fun - just like we did in 1982!

There is also a mechanism to temporarily zoom the screen to a 1:1 ratio. Assign "TOGGLE ZOOM" to any key in configuration and when you press
that key, the screen will shift into zoomed 1:1 mode for easy text reading. Of course, some of the top/sides will be cut-off but you can use
the L/R shoulder buttons to pan around if needed. Press the same TOGGLE ZOOM button again and the screen will snap back to the pre-zoom settings.

Lastly, a few games use custom loaders that require you to enable 'True Drive'. Be warned that True Drive will render the floppy driver at 
a speed that is comparable to the original Commodore 1541 floppy drive - that is: extremely slow. It could take 2-5 minutes to load a game
this way. But if the game requires it, that's your only option. Recommended to snap out a Save State so you don't have to repeat the loading.

Speaking of custom/fast loaders - if the game offers you the ability to disable the fastloader, then DISABLE it! The standard loader is highly optimized 
in the emulator itself and custom/fast loaders are only going to cause you problems.

![image](./pngs/mainmenu.png) ![image](./pngs/options.png)

![image](./pngs/diskmenu.png) ![image](./pngs/cartmenu.png)

## Cartridge Support

GimliDS supports the more common Cart Types up to 1MB. Included here is:

  * Standard 8K
  * Standard 16K
  * Ultimax Carts (8K or 16K)
  * Final Cartridge III up to 256K
  * Action Replay Carts (v4.x, 5.x) up to 32K
  * Super Game Carts up to 64K
  * FunPlay/PowerPlay Carts at 64K
  * Westermann Carts at 16K
  * Comal80 Cart 64K
  * Dinamic up to 128K
  * C64 Games System up to 512K
  * Ocean up to 512K
  * Magic Desk up to 1MB
  * EasyFlash up to 1MB with 256b RAM and Flash Write support
  * GMOD2 up to 512K with 2K of Serial EE write support
  * Magic Desk 16K (aka Magic Desk 2) up to 2MB on DSi or above only

This should cover a wide number of carts - recommend you seek out the OneLoad64 cart archive.

## Regarding Accuracy

Obviously the emulator is not perfect. It's doing what is known as 'line emulation' - meaning that it executes 1 line of CPU, 1 line of VIC graphics, 1 line of SID music, etc. 
In the PAL world, there are 312 scanlines - of which 200+ are 'visible' on screen. This is fairly typical for my emulators - and many emulators in general. But it's not 
perfectly accurate - as things can change mid-scanline. And for the C64, some cool effects can be done by careful timing of when certain peripherals (video, sound, etc) are accessed.

To that end - many games don't try to pull off these fancy tricks - and will play reasonably perfectly on the emulator.

But some games use these tricks to a lesser or greater extent. This can result in small graphical glitches (things like a flickering / unstable line near the top or bottom of the playfield) to more extensive 'garbage' on screen or poor audio/music output.

Until I can gain a better understanding and try to improve the emulation (without going FULL cycle-accurate which will cripple the emulation speed), there are some tricks we can pull to help. One of them is the 'CPU Adjustment' settings in the Configuration (set on a per game basis).

CPU Cycles adjust ranges from +10 cycles to -2 cycles with the default being +0 (no adjustment). This gives the C64 CPU extra cycles to play with on a per-scanline basis. As the beam races down the screen, the CPU and the VIC/SID can get slightly out of alignment... and making an adjustment can help. But be careful - too much adjustment and you're running "out of spec" and could crash the game. 

How would this work... well, if you're not experiencing any weird graphical glitches, you should NOT touch the setting. But let's take Gauntlet which has a slight flicker/flash of the P2 'G' in the lower left of the screen. This kind of flicker is indicative of a timing issue. By pushing the CPU CYCLES adjustment to +2 or +3, the flickering lessens. If you push to +5 it goes away and the screen is nice and stable. You should adjust only as much as is needed to achieve the effect and NO more. 

In general, if you have a scanline instability/flicker near the top of the screen, use slightly negative CPU adjustment values. If the glitch is towards the bottom of the screen... use a slightly positive adjustment value.

## Specific Game Hacks

To get some of the more popular games running as good as possible on the venerable DS, here is a list of things you might try (all of the ones below should be auto-detected and patched by the emulator depending on how you named your game files).

  * Gauntlet - set the CPU CYCLES to +5 to eliminate graphical glitches on 'G' font.
  * Bruce Lee - set the CPU CYCLES to +6 to minimize graphical line-based glitches.
  * LED Storm - set CPU CYCLES to +4 to eliminate top line graphical glitch.
  * MR HELI - set the CIA CYCLES to +120 FRAME (not CPU CYCLES!!)
  * Flying Shark - set CIA CYCLES to +1 SCANLINE (not CPU CYCLES!!) - score area will be closer to correct but still a bit glitchy.
  * Turrican I - Due to slight timing inaccuracies, it's not normally possible to start the game but for this game only press and hold the SELECT button to get into the game proper (game will run at proper speed).
  * Turrican II - requires True Drive enabled (or load from cart).
  * Lode Runner - requires True Drive enabled (or load from cart).

## Acknowledgements

  * The opening jingle was done by DeNL and comes courtesy of the royalty free jingles at pixabay.
  * The dwarf icon on the title screen was submitted online by 'anonymous' to an artwork site. If this is yours and you would like to be credited, please contact me.
  * Christian Bauer - Original Frodo author - without whom none of this exists!
  * Troy Davis(GPF) http://gpf.dcemu.co.uk - FrodoDS initial porter and others who have contributed over the years.
  * Wintermute and the contributors for devkitpro and libnds.
  * djleviticus for his time and efforts in helping shake out some bugs during the beta testing.

## Why GimliDS?

Well - this is not entirely a classic Frodo emulator but is clearly derived from those sources. Mainline Frodo has taken many great steps forward in recent years to be 
more accurate and generally is a couple of full notches above where this port sits. My emulator is largely taken from older DS ports that used Frodo 4.2 (circa 2007) as
a codebase and numerous tweaks and hacks were done to get it running on the venerable DS hardware. I've taken that and tried to back-port some of the newer Frodo mainline
improvements but also add my own tweaks and hacks to make it fully playable on the little handheld. As such, the GimliDS naming is a clear nod to the original emulator
but also distinguishes it as a bit rough around the edges...

## Original Frodo Copyright
```
Frodo Copyright (C) Christian Bauer

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
```
## Change Log
Version 1.8a release 29-Nov-2026 by wavemotion-dave
  * SID can now handle multiple writes per scanline. The timing isn't perfectly accurate but at least no SID writes get lost. This improves sound quality slightly.
  * SID filter mode changes no longer produce a click/pop.
  * Minor optimizations to squeeze out as much as possible from the emulation to pay for the above SID improvements.

Version 1.8 release 28-Nov-2026 by wavemotion-dave
  * SID now has timestamped write queue. This prevents dropped or jittered notes and the half-updated pitch/filter races that likely caused stray beeps and harsh noise.
  * SID now uses band-limited oscillators: PolyBLEP on saw and pulse edges cut aliasing energy by roughly 15–19 dB. Hard-sync resets now land at the exact sub-sample position, which added about 9 dB more once PolyBLEP was on.
  * SID now uses a real 23-bit LFSR, which is darker at high pitches and handles more than one clock per sample. "Voice 3 off" now only mutes the output, so the oscillator keeps running as a sync or ring source.
  * SID adds a loud-chord limiter and housekeeping: a soft knee (SID_SOFTCLIP) replaces the hard clip and gave about 4 dB less high-frequency distortion on clipped chords.
  * Sprite rendering and video copy loops optimized to gain back about 10% CPU which offsets the SID improvements (with a little extra CPU power to spare!).
  * DS-Lite upgrades from 19.5KHz to 24KHz on SID output to improve sound.

Version 1.7a release 22-Oct-2026 by wavemotion-dave
  * Hotfix for DS-Lite/Phat save of configuration and save states. Compression algorithm could run out of memory!

Version 1.7 release 14-July-2026 by wavemotion-dave
  * Improved cold memory initialization for better accuracy.
  * Fix for Turrican to allow SELECT to work to get past title screen.
  * Fix for EasyFlash cart loading to default to 16K despite what ROM header says.
  * Improved CPU1541 Drive 2K RAM mirror handling
  * Improved SD Card flush so that disk files write-back immediately (so if you power off your DS the file will be properly saved)

Version 1.6 release 10-Dec-2025 by wavemotion-dave
  * New 50Hz True Sync mode which changes the DS native 60Hz refresh to a 50Hz refresh and syncronizes the emulation to provide a nearly tear-free experience.
  * New Favorites system implemented - press SELECT on game select to toggle LIKE/LOVE.
  * Improved CPU timing accuracy for 'borrowed cycles', floppy cycles, etc. More games run more correctly.
  * Improved SID emulation timing - DS-Lite gets a nice sound improvement and fixed bug on DSi for improved rendering.
  * Major reworking of configuration options, all config options are reset with this release.
  * Configuration changes allow you to press and hold the D-PAD to make rapid changes of things like key maps.
  * Pressing X in configuration allow restoring of factory defaults for that game only.
  * New CIA timer adjustment for slight tweaks that some games need (e.g. Flying Shark, Mr. Heli)
  * New FLOPPY timer adjustment for slight tweaks that some games need (e.g. Dragon Wars now runs)
  * Reverted CPU Adjustment to +0 (the +3 was too aggressive for some games - such as the new Sherwood!).
  * Turrican I now works... press the DS SELECT key and hold for 1-2 seconds to get past the title screen.
  * Fixed DS guru meditation (crash) error on some disk loads (fixes games like Barnsley Badger loading).
  * Slight tweaks to disk icon graphics for read/writes.
  * Slight optimization for another frame of performance.
  * Numerous other small improvements that time forgets.

Version 1.5 release 08-Oct-2025 by wavemotion-dave
  * Added Ultimax support plus the first pass at some of the Freezer carts.
  * Improved speed almost 15% across the board - helps DS-Lite run at the right speed and DSi gets additional sound improvements.
  * Improved floppy icon handling - cosmetic change only on green/blue/red LED handling.
  * Other minor tweaks and improvements under the hood as time permitted.

Version 1.4 release 29-Sep-2025 by wavemotion-dave
  * Easyflash now supports flash writes with auto-persist to the SD card.
  * GMOD2 cart type (60) supported with Serial EEPROM write to the SD card.
  * Fixed Game Config so it properly restores the configuration last saved (oops!) - old configurations will be reset.
  * Changed default keymap... B is now UP for help with platform/jumping games, X is SPACE typical for C64 games that need 2 buttons.
  * Improved SID emulation on the DSi or above with the extra CPU horsepower.
  * Improved keyboard screen dim handling.
  * Fix .gss Save State names for cartridges.
  * Save state tweaks and fixes. Old save states will be reset.
  * Disk and Cartridges can be marked as read-only on a per game configuration basis. Use DISK/FLASH options.
  * For the DSi and above (with the extra memory), 2MB MagicDesk 16K carts are supported (mainly for SNK vs Capcom - Stronger Edition)
  * Added PAN LEFT / PAN RIGHT options to map keys to slide the screen left/right during gameplay.
  * Other minor tweaks under the hood.

Version 1.3 release 18-May-2025 by wavemotion-dave
  * New global options with a number of new configurations (dim screen, default buttons, etc).
  * Added ability to swap LCD screens on the main Commodore menu.
  * Slight extension of vertical pixel resolution for some games that utilize more raster lines (Gaplus, etc). 
  * Minor cleanup and refactor under the hood for improved maintainability and slight performance tweaks.

Version 1.2 release 16-May-2025 by wavemotion-dave
  * Added new DIAGONALS joystick mode for a few Q-Bert clones.
  * Slide-n-Glide joystick mode made more responsive.
  * Extended visual display by 4 pixels for a few games that utilize long screen renderings.
  * Minor tweaks and efficiency improvements under the hood.

Version 1.1 release 11-May-2025 by wavemotion-dave
  * Fix to CIA vars initialization so games like Chuckie Egg start properly.
  * Fix to TOD clock counters (previous versions would not clock at all... fixes some utilities mostly).
  * Improved REU handling for a bit more speed (gain of 1-2 frames on REU games)
  * Improved VIC handling for a bit more speed (gain of 1-2 frames across the board)

Version 1.0 release 09-May-2025 by wavemotion-dave
  * Added TOGGLE ZOOM button map to scale screen 1:1 temporarily (to make text games readable)
  * Another proper fix for CPU jump commands not handling the extra cycle it takes.
  * Fixed CPU zero-page wrap so it's accurate.
  * Added 256K REU-1764 support. Still quite preliminary.
  * A bit of polish and cleanup for the big first release!

Version 0.9d release 06-May-2025 by wavemotion-dave
  * Added ability to remap the British Pound (£) symbol to one of the other rare missing keys (left arrow, up arrow, C=)
  * Fix for CPU jump commands not handling the extra cycle it takes.
  * All carts insertions do a proper reset so that we don't lock up when switching carts.
  * Minor cartridge accuracy improvements - new LED added to cart icon for EasyFlash loading.

Version 0.9b/c release 05-May-2025 by wavemotion-dave
  * Pressing L+R shoulder buttons together is WARP mode (run emulator fast while the buttons are held)
  * Improved L/R + DPAD scale/offset (so it doesn't also produce joystick input at the same time)
  * Minor tweaks to TrueDrive mode for improved cycle accuracy
  * CRT and PRG Cartridge support. Most popular game-based formats are supported. Use the new CART icon.
  * 0.9c hot-fix release fixes the Cartridge Menu graphic and adds a bit more speed for the DS-Lite.

Version 0.9a release 02-May-2025 by wavemotion-dave
  * Fixed TrueDrive loading so it doesn't alter the CPU speed (for games like Pang which were playing quite 'uneven').
  * Bumped up volume of the SID output by 50% (was too quiet)
  * Improved 1541 Drive emulation - mostly in the GCR and IEC areas. Nothing noticeable but should be more accurate.
  * Fixed write floppy icon color (instead of the usual green, will flash blue).
  * Tweaks to C64 keyboard graphic to be more authentic.

Version 0.9 release 30-Apr-2025 by wavemotion-dave
  * New and improved key mapping - including the new Slide-n-Glide joysticks handling.
  * SID filtering improved for better audio rendering (Space Taxi voice heard!).
  * Faster across the board - even the DS-Lite/Phat is now running at (or close to) full speed.
  * Fixed joystick handling so we sample at the correct rate - smoother motion on screen.

Version 0.8 release 27-Apr-2025 by wavemotion-dave
  * First public beta released!

