# Instructions for coding agents

Read [README.md](README.md) first: what the app does, and the reasons for its rules. Before changing
the decoder or the radio, read [docs/protocol.md](docs/protocol.md) too. This file has only what
those do not say. If a decision here changes, update it in the same commit.

## Goal and decisions

- Cover all Netatmo products that the Flipper's internal radio can receive (300-348, 387-464 and
  779-928 MHz). All known ones use 868 MHz, or 916 MHz in the US. If one uses another frequency or
  another protocol, it belongs in the app too. No Bluetooth for now.
- Receive only, never transmit.
- Small, clear and readable code that uses little memory. Prefer the simplest solution and reuse
  what is there.
- Minimal screens (128x64): few words, the symbols from `app_draw.c`, the same look everywhere.
- Hide or ignore doubtful data: a device is listed only after a second frame or a full reading, and
  frames with impossible values are dropped.
- Save what is not understood yet as raw frames in the CSV, but limit how often. A frame that does
  not look like one of a module waits until its ID comes again, except at the research frequencies.
- The history report holds 48 devices (`NETATMO_REPORT_MAX`) because of memory.
- Raw frames of wind gauges are saved only until it is known how gusts are sent. Then remove that
  (TODO in `netatmo_protocol.c`), and remind the user of it before a release.

## The protocol document comes first

[docs/protocol.md](docs/protocol.md) is more important than the app itself. Keep it as complete and
clear as possible, and always up to date:

- Each new finding goes in, in the same commit as the code that uses it, and also if no code does.
  Correct what turned out to be wrong everywhere in the document.
- Mark each statement with [C], [L], [G] or [P], as explained at its top, and change the mark when
  there is new evidence.
- Review the open questions with every new observation: add new ones, and remove those
  that are answered, obsolete, irrelevant or not helpful. An answer moves to its section.
- Complete does not mean long: leave out unnecessary details, such as how something was found, unless
  they help to judge how sure it is.

## Working with the user

- Do not commit, push, publish a release or change anything on GitHub until the user says so. A yes
  counts for that one step only.
- Before pushing, check that the signed-in GitHub account and the commit author are the ones meant
  for this repository. If not, stop and ask.
- Say what was tested, and what was not: on a real Flipper, only by the tests, or not at all.
- Never present a guess about the protocol as a fact.
- **Privacy:** the repository is public. No real device IDs, serial numbers, sync words, MAC
  addresses, names, places or recordings in code, tests, documents, screenshots or commit messages.
  Invent IDs, as in the tests.
- **Recordings** and private notes are in the owner's private repository `orbman7/captures`, with detailed
  ideas on the open questions in `netatmo/hypotheses.md`. If you have access, follow its `AGENTS.md` and read
  `netatmo/README.md` before analysing recordings. Otherwise ask the user.

## Code

- `netatmo_protocol.*`: decoder, and rules that need no Flipper, such as what to save and when.
- `netatmo_history.*`: reads CSV lines for trends and report.
- Both must compile on a PC. Put logic there when possible, with a test in `tests/`.
- `app_*.c`: the rest by topic, see the first lines of each file. `app.h` has the shared state and
  all functions used by other files. `flipatmo.c` starts and stops everything.
- A new source file must be added to `application.fam`.

### Threads and memory

Mistakes here freeze or crash the Flipper although all tests pass.

- The receiver thread never waits, logs or takes a mutex while it receives. It passes frames on
  through `rx_queue`.
- Only the app thread changes the list of devices, with `mutex` held. Other threads, which includes
  drawing, hold `mutex` while they read it.
- Need both? Take `sd_mutex` before `mutex`, never the other way round. Do not access the SD card
  with `mutex` held.
- Stacks are small: 4 KB for the app, 2 KB for each other thread. No large local variables.
- About 40 KB of memory is free while the app runs, and only 15 KB at the lowest with a one-year
  report. Allocate large things only while their screen is open.
- CSV files can be huge: read them in pieces, never whole.

### Saved files

Files of older versions must keep working: settings, names, calibrations and CSV. Add new CSV
columns at the end, and never rename a type in `netatmo_kind_info()`.

### Add a type of device

1. `netatmo_protocol.h/.c`: `NetatmoKind` before `NetatmoKindOther`, a line in
   `netatmo_kind_info()`, the decoder, and the CSV row with its limit if it sends often.
2. An icon in `draw_kind()`, then its values in `app_list.c`, `app_detail.c` and `app_saver.c`.
   Search for `NetatmoKindRain` to find the places.
3. `netatmo_history.c` and `app_trend.c`, if it has values for trends and report.
4. Tests with an invented ID, the device table in the README, `docs/protocol.md` and the changelog.

Call it experimental until it was compared with the Netatmo app.

## Check a change

1. `ufbt format`, then `ufbt lint`.
2. Both tests from the [README](README.md#build-and-test), with `-fsanitize=address,undefined` as in
   `.github/workflows/build.yml`.
3. `ufbt` must build without warnings, with the official SDK (release channel).
4. If a Flipper is connected, `ufbt launch`, then look at the changed screens. Check `free` on its
   command line (`ufbt cli`) after changes that need memory, with a long report open. Ask first if
   another app is running, do not delete the user's data, and put changed settings back.

## Documents

- Simple English and short sentences. Leave out the obvious.
- `docs/changelog.md`: only what matters to users, under *Unreleased*. No internal changes.
- `README.md`: keep it true after each change of behaviour. `docs/description.md` is the short text
  for the app catalog.
- `docs/protocol.md`: see [above](#the-protocol-document-comes-first).
- Commit messages: one short line that says what changed.

## Release, only when asked

Set `fap_version` in `application.fam` (the About screen uses it), turn *Unreleased* in the changelog
into the version, and check the screenshots. Once the GitHub build has passed, publish a release with
the tag `vX.Y` and the `.fap` built with the official SDK.
