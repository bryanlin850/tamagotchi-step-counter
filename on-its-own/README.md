# CatWalk egg firmware, on its own

A step-counting cat that lives in an egg on your keychain or bag. Shake the egg and it hatches a cat
of its own, picked at random from about 16 million looks. It counts your steps all day towards a
daily goal, gets hungry and happy with how much you walk and finds treasures along the way. You can 
also play with the cat and set up optional reminders for feeding it and cleaning the litter box.

This firmware works on its own. There is no app, no account, no Wi-Fi and no Bluetooth: the egg
draws its cat itself and keeps everything on the board.

The version that pairs with the CatWalk app on an iPhone, syncs over Wi-Fi and updates itself over
Wi-Fi is in [`../with-the-app`](../with-the-app). An egg moved from one to the other starts over as
a new egg with a new cat.

MENU's right arrow opens a second page of yellow settings tiles (also accessible from INFO before
hatching). Tap LANGUAGE to switch between English (default) and Slovak (Slovenčina), and TIME FMT
to switch independently between 12-hour AM/PM (default) and 24-hour time. BACK returns to page one.
Both preferences are saved in flash and do not reset the cat. The clock format applies to the home
clock, reminder times, feeding time and the time-setting screen.
Slovak also uses DD/MM/YYYY in the date editor; English keeps the original month/day/year order.

## The hardware

- **Waveshare ESP32-S3-Touch-LCD-1.69**, board revision **V2.1** (printed on the board). It has the
  240 x 280 touch screen, the motion sensor that counts steps, a clock chip, a buzzer, 16 MB of
  flash and 8 MB of PSRAM.
- A 3.7 V LiPo battery with the board's MX1.25 plug (1000 mAh lasts days).
- An RTC battery for keeping the board's clock on without using the main battery.
- A USB-C cable that carries data, for flashing.

Older board revisions use other pins for the power latch, the buzzer and the clock; see
`catwalk_egg/config.h`.

## Using the egg

- **Hatching:** shake the egg with the screen lit for about four seconds. Meet your cat: REROLL
  brings a whole new cat (three times), KEEP keeps it. Then pick its bow tie, your daily goal
  (5,000 to 30,000 steps), food and litter reminders (off unless you turn them on), your height (for
  the distance walked), and today's date and time. The egg cracks open and it comes out.
- **Home:** the mood bar, your streak, the time and battery, and your steps for the day. Tap to pet it.
  A day keeps the streak when you reach your goal or fill the mood bar; from 6 PM a red "!" on the
  flame means today hasn't kept it yet.
  MENU has STATS, TREASURES, REMINDERS, DAILY GOAL, TIME, HEIGHT, UNITS and SOUND. CARE has FEED
  (shake the egg to fill the bowl), CLEAN LITTER, FETCH and PLAY. INFO shows the battery, age
  and the firmware, and RESET EGG starts over with a new egg (your steps stay).
- **Buttons:** BOOT opens MENU (labelled MENU beside the button). On the home screen, a short PWR
  press sleeps the display immediately (SLEEP), or wakes it if dark. Elsewhere, PWR retains
  its original behavior (Back where available). Steps keep counting while the display sleeps.
  Hold PWR 5 seconds to switch the egg off, and press it again to switch on.
- The screen goes dark after 30 seconds and the egg keeps counting. A hatched egg never switches
  itself off unless the battery is flat; an egg that hasn't hatched yet switches off after two
  minutes dark.

## Flashing it

### The quick way: a coding agent

Open a coding agent (Claude Code, for example) on your computer with the egg plugged in, and paste:

> Clone this repository, read AGENTS.md, then build the firmware and flash it to the CatWalk egg
> that is plugged in over USB.

### By hand, with arduino-cli

Install [arduino-cli](https://arduino.github.io/arduino-cli/latest/installation/), then once:

```bash
arduino-cli config init
arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
arduino-cli core install esp32:esp32@3.3.12
arduino-cli lib install "SensorLib@0.5.1" "GFX Library for Arduino@1.6.9"
```

Build and flash, from this folder, `on-its-own` (the port is the `usbmodem` one, or `ttyACM` on Linux, `COM` on
Windows, in `arduino-cli board list`):

```bash
FQBN="esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PSRAM=opi,PartitionScheme=custom"
arduino-cli compile --fqbn "$FQBN" --build-property "tools.ctags.pattern=/usr/bin/true" catwalk_egg
arduino-cli upload --fqbn "$FQBN" -p /dev/cu.usbmodem2101 catwalk_egg
```

The firmware is about 8 MB (5.5 MB of it is the cat rig the egg paints its cats from), so the upload
takes a minute or two.

If it can't find the board:

1. Unplug the board (and its battery, if plugged in).
2. Find the BOOT button. It's usually the middle button, but you can also find the button names
   printed on the back of the board.
3. Hold BOOT while you plug the board back in, then let go.
4. Try again.
5. When it is done, unplug the board and plug it back in.

The `ctags` property is needed on Apple Silicon Macs without Rosetta and is harmless on other Macs
and on Linux. On Windows, leave it out: Windows has no `/usr/bin/true`.

### By hand, with the Arduino IDE 2

Add the boards URL above under Settings, install **esp32 by Espressif Systems** 3.3.x and the two
libraries, open `catwalk_egg/catwalk_egg.ino`, and set the Tools menu to: Board **ESP32S3 Dev
Module**, USB CDC On Boot **Enabled**, Flash Size **16MB (128Mb)**, PSRAM **OPI PSRAM**, Partition
Scheme **Custom** (the sketch's own `partitions.csv`). Then Upload.

### One file

`tools/build.sh` builds and also writes `build/egg.bin`, the whole flash image for offset `0x0`
(bootloader, partition table and firmware), for tools that flash a single file:

```bash
esptool --chip esp32s3 write-flash 0x0 build/egg.bin
```

Flashing `egg.bin` clears the egg's settings and its cat, as a new egg. To update an egg and keep its
cat, flash the parts instead (the `arduino-cli upload` above does this), which leave the settings
alone:

```bash
esptool --chip esp32s3 write-flash 0x0 build/catwalk_egg.ino.bootloader.bin \
  0x8000 build/catwalk_egg.ino.partitions.bin 0x10000 build/catwalk_egg.ino.bin
```

## Watching it

`arduino-cli monitor -p <port> -c baudrate=115200` shows what the egg is doing: each screen as a
line of text, the steps, and what it found at start-up.

## The code

- `catwalk_egg/` is the Arduino sketch. `src/core` is the egg's logic in plain C++ (screens, steps,
  care, the games, the cat roller and painter), with no Arduino in it; `src/hw` is the board: screen,
  touch, motion sensor, clock, buzzer, flash. `src/art` holds the pixel art and the cat rig.
- `test/` runs the logic on a computer: `make -C test` (needs a C++17 compiler; about a minute,
  most of it the painter drawing cats). `LUNA_SCREENS_DIR=<folder> make -C test` also writes the
  screens it goes through as `.ppm` pictures.
- `tools/make_rig_data.py` and `tools/make_cat_menu.py` write `cat_rig_data.c` and `cat_menu_data.h`
  from the rig and the menu of looks.

## How the cat is made

Every cat is the same rig, 20 animations with each pixel labelled by part (fur, stripes,
eyes, ears, nose, bow tie and so on). Hatching rolls a look from the menu (coat, pattern, colours,
eyes, body, tail) and the painter (`src/core/catpaint.c`) draws the rig in it. MEET shows its idle
animation as soon as its first frame is drawn; once you pick the bow tie, all 20 animations are
painted in the background while you set the egg up, kept in flash, and drawn from there ever after.

## License

For personal and other noncommercial use: build one, change it and share it, but don't sell it. See
[LICENSE.md](../LICENSE.md) (PolyForm Noncommercial 1.0.0). The fonts are SIL OFL 1.1 (`../licenses/`).
