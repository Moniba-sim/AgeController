# AgeController v1.0

An unofficial aging and head-selection mod for **The Sims Complete Collection (2003)**, using SimsModLoader. This release adds a life cycle without introducing a new elder body stage.

## Features

- One year of aging per in-game day at **18:00**, for the eligible active residential household. Pets and ghosts are excluded; inactive households do not age in the background.
- Children start at age 9 after leaving the cradle and grow up from 17 to 18. Adults created in CAS start at 27. Old-age death uses the game's native sequence; the default threshold is 75 (configurable from 40 to 120).
- Protection of the last living human is enabled by default.
- Optional automatic head-selection editor after growing up or leaving the cradle. Head changes and all six portraits are persisted at normal game saves; body selection remains native. Use `appearance_test` on pause at home for manual editing.
- Age preservation safeguards during supported travel and native lifecycle events.
- Configurable birthday and old-age notices; Polish and English mod text, with English fallback for other DLL languages.

### Included catalog objects

- **[AC] Age Controller**: a decorative diagnostic calendar with six manual actions: check age, +1 year, +10 years, −1 year, −10 years and synchronize age (active age to neighbor record). Age changes stay within the current life stage (child 8–17, adult 18 to DeathAge−1). The artwork is static, not a live date display. Automatic aging does not require buying this object.
- **[AC] Birthday Cake**: a 17-year-old child can celebrate and grow up before 18:00. The native ceremony and slice interactions are retained; same-day credit prevents double aging. The original BirthdayCake.far and its resources are required separately.

## Requirements and compatibility

- The verified x86 Complete Collection (2003) executable, original image base `0x00400000`.
- [SimsModLoader](https://github.com/SimReMods/SimsModLoader) API 1 with gameBuild support and the compatible CC loader, installed separately.
- Tested with and without Seasons and Visit Lots. Other builds, including Legacy Collection (Steam/EA app), are not supported in v1.0. See [COMPATIBILITY.txt](COMPATIBILITY.txt) for the exact executable identity and limitations.

## Installation

1. Close the game and back up every UserData folder.
2. Install a compatible SimsModLoader if needed (`winmm.dll` beside `Sims.exe`).
3. Obtain the player installation ZIP from the repository's [Releases](../../releases) page, when available. Do not use GitHub's automatic Source code ZIP as an installer.
4. Extract the installation ZIP into the game directory containing `Sims.exe`, merging `mods` and `Downloads`. Keep the filename `agecontroller_cc.dll`. Remove duplicate older IFFs and any old standalone AppearanceEditor. On upgrade, back up and restore your existing `mods/AgeController.ini` if customized.
5. Keep original BirthdayCake.far, animations and sounds installed. If unavailable, do not use the custom cake.
6. Launch the game and check `mod.log` for `v1.0` and `PREFLIGHT OK`.

The installation includes the DLL, INI, diagnostic calendar and birthday cake IFFs. The game, loader and other mods are not included.

## Configuration

Edit `mods/AgeController.ini` with the game closed, then restart.

```ini
[Aging]
Enabled=1
DeathAge=75
ProtectLastHuman=1

[Appearance]
EditorAfterGrowingUp=1
EditorAfterCradle=1

[Notifications]
Birthday=1
OldAge=1

[Diagnostics]
VerboseLogging=0
```

`Enabled=0` disables daily aging, cake growth and automatic old-age death; manual diagnostics and manual head editing remain available. `DeathAge` accepts 40–120; a reduced threshold is evaluated at the next natural 18:00 aging edge, not immediately on load. `ProtectLastHuman=0` allows the last human to die of old age. Each editor and notice toggle controls its own automatic feature. `VerboseLogging=1` enables detailed diagnostic traces. Missing or invalid settings use defaults. AgingHour and AgeIncrement are fixed, not configurable keys.

## Known limitations

- Only the native child/adult body stages exist. The cake ceremony may complete despite queue cancellation.
- No background aging on trips or retrospective aging when loading after 18:00. Age is not retained for deceased Sims; a resurrected adult starts from native age 27.
- No forced saves. Never bypass executable checks or assume support for arbitrary third-party mods.

## Uninstalling

Return all Sims home, finish lifecycle events, and remove both AgeController objects from lots before saving and exiting (work on a backup). Remove `mods/agecontroller_cc.dll`, `mods/AgeController.ini`, `Downloads/AgeControllerDiagnostic.iff` and `Downloads/AgeControllerBirthdayCake.iff`. Do not delete the shared loader or original game assets. Completed transformations, deaths and saved head changes are not undone; restore your own pre-mod backup if needed.

## Development and support

See [BUILD_SOURCE.txt](BUILD_SOURCE.txt) in the source repository for build steps and prerequisites. Original code is separated from third-party resource inputs. See [VALIDATION.txt](VALIDATION.txt) and [CHANGELOG.txt](CHANGELOG.txt). The final v1.0 smoke test passed on 10 December 2026, including daily aging, old-age death and preservation of the surviving Sim's age. A new post-restart persistence check was not part of that smoke test; earlier versions passed it.

For bug reports, provide the game build, mod version, INI, reproduction steps and `mod.log` (redact private paths if desired). Set `VerboseLogging=1` to collect detailed traces.

## Credits and license

The diagnostic calendar is based on the **DOMCAL (dd_domcal) sprites**, with visual inspiration from [Japierpapier – Kalendarz 2027](https://japierpapier.pl/produkt/kalendarz-2027/). The original creators retain their respective rights. See [CREDITS.txt](CREDITS.txt) for asset provenance, third-party notices and limitations.

Original AgeController code and original documentation are released under the [MIT License](LICENSE). Third-party game assets, graphics and the upstream SimsModLoader header are **not** relicensed under MIT. This is an unofficial fan mod, not affiliated with Maxis or Electronic Arts.
