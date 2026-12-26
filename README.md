# Razer Laptop Cooling Pad control for Mac

**coolpad** runs the [Razer Laptop Cooling Pad](https://www.razer.com/) (RC21-0230, USB `1532:0f43`) on macOS without Razer Synapse.
It sets the fan speed from your Mac's chip temperature, so the pad is silent until the Mac works hard. It can also turn the pad's RGB strip into a thermometer.

```sh
curl -fsSL https://raw.githubusercontent.com/scotej/razer-laptop-cooling-pad-mac/main/install.sh | sh
```

That downloads one small program to `~/.local/bin`, walks you through setup in the terminal, and needs no admin password.
If your terminal then says `command not found`, setup shows the line that fixes it.

- **Quiet by design.** The fan starts late, changes speed slowly and stays low.
- **Nothing runs when the pad is unplugged.** macOS starts coolpad when the pad (or the dock it hangs off) is connected. It quits a few seconds after you disconnect.
- **Tiny.** Plain C, no dependencies, under 100 KB, about 2 MB of memory while running.
- **Your pad's saved lighting is never overwritten.** Only its temporary memory is used.

Needs an Apple silicon Mac. Built for macOS 13 or later; tested on a MacBook Pro M5 Pro with macOS 27.2 and pad firmware 1.10. Reports from other Macs are welcome.

## Commands

```
coolpad status          temperature, fan, lights and any problem
coolpad setup           guided setup; run it again to change your choices

coolpad noise quiet     silent, quiet or strong
coolpad set 1500        hold one speed, 800-3200 RPM
coolpad off             hold the fan off
coolpad auto            back to temperature control

coolpad light heat      thermometer across the strip, blue to red
coolpad light ff8800    one colour; also rainbow, wave, breathe, off
coolpad light pad       leave the lights to the pad

coolpad uninstall       remove everything
```

## How the fan decides

It averages the hottest quarter of the chip's temperature sensors and smooths the result.

| Level | Starts | Stops | Speed |
|---|---|---|---|
| `silent` | 95 °C for 30 s | below 86 °C for 45 s | 800 to 1000 RPM |
| `quiet` (default) | 85 °C for 15 s | below 78 °C for 60 s | 800 to 1600 RPM |
| `strong` | 80 °C for 10 s | below 72 °C for 60 s | 800 to 3200 RPM |

If macOS reports serious overheating, the fan goes straight to 1600, 2400 or 3200 RPM, depending on the level.
The fan is also turned off when the Mac sleeps, when you log out, and when coolpad stops.

For your own curve, edit `~/Library/Application Support/coolpad/config`. Changes apply within seconds, 30 at most.

## Does the cooling pad actually cool a MacBook?

Barely, in the one test done so far. Under a steady load of about 80 W, a MacBook Pro M5 Pro averaged 89.8 °C with the pad off, 90.4 °C at 1000 RPM, 89.1 °C at 1600 and 89.3 °C at 2400. Those differences are normal wobble.
Each speed ran for about 45 seconds in a single pass, so longer sessions, the case or the battery may still benefit.
This is why the default is quiet: on that Mac, more speed only meant more noise.

## Questions

**Can I use the Razer Laptop Cooling Pad on a Mac without Synapse?**
Yes. coolpad talks to the pad directly over USB. Quit any other program that controls the pad first.

**The fan does not spin, but the lights or commands work.**
Check the pad's power adapter and press the power button on the pad. The Mac cannot switch it on. To check, run `coolpad set 1500`, wait 30 seconds, then `coolpad status`. Undo with `coolpad auto`.

**The fan keeps spinning after I unplug the dock.**
The pad holds its last speed as long as its own power adapter is connected, and the Mac can no longer reach it. Press the pad's power button.

**Can I use the buttons on the pad?**
The fan button works until coolpad repeats its own choice, within about a minute. Use `coolpad set` instead.

**Does it need admin rights or special permissions?**
No. It reads the temperature sensors and talks to the pad as a normal user, and it makes no network connections.

**Which program should I use on Windows or Linux?**
See [FanControl.RazerCoolingPadPlugin](https://github.com/Benson5650/FanControl.RazerCoolingPadPlugin) for Windows and [cooling-ctl](https://github.com/ekaradon/cooling-ctl) or [razer-cooling-pad-linux](https://github.com/matthewyjiang/razer-cooling-pad-linux) for Linux.

## Build it yourself

Needs Apple's command line tools (`xcode-select --install`).

```sh
git clone https://github.com/scotej/razer-laptop-cooling-pad-mac
cd razer-laptop-cooling-pad-mac
make test
make install
```

## Protocol

The pad takes 90-byte HID feature reports on interface 0. `src/core.h` documents the layout and `tests/test.c` holds bytes that a real pad accepted.

| Action | Class, command | Arguments |
|---|---|---|
| Set fan speed | `0d 01` | `01 05 rpm/50 00` |
| Fan off | `0d 10` | `00 06 00` |
| Read fan speed | `0d 81` | `01 05 00` |
| Set light effect | `0f 02` | `slot 00 effect ...` (slot 0 temporary, 1 saved) |
| Set 18 LEDs | `0f 03` | `00 00 00 00 11` then 18 RGB triples |

## Credits

The protocol was worked out by others: [FanControl.RazerCoolingPadPlugin](https://github.com/Benson5650/FanControl.RazerCoolingPadPlugin), [OpenRazer](https://github.com/openrazer/openrazer), [OpenBlade](https://github.com/OpenBladeProject/openblade-core) and [cooling-ctl](https://github.com/ekaradon/cooling-ctl).
Other Mac projects worth a look: [EnviousCooler](https://github.com/Envious-Labs-LLC/EnviousCooler) (menu bar app), [razerpad](https://github.com/ehog/razerpad) (web dashboard) and [razer-cooling-pad-mac](https://github.com/hbmartin/razer-cooling-pad-mac).

MIT licensed. Not affiliated with or endorsed by Razer Inc. Razer and Synapse are trademarks of their owner.
