# Details

## How the fan decides

coolpad averages the hottest quarter of the chip's temperature sensors and smooths the result.

| Level | Starts | Stops | Speed | If macOS reports serious overheating |
|---|---|---|---|---|
| `silent` | 95 °C for 30 s | below 86 °C for 45 s | 800 to 1000 RPM | 1600 RPM |
| `quiet` (default) | 85 °C for 15 s | below 78 °C for 60 s | 800 to 1600 RPM | 2400 RPM |
| `strong` | 80 °C for 10 s | below 72 °C for 60 s | 800 to 3200 RPM | 3200 RPM |

The fan is also turned off when the Mac sleeps, when you log out, and when coolpad stops.

For your own curve, edit `~/Library/Application Support/coolpad/config`. Changes apply within 30 seconds.

## Lights

`coolpad light heat` turns the strip into a thermometer from 50 °C (blue) to 100 °C (red).
`coolpad light pad` leaves the lights to the pad.
Only the pad's temporary memory is used, so the lighting saved in it is never overwritten.

## Does the pad cool a MacBook?

One test, on a MacBook Pro M5 Pro under a steady load of about 80 W:

| Pad fan | Average chip temperature |
|---|---|
| Off | 89.8 °C |
| 1000 RPM | 90.4 °C |
| 1600 RPM | 89.1 °C |
| 2400 RPM | 89.3 °C |

Those differences are normal wobble. Each speed ran for about 45 seconds in a single pass, so longer sessions, the case or the battery may still benefit.

## What it uses

It is one C program under 100 KB with no dependencies, and takes about 2 MB of memory while running. It needs no admin rights and makes no network connections.
macOS starts it when the pad's USB device (`1532:0f43`, model RC21-0230) appears.

If you press the pad's fan button, coolpad puts its own choice back within about a minute. Use `coolpad set` instead.

## Build it yourself

Needs Apple's command line tools (`xcode-select --install`).

```sh
git clone https://github.com/scotej/razer-coolpad
cd razer-coolpad
make test
make install
```

## USB protocol

The pad takes 90-byte HID feature reports on interface 0. `src/core.h` documents the layout, and `tests/test.c` holds bytes that a real pad with firmware 1.10 accepted.

| Action | Class, command | Arguments |
|---|---|---|
| Set fan speed | `0d 01` | `01 05 rpm/50 00` |
| Fan off | `0d 10` | `00 06 00` |
| Read fan speed | `0d 81` | `01 05 00` |
| Set light effect | `0f 02` | `slot 00 effect ...` (slot 0 temporary, 1 saved) |
| Set 18 LEDs | `0f 03` | `00 00 00 00 11` then 18 RGB triples |

## Other Mac projects

[EnviousCooler](https://github.com/Envious-Labs-LLC/EnviousCooler) (menu bar app), [razerpad](https://github.com/ehog/razerpad) (web dashboard) and [razer-cooling-pad-mac](https://github.com/hbmartin/razer-cooling-pad-mac).
