# Notes for coding agents

This folder is the firmware for the CatWalk egg that works on its own, with no app: an ESP32-S3
board (Waveshare ESP32-S3-Touch-LCD-1.69, revision V2.1) running a step-counting cat. README.md here
says what it does. The firmware that pairs with the CatWalk app is in `../with-the-app`, with notes
of its own.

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
   arduino-cli lib install "SensorLib@0.5.1" "GFX Library for Arduino@1.6.9"
   ```

   The esp32 core is a large download (several hundred MB); say so before starting it.
3. Build, from this folder (`on-its-own`):

   ```bash
   FQBN="esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PSRAM=opi,PartitionScheme=custom"
   arduino-cli compile --fqbn "$FQBN" --build-property "tools.ctags.pattern=/usr/bin/true" catwalk_egg
   ```

   On Windows, leave out the `--build-property` (there is no `/usr/bin/true`); it is only needed on
   Apple Silicon Macs without Rosetta. It should end with "Sketch uses about 8,200,000 bytes". `PartitionScheme=custom` makes it use
   `catwalk_egg/partitions.csv` (a 10 MB app); any other scheme fails the size check.
4. Find the egg: `arduino-cli board list`. It is the one on a `usbmodem` (Mac), `ttyACM` (Linux) or
   `COM` (Windows) port, often listed as "ESP32 Family Device" or with no board name. If there are
   several and it isn't clear which, ask.
5. Flash it:

   ```bash
   arduino-cli upload --fqbn "$FQBN" -p <port> catwalk_egg
   ```

   About 8 MB goes over, so it takes a minute or two. This keeps the egg's cat and settings if it
   already has them. If the port can't be opened or the chip doesn't answer, ask the person to:
   unplug the board (and its battery, if plugged in); find the BOOT button ("It's usually the middle
   button, but you can also find the button names printed on the back of the board."); hold BOOT
   while plugging the board back in, then let go. Then try again, and when it is done, they unplug
   the board and plug it back in.
6. Check it started: `arduino-cli monitor -p <port> -c baudrate=115200` for a few seconds (if nothing
   shows, ask them to unplug the board and plug it back in). The first lines are `=== CatWalk egg <version> (standalone) ===` and a line saying
   whether the clock chip, IMU, flash, screen, touch and painter are ok. Report anything MISSING or
   FAILED.

Don't erase the whole flash unless the person asks: it deletes their cat. Never flash a different
board or port than the egg.

## Working on the code

- `catwalk_egg/src/core` is plain C++17 with no Arduino headers, so it builds and is tested on a
  computer: `make -C test` runs every test (about a minute). Keep it passing; add a test for a change
  in behaviour.
- `catwalk_egg/src/hw` is the board side (FreeRTOS tasks for the screen and the cat painter, NVS and
  FAT storage, the sensors). It only builds with arduino-cli.
- `src/core/catpaint.c` and `src/core/cat_menu_data.h` are shared with the CatWalk iPhone app's
  painter and must keep drawing the same cats; don't change them for style.
- `.ino` files go through Arduino's prototype generator, which this build skips (the ctags
  property): define every function before it is used.
- Screen text is short and plain, in capitals: say what a button does, not how it works.
