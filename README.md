# CatWalk egg firmware

A step-counting cat that lives in an egg on your keychain or bag. The egg counts your steps all day
towards a daily goal, the cat gets hungry and happy with how much you walk and finds treasures along
the way, and you can play with it and set reminders to feed it and clean its litter box. It runs on
a Waveshare ESP32-S3-Touch-LCD-1.69 board (revision V2.1) in a 3D-printed case. The build guide is at
https://techbryan.com/tamagotchi-guide.

There are two versions of the firmware. Pick one:

| | [With the app](with-the-app) | [On its own](on-its-own) |
| --- | --- | --- |
| What you need | An iPhone with the CatWalk app, and 2.4 GHz Wi-Fi | Nothing but the egg |
| Your cat | Hatched and rerolled in the app, then sent to the egg | Hatched and rerolled on the egg |
| Your steps | On the egg and in the app | On the egg |
| Settings | In the app or on the egg | On the egg |
| New versions | The egg updates itself over Wi-Fi | Flash it again over USB |
| Version | 1.1.0 | 1.0.11 |

- **With the app** is the one I keep working on. It pairs with CatWalk over Bluetooth and syncs over
  Wi-Fi. The app is in testing and isn't on the App Store yet: for now the way to get it is the
  guide's [flasher](https://techbryan.com/tamagotchi-guide/flash), which shows how once it has put
  this firmware on your egg.
- **On its own** needs no phone, no account and no Wi-Fi. The egg paints its cat itself. It stays as
  it is, apart from small updates: it is at 1.0.11, which adds a PWR tap to sleep the screen, Slovak
  and a 24-hour clock.

You can move an egg from one to the other, but it starts over as a new egg with a new cat each time.

The easiest way to put either on an egg is the guide's flasher, from a browser. To build one
yourself, each folder has its own README with the steps, and an AGENTS.md for a coding agent to do
it for you.

The app's own code isn't in this repository.

## License

For personal and other noncommercial use: build one, change it and share it, but don't sell it. See
[LICENSE.md](LICENSE.md) (PolyForm Noncommercial 1.0.0). The fonts are SIL OFL 1.1 (`licenses/`).
