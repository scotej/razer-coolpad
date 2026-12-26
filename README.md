# Razer coolpad for Mac

Use the Razer Laptop Cooling Pad on a Mac, without Razer Synapse.

The fan stays silent until your Mac gets hot. The lights can show how hot it is.

## Install

Paste this into Terminal:

```sh
curl -fsSL https://raw.githubusercontent.com/scotej/razer-coolpad/main/install.sh | sh
```

It asks a few questions, then looks after itself. You need a Mac with an Apple chip (M1 or later).

## Commands

```
coolpad status         see what it's doing
coolpad setup          change your choices

coolpad noise quiet    or silent, or strong
coolpad set 1500       hold one fan speed (800-3200)
coolpad off            keep the fan off
coolpad auto           back to automatic

coolpad light heat     show the temperature on the lights
coolpad light ff8800   any colour, or rainbow, wave, breathe, off

coolpad uninstall      remove it
```

## Good to know

- **It only runs while the pad is plugged in.** Unplug the pad or your dock and it quits by itself.
- **Fan not spinning?** Check the pad's power adapter, then press the power button on the pad.
- **Fan still spinning after you unplug?** Press the pad's power button. Your Mac can't reach it any more.
- **Don't expect a much cooler chip.** In a short test on a MacBook Pro M5 Pro, the pad made no measurable difference to chip temperature. That's why it's quiet by default.
- **It has only been tested on that Mac**, with macOS 27.2. If you try it on another one, please [say how it went](https://github.com/scotej/razer-coolpad/issues).

Fan curves, test results, the USB protocol and building it yourself are in [DETAILS.md](DETAILS.md).

## Thanks

Others worked out how to talk to the pad: [FanControl.RazerCoolingPadPlugin](https://github.com/Benson5650/FanControl.RazerCoolingPadPlugin) (also the one to use on Windows), [OpenRazer](https://github.com/openrazer/openrazer), [OpenBlade](https://github.com/OpenBladeProject/openblade-core) and [cooling-ctl](https://github.com/ekaradon/cooling-ctl) (for Linux).

MIT licence. Not made or endorsed by Razer.
