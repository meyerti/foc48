# State

> Synthesized from `docs/CONTEXT.md` (now a pointer), `docs/CHANGELOG-review.md`,
> `docs/BUILD.md`, `git log` and the verification runs of 2026-12-22.
> Facts marked **(verified)** were checked in the repository or by running the
> build/tests; everything else is marked **unverified**.
## Project background (for a new agent / student)

* **myrImager** is the optical instrument around FOC48: a 48-well myrPlate
  (6 x 8, 9 x 18 mm), Basler USB3 camera + telecentric lens, tablet/PC, and a
  base with an optical/electrical stimulation board and barcode reader.  Each
  well has an engineered tissue construct (usually an EHM ring) around two
  flexible poles; the camera measures inter-pole distance, which shortens on
  contraction.
* **Workflow:** cast/culture (day 0) -> load/identify plate and check ROI/plate
  view -> record time series (30-60 fps, optional repeats, UV/optogenetic/
  electrical stimulation) -> analyze/fit peaks and export metrics -> repeat over
  days -> upload to the database for longitudinal analysis.
* **Why time series:** frequency, amplitude, contraction/relaxation, arrhythmia,
  baseline drift and chronic drug effects need many frames and repeated
  measurements; each well serves as its own baseline.  `0.0` in the CSV is a
  failed measurement and is flagged invalid; it must never create a peak.
* **Why database:** many plates x 48 wells x days x conditions; the DB stores
  the plate/ring/measurement event tree, forces, peaks, metrics and control/
  day-0 references for queries, normalization, QC and provenance.  `open-foc48`
  (Python) implements the per-plate SQLite schema; `%ProgramData%\foc48.json` is
  only a local session pointer.
* **SiLA 2 / GUI (implemented in two processes):** `FOC48.exe` stays the program
  that owns camera, analysis and files and publishes an automation pipe
  (`\\.\pipe\foc48-sila`); at launch it also starts `FOC48SilaServer.exe`
  (`sila/`, built with `sila_cxx`), which is the SiLA 2 server.  A scheduler/LES
  or a GUI acts as a SiLA client of that server.  `SiLAService` is mandatory,
  `LockController` is the next step, and the GUI never opens the camera directly.
* **Stimulation board:** ATmega32U4 board; UV LEDs (~380 nm) excite pole
  fluorescence for contrast/tracking; ~525 nm LEDs stimulate optogenetically
  modified cardiomyocytes; camera Line 4 / Exposure Active can synchronize the
  flash.  Optional for camera-only runs (`bStimulate = 0`).

See `README.md` for the full project background and
`smartlab-network/open-foc48/docs/PROJECT_OVERVIEW.md` for the student guide.



## Active goal

Stabilise and document the FOC48 48-well analysis program after a full code
review, so that the measurement pipeline (camera → 48 ROIs → pole distances →
traces → peaks → files) is correct, auditable and can be continued by another
person or agent.  **(verified: scope in `docs/CHANGELOG-review.md`)**

## Repository state

| Item | Value |
|---|---|
| Branch | `main`, tracking `origin/main` |
| Worktree | single worktree at the repository root **(verified: `git worktree list`)** |
| Build commit | `eb38509` — "build: ship static x64 runtime bundle in bin/ and document pylon 12 port" |
| Docs commit | `7b81e64` — "docs: record static bin build commit sha" |
| Config commit | `5094330` — "feat: add persistent session config and startup resolution" |
| Previous | `2da9665` — "create context for agents"; before that `0ab4734` — review round |
| Last upstream commit before the review | `e37998c` (2024-11-25) |
| Commit dates | `0ab4734`/`3eed8b1`: 2026-12-22; `eb38509`: 2026-12-23 **(verified: `git log --date=short`)** |

## Requirements that must be preserved

These came from the project owner and are **not** negotiable without asking:

1. **`0.0` in the `.csv` means "failed measurement".**  The external parser
   reads numbers only; a NaN would break it.  Failed samples are stored as
   `0.0` but flagged invalid internally and never reach the filters, the noise
   estimate or the peak detector.  **(verified: `trace::put(value,time,valid)`,
   `MainFrm::calcDistanceP`)**
2. **CSV layout:** column 0 = time in seconds, columns 1..48 = distances in
   pixel, no header line.  **(verified: `MainFrm::writeTraces`)**
3. **The database is gone.**  A separate lightweight parser now reads the `.csv`
   and pushes it into MySQL.  Do not reintroduce DB code.  **(verified:
   `include/contractionDB.h` and `source/contractionDB.cpp` deleted in `3eed8b1`)**
4. **Unused parameters stay** — they are prepared for later use.
5. **`pixUse` semantics (MED1):** fraction of the brightest pixels of an ROI
   half; 2–5 % of a ~12 mm² ROI already excludes the background, and all pixels
   above the resulting threshold contribute to the centroid.  No background
   subtraction is wanted.  **(verified: `MainFrm::myGetImgXY_iW`)**
6. **`MY_NO_pylon` must stay removed** (post-processing of recorded video is to
   be re-implemented as a proper camera/replay abstraction).
   **(verified: 0 occurrences in `source/` + `include/`; removed in `3eed8b1`)**
7. **pylon is required to build** (pylon C++ API + Basler GenApi node names).
   See `docs/BUILD.md` for the `ICamera` porting recipe.

## Completed (verified)

* Code-review fix round in `3eed8b1` — 25 files, +1671/−1431
  **(verified: `git show --stat 3eed8b1`)**.  Contents: heap corruption in
  `serie`, `NaN` kurtosis, parameter XML round-trip, CSV off-by-one, phantom
  contractions from failed measurements, the DLL-wrapper hang
  (`nState`/`try_lock`), `m_image.Release()` race, timer double-start, plot
  repaint cost, camera clock from the camera, MySQL removal, `MY_NO_pylon`
  removal.  Per-file list: `docs/CHANGELOG-review.md`.
* Documentation + unit tests in `0ab4734` — 10 files, +346/−4
  **(verified: `git show --stat 0ab4734`)**.
* Analysis core compiles warning-free with `-Wall -Wextra` and passes
  **37/37 assertions** (`tests/test_core.cpp`, MinGW g++ 14.2, 2026-12-22)
  **(verified by running the test executable)**.
* `tests/test_core.cpp` covers: ring-buffer semantics, statistics (incl. the
  kurtosis fix), peak detection on a synthetic twitch train, and the
  "failed sample must not create a peak" case **(verified)**.
* `MY_NO_pylon` fully removed; search → 0 hits **(verified)**.

## Blockers

* **No CI runner and no build machine for the MFC/pylon units** in the session
  that produced `0ab4734` / `3eed8b1`.  The GUI cannot be compiled there.
  **(verified: no MSVC/MFC/pylon/Windows SDK on that machine)**
* `my48WellFF_vF.dll` and `lib/*.lib` are binary-only (source not in the repo),
  so the MED2 fit cannot be unit tested directly.
* **SiLA server (2026-12-24):** implemented as `sila/` (separate
  `FOC48SilaServer.exe` on `sila_cxx`) plus the pipe bridge in `FOC48.exe`
  (`include/SilaBridge.h`, `source/SilaBridge.cpp`, automation block in
  `source/MainFrm.cpp`).  Verified end to end over the pipe: `set.duration`,
  `set.experiment`, `set.path`, `measure.start`, progress stream, headless save
  (`run\data\sila\silatest\20261224a.*`) and `last.result` → `Finished`.
  `FOC48.exe` builds with VS 2022 (2022 BuildTools has MFC).  The server itself
  needs VS 2026/`sila_cxx`; a first `sila_cxx` build failed while compiling
  protobuf (both Debug and Release, 13 jobs on a 16 GB machine), so the retry
  builds Release only with a custom triplet and `VCPKG_MAX_CONCURRENCY=6`.
* **SiLA client GUI (2026-12-24):** `sila/gui/` builds `FOC48SilaGui.exe`, a
  plain Win32 window that is a pure SiLA 2 client of the server: connect
  (address + UUID, UUID prefilled from `%ProgramData%\FOC48\sila\server-uuid`),
  set experiment/path/duration, start/stop with progress bar, UV on/off,
  `LastResult` view and log.  `SilaSession` puts every blocking `_sync` call on
  a worker thread and each observable property on its own subscription thread,
  so the window never freezes.  Compiled together with the server; see
  `sila/README.md`.
* **SiLA feature definition:** `features/FOC48Controller.sila.xml` (Start/Stop
  measurement, UV on/off, SetExperimentName, SetPath, SetDuration, observables
  and errors) was added and validated against the official
  `FeatureDefinition.xsd` (2026-12-23).  Generated server C++ is pending the
  `sila_cxx`/VS 2026 toolchain; see `docs/SILA_SERVER.md`.

## Unverified assumptions

* **The MFC/pylon units compile** — they were only statically reviewed
  (brace/paren balance, identifier consistency, deleted-symbol search).
  First action on a build machine: `msbuild 48well.sln /p:Configuration=Release
  /p:Platform=x64` and fix any complaint.  **unverified**
* `m_camera->TimestampTickFrequency` and `CGrabResultPtr::IsValid()` exist with
  these semantics in the installed pylon version (pylon 5+).  **unverified**
* The GUI behaviour changes (no `UpdateWindow()` in the timer, cached text
  bitmaps, GDI ROI overlay instead of pixel writes) are correct on real
  hardware.  **unverified**
* That the achieved frame rate matches `frameRate` (50 Hz) with 8 fitter
  threads; the analysis time per frame was not measured.  **unverified**

## Next steps (priority)

1. Build x64 Release and run one measurement; check `MED2` status, `<nFail>` in
   the `.stats.xml`, CSV row count == frame count, plots at 2 Hz.
2. Record a golden dataset (AVI + raw frames) for regression checks.
3. Move frame grab + analysis off the UI thread (worker thread + frame ring).
4. Implement `ICamera` / `IReplaySource` (replaces the removed `MY_NO_pylon`).
5. Re-implement MED2 (2-D asymmetric Gaussian + Levenberg-Marquardt) in open
   code; compare against the DLL on the golden dataset.
6. Optional: per-frame uncertainty, prominence-based peaks, AVI timestamp
   sidecar.

## Verification commands (exact, verified to work)

```bat
rem unit tests — no MFC, no hardware, no pylon
cd tests
g++ -std=c++17 -O2 -Wall -Wextra -I..\include test_core.cpp ^
    ..\source\trace.cpp ..\source\circular_buffer.cpp -o test_core.exe
test_core.exe

rem build the application (needs VS2022 + MFC + pylon)
set PYLON_DEV_DIR=C:\Program Files\Basler\pylon 7\Development
msbuild 48well.sln /p:Configuration=Release /p:Platform=x64

rem run: FOC48.exe [<parameter file>] [-e <experiment name>]
```

Runtime prerequisites: `my48WellFF_vF.dll` next to the executable, the pylon
runtime, the Arduino board on the COM port from the parameter file
(`arduinoPort`).  Optional: a local 7-Zip binary for video compression —
configured as `<lab-import-dir>\7za.exe` in the code, not stored here.

## Decisions (why the code looks like this)

| Decision | Reason |
|---|---|
| Distance stays in **pixel** in the `.csv` | the external parser/DB schema expects it; mm conversion is UI-only (`pix2mm`) |
| `trace::put(value, time, valid)` | separates "value for the file" from "value for the analysis" |
| Peak = local **minimum** with refractory period | a contraction shortens the distance; the refractory period stops double detections in a flat trough (found by the unit test) |
| Errors via `printf` → `myDBG_print` (OutputDebugString) | no console in a GUI app; MessageBox during acquisition would block |
| `nState` counts *all* finished wells, wait bounded to 5 s | the old prefix-count + `try_lock` could block the UI thread forever |
| `pixel_per_mm = pix2mm` in `InitROIs()` | two conflicting mm scales existed before |
| Peak threshold kept as `peakThresh * range` + `noiseThresh * sigma` | existing lab practice; changing it would make old and new data incomparable |

## Static x64 build and camera smoke test (2026-12-23)

* **Build:** `build_static.bat` → `x64\Release` (intermediate) → `bin\`
  (tracked bundle).  Release x64, static CRT (`/MT`) + static MFC; pylon 12
  runtime and GenTL producers bundled; `my48WellFF_vF.dll` bundled.
  `bin\` = 35 files / 44.5 MB (no PDB, no logs); `dumpbin /dependents
  bin\FOC48.exe` shows only pylon + Windows system DLLs — no MFC/VC runtime
  DLLs.  **(verified 2026-12-23)**
* **Toolchain:** Visual Studio Build Tools 2022 17.14.47 (MSVC 14.44, v143),
  MFC/ATL + Windows SDK; pylon 12 development + runtime.  The project pins
  `<PlatformToolset>v143</PlatformToolset>`.  **(verified: `vswhere`,
  `dumpbin`)**
* **Camera smoke test:** Basler camera opened (3088 × 2064, 20 fps, exposure
  5000 µs, gain 25); 10 s measurement; 221 CSV rows; timestamps `0.0000` …
  `11.0000` in 0.05 s steps; all 48 distances `0.00` (black image); `<nFail>221</nFail>`;
  `<nPeak>0</nPeak>`; `<baseline>0.000</baseline>`; `.bmp` 6.37 MB.  Output was
  `run\data\smoke\` with `-e:smoke`.  **(verified 2026-12-23)**
* **pylon 12 port:** `CBaslerUniversalInstantCamera`, universal camera/stream
  namespaces, `TimestampTickFrequency` from the GenApi node with a plausibility
  fallback to 1 GHz.  **(compiled and exercised)**
* **Caveat:** `FOC48.exe` / `my48WellFF_vF.dll` are unsigned.  Windows 11 Smart
  App Control blocks them; it was disabled by an administrator for the smoke
  test.  Lab PCs need Smart App Control off or trusted code signing; the
  Basler camera driver is still required.
* **Scripts:** `build_static.bat`, `run\run_smoke.bat`,
  `run\params_smoke.xml`, `run\params_default.xml`, `bin\README.md`.
* **Session config:** `%ProgramData%\foc48.json` is created on first start and
  updated after each save (`parameterFile`, `exportPath`, experiment/measurement,
  last CSV, camera serial; atomic write).  Startup order: command-line XML/JSON →
  `%ProgramData%\foc48.json` → `C:\labhub\import\myrPlate.xml`.  Default save
  root changed to `C:\labhub\FOC48_DATA` (`Parameters.h`, `SaveDialogWn.h`).
  Verified: explicit XML (`defaulttest`), no-argument JSON resume (`defaulttest`),
  explicit JSON (`jsontest`) and the temporary `myrPlate.xml` fallback
* **Code signing:** `bin\FOC48.exe` and `bin\my48WellFF_vF.dll` are
  Authenticode-signed with a **self-signed test certificate**
  (`bin\FOC48-code-signing.cer`, thumbprint `5BED0F5D1780DAB85F557E9A9F8A066DE0487373`;
  private key not in the repo).  `Get-AuthenticodeSignature` reports
  `UnknownError` until the public certificate is installed in Trusted Root /
  Trusted Publishers.  A self-signed certificate does **not** satisfy Windows 11
  Smart App Control; a CA-issued code-signing certificate (or SAC off / MSIX) is
  required.  `sign_bin.ps1` re-signs with a PFX or certificate thumbprint and
  timestamps via DigiCert; `build_static.bat` calls it when `FOC48_SIGN_PFX` or
  `FOC48_SIGN_SHA1` is set.
* **MED2 DLL:** `my48WellFF_vF.dll` is a closed-source module with four exports
  (`mySTEP1_48`, `mySTEP1_48e`, `mySTEP2_48`, `myTest`); no static `.lib` or
  source is in the repository.  It is loaded dynamically by `FOC48.exe` and
  therefore cannot be statically linked from the DLL alone; it remains a signed
  side-by-side module (or must be re-implemented / supplied as a static library).

## Security findings (action required — nothing sensitive copied here)

* **Credentials in git history.** The former MySQL layer hard-coded a database
  password.  It is no longer in `HEAD` (deleted in `3eed8b1`) but is still
  recoverable from history: the password literal appears in the commits
  `3eed8b1`, `4ec75dc`, `1eed8de`, `c78e866`, and `include/contractionDB.h`
  existed in 6 commits **(verified: `git log -S`, `git log -- <path>`)**.
  → **Rotate that database password**; decide between history rewrite
  (`git filter-repo`) or relying on rotation.  Run `gitleaks detect`
  (commands in `.agents/sessions/2026-12-22-review-and-hardening.md`).
* **Current tracked text files: no secret-like matches** (scan for
  `dbPass|password|token|api key|Bearer|secret|private key` → 0 hits).
  **(verified 2026-12-22)**
* **Workstation-specific absolute paths remain in source** (not secrets, but
  they hurt portability).  Left unchanged on purpose:
  `include/Parameters.h` (`exportPath` default), `include/SaveDialogWn.h`
  (same default), `source/48well.cpp` (default parameter file),
  `source/MainFrm.cpp` (7-Zip path), `source/myEHM_FIT_M_01.cpp`
  (DLL fallback paths + commented `#pragma comment(linker, ...)`).
  Generic replacements: `<lab-data-dir>`, `<lab-import-dir>`.
