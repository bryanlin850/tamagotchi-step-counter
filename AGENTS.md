# Notes for coding agents

This repository holds two versions of the firmware for the CatWalk egg, an ESP32-S3 board (Waveshare
ESP32-S3-Touch-LCD-1.69, revision V2.1) running a step-counting cat. Each is a folder with its own
README.md and AGENTS.md:

- `with-the-app/`: pairs with the CatWalk iPhone app over Bluetooth, syncs and updates over Wi-Fi.
  The cat is hatched in the app. It needs an iPhone and 2.4 GHz Wi-Fi.
- `on-its-own/`: no app, no account, no radio. The cat is hatched on the egg.

## Build and flash the egg for someone

1. If the person hasn't said which version they want, ask: "with the app" (they have an iPhone and
   want their steps in the CatWalk app) or "on its own". Say that an egg moved from one version to
   the other starts over as a new egg with a new cat.
2. Read that folder's AGENTS.md and follow it. Its commands run from that folder, not from here.

For "with the app", the app is in testing and not on the App Store yet. If they don't have it, say
that the guide's flasher at https://techbryan.com/tamagotchi-guide/flash shows how to get it after
it installs the firmware, so they may prefer to flash from there.

## Working on the code

The two folders are separate programs that share most of their files' names. Change the one you were
asked about, and run its own tests (its AGENTS.md says how). `with-the-app` is a copy of the firmware
as its author develops it elsewhere, and is replaced whole at each release: a change made only here
will be lost at the next one, so say so when someone asks for one.
