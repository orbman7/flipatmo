# Netatmo Weather for Flipper Zero

![App icon](icon.png)

An unofficial app that receives the modules of a **Netatmo Weather Station** on
869.0 MHz with the Flipper's internal radio. It never transmits.

| Device | Shown |
| --- | --- |
| Outdoor module | temperature, humidity, battery, firmware |
| Additional indoor module | the same and CO2 (needs [calibration](#co2-calibration)) |
| Wind gauge | wind speed, direction, highest value received, battery, firmware |
| Base station | its ID, the modules it polls, and whether it is a weather station or a heating system |
| Radiator valve (experimental) | temperature of the room, target, demand for heat, opening, battery voltage |
| Thermostat (experimental) | target temperature and battery voltage |
| Others, e.g. rain gauge | raw bytes, as their format is unknown |

The base station sends its own readings (temperature, CO2, noise, pressure) over
Wi-Fi, so the app cannot receive them.

Tested on a Flipper Zero with Unleashed 098 (API 88.39), with one station and three modules. The wind gauge was only tested on a PC with a published frame.

## Usage

Download the `.fap` file, for the official firmware and Unleashed, from
[Releases](https://github.com/orbman7/flipper-netatmo-weather/releases) and copy it
to `apps/Sub-GHz/` on the SD card. For other firmware,
[build it yourself](#build-and-test). The first full readings can take a few
minutes; until then a module shows `waiting`.

| Control | Action |
| --- | --- |
| Up/Down | Select a device |
| Right (list) | Next screen: temperature and humidity, CO2 overview, [locate module](#locate-module), module status |
| Left (list) | Previous screen; from the first one, open [Config](#config) |
| OK / Back | Open details / go back; in the list, Back asks before closing the app |
| Right / Left (details) | Open [trends](#trends-and-history) / [CO2 calibration](#co2-calibration) of an indoor module |
| OK (trends) | Switch between 1, 3, 6, 12 and 24 hours |
| Hold OK (list) | Clear the list |
| Hold OK (details) | [Name](#name-a-device) the device, remove it until its next signal, or [block](#block-a-device) it |

Signs in the list:

- `O` outdoor, `I` indoor, `W` wind, `B` base, `V` valve, `T` thermostat, `M` module without a full reading
  yet, `?` unknown frame.
- Small clock: the value is more than 15 minutes old (CO2: 20 minutes), also on the detail page.
- Heartbeat line: a frame has just arrived. Envelope: a long one, such as a
  full reading.
- Battery and wireless symbol: battery level and how well the module hears its base station.
- Warning sign: module and base did not always hear each other in the last 7 minutes or so.

Module and base each report how well they hear the other one, always labelled with the direction of the signal:

- **Down arrow**, base to module: how well the **module hears the base**, in dB, or `none`.
- **Up arrow**, module to base: how many of the last answers of the module the **base heard**, in %. It is known after ten
  polls of the base, about a minute.

The detail page of a base shows the second value for each module (`yes` or `no` for the last poll if the Flipper does not
receive the module), and the time between two polls. With more than 7 modules, `!` marks those with missed answers.

The detail page of a module shows both directions at the top, and the battery: 4.2 V is 0%, 6.0 V is 100%, and half of that for the outdoor module, which has two cells instead of
four. The value next to the dish at the bottom is the signal at the Flipper.

Devices are grouped by station, and the station heard first is on top. In a group, the base comes first, then its
modules in the order in which the base polls them. A station of which nothing was heard for 30 seconds moves
to the end of the list. Frames with impossible values are ignored.

### Heating systems

Experimental: the format was worked out from frames of unknown systems nearby, and no value has been compared
with the Netatmo app. A base shows as `9 heating` in the list once a valve or thermostat, data in a poll, or the
time between its polls (10.76 s instead of 6.41 s) gives it away.

A valve shows the temperature of its room and the target, such as `20.5C >21.0`. Its detail page adds the demand
for heat, the temperature at the valve, and how far it is open. The battery has no percentage, as it is not known
when it is empty. The temperature of the room counts as an indoor one in the averages of the screensaver.

### Locate module

The third screen of the list shows how well the Flipper receives each device: the longer
the bar, the closer it probably is. The arrow marks the strongest signal. The bar is empty when
nothing was heard from the device for 30 seconds. Walk slowly, as a new position can take half a minute to show.

### Name a device

A name of up to 12 characters replaces the ID on the screens of the app, in the list also
the letter before it. Where there is less room, only its beginning is shown. Hold `_` on the keyboard for a space. CSV files keep the
ID. The names of up to 32 devices are kept in `/ext/apps_data/netatmo_weather/names.txt`.

### Block a device

A blocked device, for example a neighbour's module, is no longer shown or saved. Its
earlier readings stay in the CSV files. To unblock it, choose it under *Blocked* in Config
and press OK. The list of up to 32 IDs is kept in
`/ext/apps_data/netatmo_weather/blocked.txt`.

### Config

- **Temperature**: °C or °F. CSV files always use °C.
- **Frequency**: `EU 868`, or `US 916` (916.0 MHz). The US setting is
  **experimental and has never received a real station**; reports are welcome.
- **CO2 calib.**: see [CO2 calibration](#co2-calibration).
- **CO2 alert ppm**: CO2 values from this level on (default 1600) are highlighted.
- **CO2 beep**: beeps for each received value at or above that level.
- **Screensaver**: starts without a key press for 1 minute (or 30 s, 2 minutes, or `Off`) in the
  list or on the detail page; any key ends it. See [Screensaver](#screensaver).
- **Hide bases**: ignores base stations, so they are neither shown nor saved. Off by default.
- **Blocked**: [blocked devices](#block-a-device); OK unblocks the shown one.
- **History report**: Left/Right chooses the last 3, 6 or 24 hours, 7 days, or `All`; OK opens it. See
  [Trends and history](#trends-and-history).
- **Purge after**: deletes CSV files and CO2 calibrations older than 7, 30, 90 or
  180 days for good, now and at each start. Off by default; press OK to confirm a
  new value.
- **Delete history**: deletes all CSV files and CO2 calibrations at once. The settings,
  names and blocked devices are kept.
- **About**: version and the address of this repository.

### Screensaver

It depends on the screen. The nearest device is the one with the strongest
signal at the Flipper in the last minute.

- **Temperatures**: the average temperature of all outdoor modules, or without any that of
  the indoor modules.
- **CO2 overview**: the highest CO2 level of all calibrated modules, above 800 ppm with the
  name or ID of the module.
- **Locate module**: all values of the nearest module. A cloud with the sun marks an outdoor
  module. For a base station, the
  number and types of its modules, the average outdoor temperature, and below them the average
  temperature and CO2 level (calibrated modules only) of the indoor modules. For a heating base, the average of its
  rooms and the average demand for heat of its valves (flame), and for a valve the temperature of the room and the target. Rain is not
  shown, as its format is unknown. Modules of other stations do not count here.
  The screensaver does not start while two devices are about equally near.
- **Module status**: battery of the nearest module and its link to the base station, with the
  share of polls it heard (arrow down) and of its answers that the base heard (arrow up). For a
  base station, a plug, the number of its modules, and the lowest battery and shares among them.
- **Details**: as for *Locate module*, but always for the device of the detail page.

The symbol ø marks an average of more than one value.

A CO2 level from *CO2 alert ppm* on is shown white on black, on the other screens every few
seconds in turn with their values.

Values older than 15 minutes (CO2: 20 minutes) are never shown: another device takes the place until the
usual one is heard again, except for *Details*. Without any the screensaver ends.

### Saved readings

While the app is open, it saves full readings to the SD card, one CSV file per
day: `/ext/apps_data/netatmo_weather/2026-12-23.csv`. Each base station gets a row every
10 minutes, with the numbers of its modules and the time between its polls in the last column, such as
`02 03 04 cycle 6.409s` (heating systems: about 10.76 s). The time is missing in the first
row, and is a multiple if the base is only heard now and then. The detail page of the base and the history
report show it as well.

After that come the counts since the last row, in both [directions](#usage), such as
`M>B 02:12 of 94 B>M 02:3/80 03:0/85` (`M>B` is module to base, `B>M` base to module): the base did not hear module 02 in 12 of 94 polls, and module 02 had not heard
the base in 3 of 80 frames received from it (v1.3 only had `missed 02:12 of 94`). If a module missed a poll, an extra
row is saved, with the same limits as for poll data below. `value 03:B0` is a value of unknown meaning that the base
sent for module 03.

Polls of heating bases can carry data for their modules, saved with `data` and the bytes at the end of the
row, but only if they changed: the first five changes of each base, then at most one per minute for 5 minutes,
then one every 5 minutes. Unchanged data is saved again after 5 minutes.

Valves and thermostats send everything every 11 seconds. Of each one, the first five frames are saved, then only
changes: at most one per minute for 5 minutes, then one every 5 minutes. A row is also saved every
5 minutes without a change, so that averages make sense. The temperature is that of the room, only known for valves.
The last column has the other values and the whole frame: `target 21.0 open 20 valve 24.0 demand 100 state 10
number 87 data ...`; the meaning of `state` and `number` is unknown.

If the file is in use, for example while you copy it over USB, up to 32 readings wait and are saved later.

### Trends and history

**Trends** (Right on the detail page) are graphs of the saved values. The large
number is the latest value, the small ones are the lowest and highest. A dotted
line bridges a time without data. If values are missing on the left, the line starts
from the last value of the period before. For a valve, a dashed line in the temperature
graph is the target, and a low graph below shows how far the valve is open.

For a base station there is a low graph for each of its modules: the share of missed answers, in both
directions together, with the average and the highest value. The scale is the same for all modules.
For a heating base, the average demand for heat of its valves comes first, with the
latest value and the average. Right shows more modules. Like the history report, the missed answers
need the rows of the base.

The **history report** (in Config) covers the chosen period, `All` up to 366 days. It starts with an overview: the time span and the
number of modules and blocked devices. Down goes to the modules: each base is followed by its modules,
the station with the most records comes first. Right/Left goes to the pages of a module: its
first and last record and strongest signal, each kind of value with the times of the
highest and lowest one, the share of answers that the base and the module missed, and the CO2
calibration. For a base, the share is that of all its modules. It needs rows of the base, so not *Hide bases*.

### CO2 calibration

Modules send CO2 as a raw number, so each one needs a reference point. In Config, choose
the module (its name or the last six digits of its ID) under *CO2 calib.* and press OK, or press Left on
its detail page. The screen shows its current calibration, if there is one, and
these options:

- **Enter ppm value** (more accurate): type the current value from the Netatmo app, at least 420. That
  value can be up to 10 minutes old, so the app compares it with the average of the
  readings of the last 10 minutes. It works best while the level is steady.
- **Fresh air (420 ppm)**: the lowest level of the last 7 days counts as fresh air. Air
  the room well for at least 15 minutes before, while the app is open. The app refuses if
  that level is above 500 ppm by the current calibration. A new module has nothing to
  compare with: if its room was not aired, all its values will be much too low.
- **Delete calibration**: removes it, for example if it is wrong.

If a calibrated module sends two values in a row below 420 ppm, the app takes them as fresh
air and calibrates the module again at once, because air outside does not have less CO2.
After 7 days the app also repeats the calibration with fresh air by itself if the room was
aired, and otherwise keeps the old one.

## Protocol

```
AA AA .. | sync (2) | LEN (1) | payload (LEN bytes) | CRC (2)
```

2-FSK, about ±50 kHz deviation, no encryption. CRC-16 (polynomial `0x8005`, init
`0xFFFF`) over LEN and payload, high byte first. Offsets count from the LEN byte;
numbers are little-endian. This is a summary; [docs/protocol.md](docs/protocol.md) has all that
is known, with timing, heating devices, open questions and test frames.

| Frame | LEN | Content |
| --- | --- | --- |
| all | | 1-4 ID, 5 status, 6 link signal (signed dB, `0x88` = none) |
| module status | `06` | nothing else |
| outdoor, indoor | `19` | 7-8 battery (mV), 17 firmware, 22-23 temperature (signed, 0.1 °C), 25 humidity % |
| indoor with CO2 | `1E` | as above, 27-30 raw CO2 |
| indoor with constants | `29`, `24` | as `1E` or (rare) `19`, then block `11` with 10 bytes of unknown meaning that never change |
| wind | `31` | 7-8 battery (mV), 17 firmware, 25-28 two 315° components, 29-32 two 45° components (signed, 0.1 km/h) |
| valve, thermostat | varies | 7-8 `FF 00`, then blocks of type, length and data |
| base request | `08` | 1-4 base ID, then pairs of module number and a value of unknown meaning |

Found by testing or inferred, so not certain:

- **Sync word**: seems to differ per station, so the app accepts any and relies on
  the CRC. rtl_433 expects `E712`;
  [issue 3649](https://github.com/merbanan/rtl_433/issues/3649) shows `8E4B`.
- **Frequency**: often given as 868.95 MHz, but 868.99 MHz works best and Netatmo's EU declarations
  suggest 869.0 MHz, see [docs/protocol.md](docs/protocol.md).
- **Bit rate**: sources give 97.6, 100 and 117.6 kbit/s. The test station works best
  at 100.8 kbit/s and 868.99 MHz. The app starts there and then tries the others.
- **Indoor or outdoor**: both send the same frame. A battery below 3.5 V
  means outdoor: two cells instead of four. The first outdoor module (2012)
  has four cells, so the app probably shows it as an indoor one (untested).
- **Base or module**: the first ID byte is `00` for a base and `01` for a module.
- **CO2**: `ppm = (known_ppm + 2000) * exp(-0.0000451 * (raw - known_raw)) - 2000`.
  With a good reference point it is typically 25 to 45 ppm off Netatmo's values
  between 500 and 1900 ppm; higher levels are untested.
- **US frequency**: from the filings of the
  [station](https://fccid.io/N3A-NWS02IN) and the
  [outdoor module](https://fcc.report/FCC-ID/N3A-NWS03OUT). The rest is assumed to be
  as in Europe.

## Receiver design

As the sync word is unknown, the CC1101 delivers a continuous bit stream (no sync
detection, infinite packet length) and `netatmo_stream_feed()` looks for frames at
every bit position. When changing `app_radio.c`:

- Do not log or wait in the receiver thread: the FIFO overflows after 5 ms.
- Keep automatic frequency correction off: long runs of zeros drag it off the
  carrier.
- Never flush while receiving: `SFRX` outside IDLE leaves the CC1101 deaf.

## Build and test

Needs [ufbt](https://github.com/flipperdevices/flipperzero-ufbt) with the SDK that
matches your firmware's API version. Releases are built with the official SDK 1.5.1
(API 88.2).

```bash
ufbt          # build into dist/
ufbt launch   # build, install and start

# tests on a PC
gcc -std=c11 -Wall -Wextra -Werror -O1 -o /tmp/test_protocol \
    netatmo_protocol.c tests/test_protocol.c -lm && /tmp/test_protocol
gcc -std=gnu11 -Wall -Wextra -Werror -O1 -o /tmp/test_history \
    netatmo_history.c netatmo_protocol.c tests/test_history.c -lm && /tmp/test_history
```

`log info` on the USB command line shows received frames as hex.

| File | Content |
| --- | --- |
| `netatmo_weather.c`, `app.h` | start, end and shared state of the app |
| `app_*.c` | screens, screensaver, history, Config, calibration, device list, storage, receiver |
| `netatmo_protocol.*` | decoder, CO2 formula, CSV format (also runs on a PC) |
| `netatmo_history.*` | statistics and trends from the CSV files (also runs on a PC) |
| `tests/` | PC tests and a USB frame recorder |

## Credits and license

Based on the [Bresser Weather app](https://github.com/vindolin/flipperzero-bresser-weather)
by Thomas Schüßler (vindolin), version 1.0 from its
[earlier repository](https://github.com/vindolin/Flipper-Bresser-App-sha256-archive).
The payload format comes from `netatmo_thw.c` by Klaus Peter Renner in
[rtl_433](https://github.com/merbanan/rtl_433); this is an independent implementation.

MIT, see [LICENSE](LICENSE). Netatmo is a trademark of its owner; this project is not
affiliated with it.
