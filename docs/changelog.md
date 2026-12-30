Unreleased:

- Signal bars show the link between module and base, and a wireless symbol what the Flipper itself receives.
- Base station: signal bars below each module, `!` if frames get lost, a cross if a module does not answer.
- Bottom bar: clearer symbols for received frames and saved rows.
- ø always stands before the average it belongs to.

v2.0:

- New name: Flipatmo. Delete the old `netatmo_weather.fap`; readings and settings are taken over.
- Choose the devices to show and save: all, one home or a single device, in Config or by holding OK on the details.
- Rain gauge (experimental): count and battery voltage; mm per count is not known yet.
- Config: clearer settings for saved data (*Open report*, *Keep data*, *Delete all data*); old data is now also deleted while the app keeps running.
- CO2 calibration: fresh air counts as 430 ppm instead of 420, and the weekly correction is 20 ppm at most.
- Simpler detail pages and base station screensavers, with icons for the types of modules.
- A crosshair marks the nearest device, on the screensaver and in *Locate module*.
- Smaller bars at the top of all pages; the list shows five devices at a time and has a scrollbar.
- Fixed: known devices sometimes also appeared under a wrong, unknown ID.
- Stays on the one bit rate known to work, instead of trying others after a while without readings.
- Uses less memory and less processor time.

v1.4:

- Trends for base stations: missed answers of each module, and heat demand of heating systems.
- Clearer screensavers for modules, base stations and *Module status*; ø marks an average.
- Missed answers are shown for both directions: arrow down for base to module, arrow up for module to base.
- History report: choice of the period, modules grouped by base, page with missed answers.
- Target temperature of thermostats (experimental), and of valves in the list.
- *Locate module*: empty bar when a device is out of reach.
- Screensaver for thermostats, with the target temperature.
- Screensaver: switches faster to a nearer device.
- Valves and thermostats: offset of their clock on the detail page and in the history report.
- Unchanged data of heating bases is saved again after 5 minutes.
- History report: an unknown frame no longer changes the type of a module.
- Config: the CO2 calibration list is up to date after a purge.
- US frequency corrected to 916.0 MHz; the European one is shown as 869.0 MHz.

v1.3:

- Radiator valves, thermostats (battery only) and heating bases (experimental).
- The list keeps each base together with its modules.
- Envelope for a long frame, heartbeat line for any other.
- New detail page, with voltage, number of frames and missed answers.
- CSV rows of base stations: missed answers, time between polls, data of heating bases.
- CO2 values count as old after 20 minutes.

v1.2.2:

- Correct voltage of the outdoor module; it was twice as high.
- A rare frame of indoor modules is read instead of being saved as unknown.
- History report: 366 days at most.
- Trends start at the left edge if there is earlier data.

v1.2.1:

- Screensaver on the detail page.
- Screensaver: average outdoor temperature; a base station only shows its own modules.
- Battery in percent.
- Values count as old after 15 minutes.
- History report needs less memory.

v1.2:

- Screensaver.
- Names for devices.
- Setting to hide base stations.
- Titles for the list screens; "Find a module" is now "Locate module".
- Calibrated modules adjust to CO2 values below 420 ppm.
- No more file for Momentum.

v1.1:

- Screens for battery and link, and to find a module by its signal.
- Devices can be blocked.
- CO2 calibration with the value from the Netatmo app.
- CSV rows for base stations.
- History report: overview, and times of the highest and lowest values.
- Silent devices move down the list, and old values get a clock.
- Holding OK asks before it removes anything.

v1.0:

- First Netatmo release, based on the Bresser Weather app.
- Outdoor and indoor modules, wind gauges and base stations; US frequency experimental.
- CO2 with automatic calibration and alert.
- CSV files, trends and history report.
- Config screen.
