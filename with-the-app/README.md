# CatWalk egg firmware, with the app

A step-counting cat that lives in an egg on your keychain or bag. Shake the egg, pair it with the
CatWalk app on your iPhone, and hatch a cat picked at random from about 16 million looks. The egg
counts your steps all day towards a daily goal, the cat gets hungry and happy with how much you walk
and finds treasures along the way, and your days show up in the app. You can also play with the cat
and set up optional reminders for feeding it and cleaning the litter box.

This is the version that pairs with the CatWalk app over Bluetooth, syncs over Wi-Fi and updates
itself over Wi-Fi. Hatching your cat and rerolling it happen in the app. The version that works on
its own, with no phone, is in [`../on-its-own`](../on-its-own).

## The hardware

- **Waveshare ESP32-S3-Touch-LCD-1.69**, board revision **V2.1** (printed on the board). It has the
  240 x 280 touch screen, the motion sensor that counts steps, a clock chip, a buzzer, 16 MB of
  flash and 8 MB of PSRAM.
- A 3.7 V LiPo battery with the board's MX1.25 plug (1000 mAh lasts days).
- An RTC battery for keeping the board's clock on without using the main battery.
- A USB-C cable that carries data, for flashing.

Older board revisions use other pins for the power latch, the buzzer and the clock; see
`catwalk_egg/config.h`.

## What you need

- The **CatWalk app** on an iPhone. The app is in testing for now, and the guide's flasher gives
  you the link to it once it has installed this version on your egg:
  https://techbryan.com/tamagotchi-guide/flash
- A **2.4 GHz Wi-Fi network** (the board has no 5 GHz radio). An iPhone hotspot works with Maximize
  Compatibility switched on.

## Using the egg

- **Hatching:** a new egg shows SHAKE TO HATCH. Shake it with the screen lit for about four
  seconds and it shows PAIRING with a code. In the app, tap PAIR AN EGG, pick your egg from the list
  (EGG- and four characters), type the code and choose your Wi-Fi network. Then meet your cat in the
  app: reroll it, pick its bow tie and name it. The egg fetches its cat at its first sync and it
  hatches.
- **Home:** the mood bar, the time and battery, and your steps for the day. Tap to pet it.
  MENU has STATS, TREASURES, REMINDERS, DAILY GOAL, UNITS, SOUND and UPDATE. CARE has FEED (shake the
  egg to fill the bowl), CLEAN LITTER, FETCH and PLAY. INFO shows the battery, the last sync and the
  firmware, and PAIR gives the egg another Wi-Fi network from the app.
- **Syncing:** the egg syncs by itself about every two hours with the screen dark, and when you
  reach your goal. To sync now, hold PWR for a second and let go. The daily goal and the reminders
  can be changed on the egg or in the app, and each follows the other at the next sync. The cat's
  name, your height and your time zone come from the app.
- **Updates:** when a new firmware is out, the home screen says UPDATE READY. Tap it, plug the egg
  in and tap UPDATE. Your cat, steps and settings stay. An egg flashed from a build of your own
  isn't offered updates; build the new version and flash it instead.
- **Buttons:** BOOT opens MENU. PWR lights the screen; hold it a second and let go to sync, or hold
  it 5 seconds to switch the egg off, and press it to switch on.
- The screen goes dark after 30 seconds and the egg keeps counting. A hatched egg never switches
  itself off unless the battery is flat; an egg that hasn't hatched yet switches off after two
  minutes.
- **Starting over:** remove the egg in the app. At its next sync it turns back into an egg to shake;
  its steps so far stay on it.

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
arduino-cli lib install "ArduinoJson@7.4.3" "SensorLib@0.5.1" "GFX Library for Arduino@1.6.9"
```

Build and flash, from this folder, `with-the-app` (the port is the `usbmodem` one, or `ttyACM` on Linux, `COM` on
Windows, in `arduino-cli board list`):

```bash
FQBN="esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PSRAM=opi,PartitionScheme=custom"
arduino-cli compile --fqbn "$FQBN" --build-property "tools.ctags.pattern=/usr/bin/true" \
  --build-property "upload.maximum_size=6291456" catwalk_egg
arduino-cli upload --fqbn "$FQBN" -p /dev/cu.usbmodem2101 catwalk_egg
```

The firmware is about 3.7 MB, so the upload takes about a minute.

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

Add the boards URL above under Settings, install **esp32 by Espressif Systems** 3.3.x and the three
libraries, open `catwalk_egg/catwalk_egg.ino`, and set the Tools menu to: Board **ESP32S3 Dev
Module**, USB CDC On Boot **Enabled**, Flash Size **16MB (128Mb)**, PSRAM **OPI PSRAM**, Partition
Scheme **Custom** (the sketch's own `partitions.csv`). Then Upload.

### One file

`tools/build.sh` builds and also writes `build/egg.bin`, the whole flash image for offset `0x0`
(bootloader, partition table and firmware), for tools that flash a single file:

```bash
esptool --chip esp32s3 write-flash 0x0 build/egg.bin
```

Flashing `egg.bin` clears the egg's pairing, Wi-Fi networks and settings, as a new egg. The
`arduino-cli upload` above leaves them alone.

### Coming from the firmware that works on its own (1.0.x)

This firmware lays the flash out differently (two firmware slots, so it can update over Wi-Fi), and
the cat is painted by the app, not on the egg. An egg that ran 1.0.x starts over as a new egg: you
pair it and hatch a new cat in the app. Going back to 1.0.x starts it over too. Flash `egg.bin`, or erase the flash first
(`esptool --chip esp32s3 erase-flash`) and then upload.

## Watching it

`arduino-cli monitor -p <port> -c baudrate=115200` shows what the egg is doing: each screen as a
line of text, the steps, each sync and what it found at start-up.

## What the egg sends

When it syncs, the egg sends its step counts, what you checked off (fed, litter cleaned), the
treasures it found, its battery level and its firmware version to the CatWalk backend, whose address
is `INGEST_URL` in `catwalk_egg/config.h`. It keeps your Wi-Fi passwords in its own flash. The app's
privacy policy is at https://techbryan.com/catwalk/app-privacy.

## The code

- `catwalk_egg/` is the Arduino sketch. `src/core` is the egg's logic in plain C++ (screens, steps,
  care, the games, pairing, syncing and updates), with no Arduino in it; `src/hw` is the board:
  screen, touch, motion sensor, clock, buzzer, flash, Bluetooth and Wi-Fi. `src/art` holds the pixel
  art.
- `test/` runs the logic on a computer: `make -C test ARDUINOJSON_DIR=<ArduinoJson>/src` (needs a
  C++17 compiler and [ArduinoJson](https://github.com/bblanchon/ArduinoJson) 7).
- The same firmware can run a dog egg, which takes walks, so there is a dog in the code too. The
  pet comes from the app at pairing, and the CatWalk app hatches cats. The dog's bark recordings
  aren't in this copy.
- This is a copy of the firmware as I develop it. Some comments point at notes and tools (`docs/`,
  `tools/`, `mock/`) that aren't part of this copy, and the switches in `config.h` for test builds
  (`OTA_TEST`, `SCREEN_TEST` and the rest) need tools that aren't here either.

## How the cat is made

Every cat is the same rig, 20 animations with each pixel labelled by part (fur, stripes, eyes, ears,
nose, bow tie and so on). The app rolls a look from the menu (coat, pattern, colours, eyes, body,
tail), paints the rig in it and sends the egg the finished animations as one file
(`src/core/cat_pack.h`). The egg keeps it in flash and draws from there.

## License

For personal and other noncommercial use: build one, change it and share it, but don't sell it. See
[LICENSE.md](../LICENSE.md) (PolyForm Noncommercial 1.0.0). The fonts are SIL OFL 1.1 (`../licenses/`).
