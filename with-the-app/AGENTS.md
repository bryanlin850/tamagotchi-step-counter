# Notes for coding agents

This folder is the firmware for the CatWalk egg that works with the app: an ESP32-S3 board
(Waveshare ESP32-S3-Touch-LCD-1.69, revision V2.1) running a step-counting cat that pairs with the
CatWalk iPhone app over Bluetooth and syncs over Wi-Fi. README.md here says what it does. The
firmware that works with no phone is in `../on-its-own`, with notes of its own.

## Build and flash the egg for someone

1. Check for `arduino-cli` (`arduino-cli version`). If it is missing, install it the way the
   platform does it best: `brew install arduino-cli` on a Mac, the install script from
   https://arduino.github.io/arduino-cli/latest/installation/ on Linux, `winget install
   ArduinoSA.CLI` on Windows. Ask before installing anything system-wide.
2. Install the board package and libraries (safe to repeat):

   ```bash
   arduino-cli config init 2>/dev/null || true
   arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
   arduino-cli core update-index
   arduino-cli core install esp32:esp32@3.3.12
   arduino-cli lib install "ArduinoJson@7.4.3" "SensorLib@0.5.1" "GFX Library for Arduino@1.6.9"
   ```

   The esp32 core is a large download (several hundred MB); say so before starting it.
3. Build, from this folder (`with-the-app`):

   ```bash
   FQBN="esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PSRAM=opi,PartitionScheme=custom"
   arduino-cli compile --fqbn "$FQBN" --build-property "tools.ctags.pattern=/usr/bin/true" \
     --build-property "upload.maximum_size=6291456" catwalk_egg
   ```

   On Windows, leave out the `ctags` property (there is no `/usr/bin/true`); it is only needed on
   Apple Silicon Macs without Rosetta. It should end with "Sketch uses about 3,750,000 bytes".
   `PartitionScheme=custom` makes it use `catwalk_egg/partitions.csv` (two 6 MB firmware slots), and
   `upload.maximum_size` is one slot's size.
4. Find the egg: `arduino-cli board list`. It is the one on a `usbmodem` (Mac), `ttyACM` (Linux) or
   `COM` (Windows) port, often listed as "ESP32 Family Device" or with no board name. If there are
   several and it isn't clear which, ask.
5. Ask whether the egg ran the standalone firmware (1.0.x, the one with no app) before. If it did,
   say that it will start over as a new egg with a new cat, and once they agree, erase it first:
   `esptool --chip esp32s3 --port <port> erase-flash` (esptool comes with the esp32 core, under
   `packages/esp32/tools/esptool_py` in `arduino-cli config get directories.data`).
6. Flash it:

   ```bash
   arduino-cli upload --fqbn "$FQBN" -p <port> catwalk_egg
   ```

   About 3.7 MB goes over, so it takes about a minute. This keeps the egg's pairing, Wi-Fi networks,
   cat and settings if it already has them. If the port can't be opened or the chip doesn't answer,
   ask the person to: unplug the board (and its battery, if plugged in); find the BOOT button ("It's
   usually the middle button, but you can also find the button names printed on the back of the
   board."); hold BOOT while plugging the board back in, then let go. Then try again, and when it is
   done, they unplug the board and plug it back in.
7. Check it started: `arduino-cli monitor -p <port> -c baudrate=115200` for a few seconds (if nothing
   shows, ask them to unplug the board and plug it back in). The first lines are
   `=== Lunagotchi <version> (build 0, standard) ===` (the firmware's own name for itself), the
   device id, and a line saying whether the clock chip, IMU, flash, screen and touch are ok. Report
   anything MISSING or FAILED.
8. Tell them what comes next: the screen says SHAKE TO HATCH, and they pair it from the CatWalk app
   on an iPhone (README.md, "Using the egg"). It needs a 2.4 GHz Wi-Fi network.

Don't erase the flash of an egg that is already paired unless the person asks: it forgets its
pairing, its Wi-Fi networks and its steps. Never flash a different board or port than the egg.

## Working on the code

- Paths here are from this folder. `catwalk_egg/src/core` is plain C++17 with no Arduino headers, so it builds and is tested on a
  computer: `make -C test ARDUINOJSON_DIR=<path to ArduinoJson's src folder>` runs every test. Keep
  it passing; add a test for a change in behaviour.
- `catwalk_egg/src/hw` is the board side (the screen's task, NVS and FAT storage, the sensors,
  Bluetooth setup and Wi-Fi). It only builds with arduino-cli.
- The egg talks to the CatWalk backend (`INGEST_URL` in `config.h`) and to the CatWalk app. Don't
  change what it sends or expects (`src/core/ingest`, `sync`, `pairing`, `ota`): the other side
  won't follow, and the egg stops syncing.
- A build of your own is build 0, a development build, which the backend never offers an update
  over Wi-Fi.
- `.ino` files go through Arduino's prototype generator, which this build skips (the ctags
  property): define every function before it is used.
- Screen text is short and plain, in capitals: say what a button does, not how it works.
