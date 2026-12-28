Unreleased:

- Experimental: the target temperature of thermostats is shown and saved, with trends and a page in the history report. Thermostats also get a row in the CSV file at least every 5 minutes.
- With the US setting, the app listens at exactly 916.0 MHz with the best bit rate. It was 40 kHz higher before.
- The European frequency is shown as 869.0 MHz instead of 868.9. The app still listens at 868.99 MHz.
- *Module status* and the detail pages say which direction of the link has a problem: an arrow down if the module does not hear its base, an arrow up if the base does not hear the module. In *Module status* the radio icon is now next to the battery. The page of a base shows the share of answers heard from each module instead of `AA` and `88`.
- The history report can cover the last 3, 6 or 24 hours, 7 days, or everything. It lists each base with its modules, the station with the most records first. IDs are no longer cut off there.
- The history report has a page with the share of missed answers in both directions, for each module and in total for each base. The rows of base stations have the counts for it, `M>B` and `B>M`, so it only covers recordings from this version on.
- The list shows the target of a valve in small digits after the temperature of the room.
- *Locate module*: the bar is empty once a device was not heard for 30 seconds, instead of keeping its last signal.
- The protocol document has new findings about heating systems: the opening that valves send, a command and the size limit of polls with data, and poll values that are probably the signal at the base in dB. The number that a base sends to all its valves is not the real outdoor temperature.
- The screensaver of *Module status* shows the name of the device, the battery in percent, and how much module and base hear of each other. For a base station it shows the lowest of these values among its modules.
- The screensaver of an indoor or outdoor module has a larger temperature on the left, with the humidity and the CO2 level at the right. A weather symbol marks an outdoor module.
- Trends of a base station: the share of missed answers of each of its modules, and for a heating base the average demand for heat of its valves.
- Data in the polls of a heating base is saved again after 5 minutes if it is still sent unchanged.
- The screensaver of a heating base shows the average demand for heat of its valves.
- Screensavers mark averages of more than one value with the symbol ø.

v1.3:

- Experimental: radiator valves are decoded, with the temperature of the room, target, demand for heat, opening and battery. Thermostats are recognised, but only their battery is known. The CSV file gets their first five frames, then changes only, and of a valve at least one row every 5 minutes. Trends show the target as a dashed line and the opening in a low graph, and the history report has pages for both.
- Experimental: bases of heating systems are told apart from weather stations, also in the history report. Up to 20 modules of a base are read instead of 16.
- With *Hide bases*, the missed answers of the modules and their order in the list still come from the polls.
- The list keeps each base together with its modules, in the order of its polls. The station heard first is on top, and stations not heard for 30 seconds move to the end.
- In the list, an envelope shows for 3 seconds that a long frame has arrived, and a heartbeat line shows for 2 seconds after any other.
- New layout of the detail page: link and battery at the top, larger values, and the share of answers that the base missed. *Module status* marks such modules with a warning sign, and has the battery on the right as well.
- The rows of base stations show how often the base did not hear a module, such as `missed 02:12 of 94`.
- Polls of heating bases with more than 6 modules, or with data for the modules, are recognised instead of being saved as unknown. The data goes to the CSV file when it changes, less often after the first five changes.
- The rows of base stations in the CSV file show the time between two polls, which tells weather stations (6.41 s) from heating systems (10.76 s). It is also on the detail page of a base station and in the history report.
- The detail page shows the voltage of the battery and the number of frames.
- CO2 values count as old after 20 minutes instead of 15, as they come less often.

v1.2.2:

- A rare frame of the indoor modules is now read as temperature and humidity instead of being saved as unknown. Its extra block, of unknown meaning, goes to the `raw` column of the CSV file.
- The outdoor module shows the real voltage of its two cells, on the screensaver and in the CSV file. It was twice as high before. The percentage stays the same.
- The history report covers the last 366 days at most, which limits the memory it needs.
- Trends: if values are missing on the left, the line starts from the last value of the period before.

v1.2.1:

- Screensaver: also on the detail page, always for the device shown there.
- Screensaver: the first screen shows the average temperature of all outdoor modules, or without any that of the indoor modules.
- Screensaver: for a base station, only values of its own modules are shown, also as the CO2 alert.
- Values are marked as old, and silent devices move down the list, after 15 minutes. The detail page shows the clock as well.
- The detail page shows the battery in percent instead of volts, and the bars follow the same scale for all modules.
- The history report needs 6 KB less memory while it loads.

v1.2:

- CO2 calibration: two values in a row below 420 ppm from a calibrated module give its new fresh air level at once. Entered values start at 420 ppm.
- Screensaver: after 1 minute without a key press in the list, shows the temperature, the highest CO2 level, the state of the nearest device or all its values (for a base station its modules with the outdoor and average indoor values), depending on the screen. Config sets 30 s or 2 minutes, or turns it off. A high CO2 level is shown white on black, and one above 800 ppm with the name of the module.
- The list screens have titles: "CO2 overview", "Locate module" (was "Find a module") and "Module status", in this order.
- Locate module: the arrow only counts signals of the last minute.
- The history report no longer leaves out a base station with a single record.
- Devices can be named: hold OK on the detail page. The name replaces the ID on the screens, not in the CSV files.
- Config: "Hide bases" ignores base stations, which have no readings to show. Off by default.
- Releases no longer include a file for Momentum.

v1.1:

- Shows the battery level and the link to the base station as icons, together on one screen.
- An arrow marks the module or base station with the strongest signal at the Flipper.
- The signal in dBm follows faster when you move away from a device.
- Devices not heard for 5 minutes move below the active ones.
- Saves a row for each base station every 10 minutes, with its signal and its modules.
- The history report starts with an overview and shows when the highest and lowest values and the strongest signal were received.
- CO2 calibration: the current ppm value from the Netatmo app can be entered.
- CO2 calibration: shows the current calibration of a module above the options.
- CO2 calibration: also opens with Left on the detail page of an indoor module.
- The CO2 list shows "--" instead of "raw --" before the first value.
- The signal list is now called "Find a module" and has a bar for each device.
- A small clock instead of "!" marks readings that are more than 10 minutes old.
- Holding OK asks before it clears the list or removes a device.
- Devices can be blocked: hold OK on the detail page. Config unblocks them, and the history report shows their number.
- The setting "Delete after" is now called "Purge after".

v1.0:

- First Netatmo release, based on the Bresser Weather app.
- Receives outdoor modules, additional indoor modules, wind gauges and base stations on 868.95 MHz. The US frequency is experimental.
- Shows CO2 of indoor modules after a fresh air calibration, which is repeated automatically.
- Highlights high CO2 values and beeps.
- Saves readings to the SD card as CSV.
- Shows trends of up to 24 hours and a history report.
- Config screen: °C or °F, frequency, CO2 calibration and alert, deleting old or all data, About.
