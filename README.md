# delta_bdi

## What is this?

This is an ESPHome external component for Delta's BDI-series bidirectional inverters (E4_BDI to E10_BDI), the inverter at the heart of the Ford Home Integration System. It brings much of what Delta's M Professional app shows into Home Assistant, along with a small, deliberately gated set of the app's controls.

It works by using an ESP32 board as a bridge. I used a Seeed Studio XIAO ESP32-S3. The ESP32 talks to the inverter over Bluetooth Low Energy (BLE), just as the app does, and passes everything to Home Assistant through ESPHome. It needs no cloud account, and it doesn't modify the inverter's firmware or hardware.

It uses the inverter's Bluetooth connection rather than its cloud link. The inverter has no local network interface, and its cloud link only sends a snapshot every five minutes. Bluetooth is local, updates about once a second, and keeps working when the internet doesn't.

## Supported inverters

I've only been able to test this on the inverter I own, an E4_BDI. The other BDI-series models should work, but I can't test units I don't have.

| Model | Status |
|---|---|
| E4_BDI | Tested: readings and controls, on system firmware 1.1.37 |
| E6_BDI, E8_BDI, E10_BDI | Untested: should be found and read, but controls stay locked |

What's different on the untested models:
- **Controls are locked.** Changes are only allowed on an inverter whose model and firmware have been verified, which today means an E4_BDI on system firmware 1.1.37. On any other model or firmware, every control refuses and the readings carry on as normal.
- **Ratings differ.** The bigger models handle more power and current, so some readings will be larger. They should come from the same registers, but I can't confirm that.
- **The Bluetooth name may differ.** The bridge looks for a name starting with the model, such as `E8_BDI`. If yours doesn't show up, find its address with M Professional or a scanner app (see Getting started).

If you have an E6, E8 or E10, please open an issue with what works and what doesn't. Include the Fingerprint sensor's value (it holds only the model and firmware versions), and leave out your serial number.

## Getting started

1. Find your inverter's Bluetooth address. Flash [`examples/find-mac.yaml`](examples/find-mac.yaml) to your ESP32 and watch its log for a line starting "Found Delta BDI". It gives the MAC to use. You can also find it in the M Professional app, or with any Bluetooth LE scanner app: look for a device whose name starts with your model, such as `E4_BDI`.
2. Pick a config. [`examples/minimal.yaml`](examples/minimal.yaml) is read-only with the most useful sensors. [`examples/ford-his.yaml`](examples/ford-his.yaml) has every reading, with the controls commented out. Put in your inverter's MAC and your board. Add `delta_bdi_api_key` to your `secrets.yaml`, with its own key: the ESPHome dashboard can make one, or use the generator on ESPHome's [Native API page](https://esphome.io/components/api/).
3. Close M Professional on your phone before you flash: the inverter takes one Bluetooth connection at a time.

Both configs load delta_bdi straight from GitHub:

```yaml
external_components:
  - source: github://aminorjourney/esphome-delta-bdi
    components: [delta_bdi]
```

## Screenshots

Live readings, with a power-flow card:

![Live view: power flow, grid status, frequency, power, running mode and link health](docs/images/live.webp)

A gated change: Acknowledge risk is on, the countdown is running, and the export limit change has been read back from the inverter:

![Gated change: Acknowledge risk on, 48 seconds left, export limit set to 1000 W and confirmed](docs/images/gated-change.png)

The inverter's identity and firmware:

![Identity view: model, installation type, grid profile, fingerprint and firmware versions](docs/images/identity.webp)

Its grid-code settings (read-only):

![Grid code view: voltage and frequency trips, sync window and Volt-Var points](docs/images/grid-code.webp)

The dashboard is in [`examples/dashboard.yaml`](examples/dashboard.yaml), ready to paste into Home Assistant.

## Hardware

Any ESP32 with Bluetooth LE works: the original ESP32, the S3 or the C3. The ESP32-S2 won't, because it has no Bluetooth. The component is built and tested on ESP-IDF.

Tested with a Seeed Studio XIAO ESP32-S3 in a 3D-printed enclosure ([delta-bdi-enclosure](https://github.com/aminorjourney/delta-bdi-enclosure)). The board's U.FL antenna connector goes to an SMA bulkhead connector on the case through a U.FL-to-SMA pigtail, with a 2.4 GHz rod antenna outside. A small heatsink on the chip keeps it cool.

Parts:
- Seeed Studio XIAO ESP32-S3
- U.FL to SMA bulkhead pigtail
- 2.4 GHz SMA rod antenna
- Small heatsink for the chip
- USB-C cable and power (see Power)
- Enclosure: [delta-bdi-enclosure](https://github.com/aminorjourney/delta-bdi-enclosure)

With everything enabled, the build uses about 65 % of the XIAO's flash and 40 % of its RAM.

## Placement

The inverter's Bluetooth is a small ST SPBTLE-RF module inside a metal case, so its signal is weak: put the bridge as close to it as you can. My bridge sits about 4 feet away with a clear line of sight. Over a 24-hour test the signal had a median of −88 dBm, with single readings down to −116 dBm. That's what you'd expect from much further away. Even so, the link never dropped, and data was never more than 1.35 seconds old. (M Professional users report the same: the app has to be within about 5 feet.)

At about −88 dBm the link works but has little to spare. Keep the bridge within a few feet of the inverter, use a proper external antenna and point it towards the inverter. Keep metal and walls out of the way.

The inverter accepts one Bluetooth connection at a time. While the bridge is connected, M Professional can't connect: turn off the Inverter link switch to let the app in.

## Power

In order to continue to work, the device either needs its own battery backup, or to be powered from a 5V source that is capable of surviving a power cut.

I use a 5V supply derived from a PoE splitter, with the PoE switch itself part of a backed-up power circuit in my server room.

A USB-C power bank can work in a pinch, but it isn't a good long-term option. It will eventually run flat, and many power banks switch off when the load is as small as an ESP32's, or can't charge and power the board at the same time.

It's probably a good idea not to update or restart the bridge while mains power is down. Do not change operational modes while the unit is providing power.

## Controls and safety

Out of the box, delta_bdi only reads. Nothing can change on your inverter unless you turn controls on in your YAML, and even then every control starts disabled in Home Assistant until you enable it.

There are two levels.

**Caution controls** (`caution_controls: true`) are the everyday settings the app offers: operating mode, backup reserve, protection limit, export limit, maximum charge and discharge rates, self-consumption start and end, sleep, Solar only, and shutting down the Dark Start Battery. To change one, turn on Acknowledge risk first. That gives you 60 seconds to make one change, and the Seconds left to make gated change sensor counts the time down. Every change is read back from the inverter, and Control status tells you whether it took.

**Danger controls** are settings that could stop your inverter working or break your grid connection: zero export, the utility code, disabling EMS, and grid trip times. You have to type a specific sentence into your YAML to compile them in at all, and list each one you want. To use one, you pick it, then type the code it shows you within 60 seconds.

Please take the Danger controls seriously:
- **They change how your system behaves on the grid.** The utility code and trip times decide when your inverter disconnects from the grid. Your utility approved your system with specific settings, and changing them without its agreement can put you outside your interconnection approval.
- **Some can't be undone from here.** Disabling EMS has no matching "enable" control. Putting it back means the installer or M Professional.
- **Most people never need them.** If you're not sure whether you do, you don't. Leave `danger_controls` out of your config, and none of this is even compiled in.

Whatever the level, a change is refused unless:
- your inverter's firmware is one we've verified (today: system firmware 1.1.37 on an E4_BDI)
- the data from the inverter is fresh
- the grid is connected, so nothing changes while the inverter is powering your home in an outage
- no other change is still in progress

Shutting down the Dark Start Battery is the exception. You use it to power the inverter down completely, for example to do a full system reboot, so it's meant for when mains and DC are off. It skips the grid check and doesn't need Acknowledge risk. Instead, it checks that the AC breaker and DC switch are off.

I'd recommend keeping these controls away from voice assistants and automations: change them by hand, when you mean to.

## Use at your own risk

This is an unofficial project. It isn't made, supported or endorsed by Delta or Ford, and using it may affect your warranty or your agreement with your utility.

It talks to equipment that's connected to your home's electrical supply and the grid. I've built in every safeguard I could, but I can't promise it's free of bugs, and I can't test every model or firmware. Anything you change with it, especially with the Danger controls, is your decision and your responsibility. If you're unsure, ask your installer before you change anything.

## Licence

MIT. See [LICENSE](LICENSE).
