# Netatmo Weather for Flipper Zero

![App icon](icon.png)

An unofficial app that receives the modules of a **Netatmo Weather Station** on
869.0 MHz with the Flipper's internal radio. It never transmits.

| Device | Shown |
| --- | --- |
| Outdoor module | temperature, humidity |
| Additional indoor module | temperature, humidity, CO2 (needs [calibration](#co2-calibration)) |
| Wind gauge | speed, direction, highest value |
| Base station | its modules |
| Radiator valve (experimental) | room and target temperature, demand for heat, opening |
| Thermostat (experimental) | target temperature |
| Others, e.g. rain gauge | raw bytes, as their format is unknown |

The base station sends its own readings over Wi-Fi, so the app cannot receive them.

Tested with Unleashed 098, one station and three modules. The wind gauge was only
tested with a published frame.

## Usage

Copy the `.fap` file from
[Releases](https://github.com/orbman7/flipper-netatmo-weather/releases) (official
firmware and Unleashed) to `apps/Sub-GHz/` on the SD card. For other firmware,
[build it yourself](#build-and-test). The first readings can take a few minutes.

| Control | Action |
| --- | --- |
| Up/Down | Select a device |
| Right (list) | Next screen: temperature, CO2, [locate module](#locate-module), module status |
| Left (list) | Previous screen; from the first one, [Config](#config) |
| OK / Back | Open details / go back |
| Right / Left (details) | [Trends](#trends-and-history) / [CO2 calibration](#co2-calibration) of an indoor module |
| OK (trends) | Change the period |
| Hold OK (list) | Clear the list |
| Hold OK (details) | [Name, remove or block](#names-and-blocked-devices) the device |

Signs in the list:

- `O` outdoor, `I` indoor, `W` wind, `B` base, `V` valve, `T` thermostat, `M` module
  without a full reading yet, `?` unknown.
- Small clock: older than 15 minutes (CO2: 20 minutes).
- Heartbeat line: a frame has just arrived. Envelope: a long one, such as a reading.
- Warning sign: module and base did not always hear each other in the last 7 minutes.
- Arrow down: base to module. Arrow up: module to base.

The detail page shows how well the module hears its base (arrow down, in dB), and how many of
its last answers the base heard (arrow up, in %). The signal at the Flipper is at the
bottom, next to the dish.

### Heating systems

Experimental: the format was worked out from unknown systems nearby and never compared with
the Netatmo app. In the list, a valve shows the temperature of its room and the target, such as `20.5C >21.0`.

### Locate module

The longer the bar, the closer the device probably is; the arrow marks the strongest signal.
Walk slowly, as a new position can take half a minute to show.

### Names and blocked devices

A name has up to 12 characters; hold `_` on the keyboard for a space. A blocked device, for
example a neighbour's module, is no longer shown or saved. Config unblocks it.

### Config

- **Temperature**: °C or °F. CSV files always use °C.
- **Frequency**: `EU 868`, or `US 916`, which is **experimental and has never received a
  real station**; reports are welcome.
- **CO2 calib.**: see [CO2 calibration](#co2-calibration).
- **CO2 alert ppm**, **CO2 beep**: highlight high values, and beep for each one.
- **Screensaver**: starts after 30 s, 1 or 2 minutes, or never.
- **Hide bases**: neither shows nor saves base stations.
- **Blocked**: OK unblocks the shown device.
- **History report**: choose the period, OK opens it.
- **Purge after**: deletes CSV files and calibrations older than this, now and at each start. Off by default.
- **Delete history**: deletes all CSV files and calibrations, but not settings, names and blocked devices.

### Screensaver

**Tip:** leave the app on *Locate module* to use the Flipper as a display for the nearest
device. Carry it to another room, and it switches to the device there by itself, usually
within 20 seconds.

The screensaver depends on the screen:

- **Temperatures**: average outdoor temperature, or indoor without any outdoor module.
- **CO2 overview**: the highest CO2 level.
- **Locate module**: values of the nearest device; for a base, averages of its modules.
- **Module status**: battery and link of the nearest module; for a base, the lowest values of its modules.
- **Details**: values of that device.

ø marks an average, and a flame the demand for heat. A high CO2 level takes turns with the
other values, white on black.

### Saved readings

While the app is open, it saves readings to one CSV file per day in
`/ext/apps_data/netatmo_weather/`.

- **Base stations**: a row every 10 minutes, or sooner after missed polls, such as
  `02 03 cycle 6.409s M>B 02:12 of 94 B>M 02:3/80 03:0/85`: its modules, the time between
  polls (heating systems: 10.76 s), and what was missed. Here the base did not hear module 02 in 12 of 94
  polls, and module 02 had not heard the base in 3 of 80 frames. `value` and `data` are other content of the
  polls, mostly of unknown meaning.
- **Valves and thermostats**: changes only, but at least one row every 5 minutes. The last column has
  target, opening, demand and the whole frame.

### Trends and history

**Trends** show the latest value with the lowest and highest one. Dots bridge a time without
data. For a valve, the dashed line is the target and the low graph the opening. For a base,
there is a graph of missed answers for each module, with the average and highest share, and
for heating systems the average demand for heat. Right shows more modules.

The **history report** starts with an overview. Up/Down changes the device, Right/Left the page:
records and strongest signal, highest, lowest and average values, missed answers, and CO2 calibration.

Missed answers need the rows of the base, so not *Hide bases*.

### CO2 calibration

Modules send CO2 as a raw number, so each one needs a reference point:

- **Enter ppm value** (more accurate): the current value from the Netatmo app. It works best
  while the level is steady.
- **Fresh air (420 ppm)**: takes the lowest level of the last 7 days as fresh air. Air the room
  well for at least 15 minutes before, while the app is open; otherwise all values will be much too low.

The app repeats the calibration by itself when values fall below 420 ppm, and after 7 days if the
room was aired.
Typically it is 25 to 45 ppm off Netatmo's values.

## Protocol

2-FSK at about 100 kbit/s, no encryption. Each module answers its base every 6.4 seconds and
sends its readings every few minutes. [docs/protocol.md](docs/protocol.md) has all that is known: frames,
timing, heating devices, open questions and test frames.

## Receiver design

The sync word differs per station, so the CC1101 delivers a continuous bit stream and
`netatmo_stream_feed()` looks for frames at every bit position. When changing `app_radio.c`:

- Do not log or wait in the receiver thread: the FIFO overflows after 5 ms.
- Keep automatic frequency correction off: long runs of zeros drag it off the carrier.
- Never flush while receiving: `SFRX` outside IDLE leaves the CC1101 deaf.

## Build and test

Needs [ufbt](https://github.com/flipperdevices/flipperzero-ufbt) with the SDK that
matches your firmware's API version. Releases use the official SDK 1.5.1 (API 88.2).

```bash
ufbt          # build into dist/
ufbt launch   # build, install and start

# tests on a PC
gcc -std=c11 -Wall -Wextra -Werror -O1 -o /tmp/test_protocol \
    netatmo_protocol.c tests/test_protocol.c -lm && /tmp/test_protocol
gcc -std=gnu11 -Wall -Wextra -Werror -O1 -o /tmp/test_history \
    netatmo_history.c netatmo_protocol.c tests/test_history.c -lm && /tmp/test_history
```

`netatmo_*` files other than `netatmo_weather.c` do not depend on the Flipper. `log info` on the USB
command line shows received frames as hex.

## Credits and license

Based on the [Bresser Weather app](https://github.com/vindolin/flipperzero-bresser-weather)
by Thomas Schüßler (vindolin), version 1.0 from its
[earlier repository](https://github.com/vindolin/Flipper-Bresser-App-sha256-archive).
The payload format comes from `netatmo_thw.c` by Klaus Peter Renner in
[rtl_433](https://github.com/merbanan/rtl_433); this is an independent implementation.

MIT, see [LICENSE](LICENSE). Netatmo is a trademark of its owner; this project is not
affiliated with it.
