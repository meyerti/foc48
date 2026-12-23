Context / handoff — moved

The curated handoff for this project now lives in the `.agents/` directory:

| File | Content |
|---|---|
| `.agents/handoff.md` | start here: startup order, layout, secrets rules |
| `.agents/state.md` | active goal, requirements, done, blockers, next steps, decisions |
| `.agents/sessions/` | one distilled note per working session |
| `.agents/adr/` | decisions (e.g. ADR-0001 on curated handoffs) |

> **Latest build (2026-12-23):** a self-contained Release x64 bundle is
> committed in `bin/` (35 files, 44.5 MB): static CRT/MFC, pylon 12 runtime +
> GenTL producers, `my48WellFF_vF.dll`, app-local VC runtime.  Camera smoke test:
> 221 rows, timestamps 0.0000–11.0000 s, all 48 distances 0.00, nFail=221,
> nPeak=0.  See `.agents/state.md` and `docs/BUILD.md`.  The binaries are
> unsigned; Smart App Control must be off or the files signed.
>
> **Session config:** `%ProgramData%\foc48.json` (last parameter file, save root,
> experiment/measurement/CSV, camera serial) is created/updated automatically.
> Default save root: `C:\labhub\FOC48_DATA`.  Startup order: command line →
> `%ProgramData%\foc48.json` → `C:\labhub\import\myrPlate.xml`.

Project documentation stays in `docs/`:

* `docs/BUILD.md` — toolchain and how to port the camera layer
* `docs/CHANGELOG-review.md` — the defects fixed in the current revision

Quick resume:

```bash
git clone https://github.com/meyerti/foc48.git && cd foc48
# then read .agents/handoff.md -> .agents/state.md -> latest session note
```

> **Purpose of this file:** everything needed to continue work on this program,
> either by a human or by an AI assistant, on another machine.  Read this first,
> then `docs/CHANGELOG-review.md` (the list of defects fixed in the current
> revision) and `docs/BUILD.md` (toolchain, porting notes).
>
> Last update: see `git log --date=iso -- docs/CONTEXT.md`.

---

## 1. What the program is

Online analysis of 48-well plates.  A Basler USB3 camera streams video, the
image is cut into 48 wells with **two sub-regions each** (the two fluorescent
poles), the geometric centre of each pole is measured and the **distance between
the two poles** of a well is recorded over time.  A contraction shortens that
distance, so the distance trace is the primary measurement (FOC = force of
contraction, RR = contraction interval).

```
camera ─► 48 ROI pairs ─► pole centre (MED1: weighted centroid / MED2: 2-D
                          asymmetric Gaussian fit in my48WellFF_vF.dll)
       ─► 48 distances ─► ring buffers + statistics ─► peak detection
       ─► <name>.csv (raw trace, numbers only) / .stats.xml / .xml / .bmp / .avi
       ─► external lightweight parser → results database
```

Key files (all paths relative to the repository root):

| File | Role |
|---|---|
| `source/MainFrm.cpp`, `include/MainFrm.h` | frame window: camera, grab loop, ROI geometry, analysis, traces, file output (has a data-flow header comment) |
| `include/Parameters.h` | every parameter of a run + XML read/write (has a parameter reference table) |
| `include/trace.h`, `source/trace.cpp` | one well: raw + filtered traces, baseline, peak detection |
| `include/circular_buffer.h`, `source/circular_buffer.cpp` | ring buffer with running sum/min/max/σ/skew/kurtosis |
| `source/myEHM_FIT_M_01.cpp`, `include/myEHM_FIT_M_01.h` | wrapper around the closed-source fitter `my48WellFF_vF.dll` (calibration + 8-thread LM fit) |
| `source/myPlot.cpp`, `include/myPlot.h` | the 48 real-time plot windows |
| `source/48well.cpp` | `CWinApp`: start-up sequence, menu commands |
| `source/USBstimulationBoard.cpp` | Arduino stimulation board (serial protocol in a comment block) |
| `Stimulationsboard/*.ino` | Arduino firmware (USB light/stimulation board) |
| `include/tinyxml2.*` | XML parser (third party) |
| `tests/test_core.cpp` | unit tests for the analysis core (no MFC, no hardware) |

---

## 2. Requirements / decisions that must be preserved

These came from the user and are **not** negotiable without asking:

1. **`0.0` in the `.csv` means "failed measurement".**  The external parser
   reads numbers only and NaNs would break it.  Therefore: failed samples are
   written as `0.0`, but they are flagged as *invalid* internally and never
   reach the filters, the noise estimate or the peak detector (otherwise they
   look like a maximal contraction).
2. **The `.csv` contains no header line** – column 0 is the time in seconds,
   columns 1..48 are the 48 well distances in pixel.
3. **The database is gone.**  A separate lightweight parser now reads the `.csv`
   and pushes it into the MySQL results database.  Do not reintroduce DB code.
4. **Unused parameters stay.**  Many parameters (`RR`, buffer sizes, ...) are
   prepared for later use - do not delete them just because they are unused.
5. **`pixUse` semantics (MED1):** it is the fraction of the brightest pixels of
   an ROI half; with 2–5 % of a ~12 mm² ROI the background is already excluded,
   and *all* pixels above the resulting threshold contribute to the centroid.
   No explicit background subtraction is wanted.
6. **`MY_NO_pylon` was removed.**  It was a placeholder for post-processing
   recorded video.  That feature must be **re-implemented elegantly** (planned:
   a replay source behind a camera interface, see `docs/BUILD.md` §"Removing the
   pylon dependency").  Do not reintroduce `#ifdef`-guarded half-builds.
7. **pylon is required to build** (the source uses pylon's C++ API and Basler
   GenApi node names directly).  A generic GenICam/vendor driver cannot be
   dropped in without the `ICamera` port described in `docs/BUILD.md`.


---

## 3. State of the work (this revision)

### Done and verified

* **Code review fixes** – full list in `docs/CHANGELOG-review.md` (P0 crashes,
  P1 scientific correctness, P2 performance, P3 housekeeping).  Highlights:
  mismatched `new[]`/`free()`, `NaN` kurtosis, parameter file round-trip,
  CSV off-by-one, phantom contractions from failed measurements, the DLL
  wrapper hang (`nState`/`try_lock`), `m_image.Release()` race, timer
  double-start, 48-plot repaint cost, text-bitmap cache, camera clock from the
  camera, `0.0`/validity handling, `MY_NO_pylon` removal, MySQL removal.
* **Analysis core is compiled and unit tested** (`tests/test_core.cpp`):
  ring buffer semantics, statistics (incl. the kurtosis fix), peak detection on
  a synthetic twitch train, and the "failed sample must not create a peak" case.
  **37/37 assertions pass**, warning-free with `-Wall -Wextra`.
* **Documentation**: `README.md`, `docs/BUILD.md`, `docs/CHANGELOG-review.md`,
  this file, plus file/function comments in the sources.

### Not verified (important)

* **The MFC/pylon units have not been compiled** in the environment where this
  revision was prepared (no Visual Studio/MFC/pylon/Windows SDK available).
  They were checked by static review (brace/paren balance, identifier
  consistency, search for removed symbols).  **First action on the new machine:
  build x64 Release and fix any compiler complaint.**
* Two pylon API details deserve a look on the first build because only the SDK
  can confirm them: `m_camera->TimestampTickFrequency` and
  `CGrabResultPtr::IsValid()` (both pylon 5+).
* The GUI behaviour changes (no `UpdateWindow()` in the timer, cached text
  bitmaps, GDI ROI overlay instead of pixel writes) are untested on hardware.

---

## 4. Suggested next steps (priority order)

1. **Build + run one measurement** on the lab machine (`docs/BUILD.md`).
   Check: `MED2` status in the status bar, `<nFail>` in the `.stats.xml` stays
   small, `.csv` row count == frame count, plots update at 2 Hz.
2. **Record a reference measurement** (AVI + raw frames) as a golden dataset.
3. **Move the grab loop off the UI thread** (`RetrieveResult` + analysis into a
   worker thread with a lock-free frame ring).  This is the biggest remaining
   robustness/performance item; today a slow analysis delays repainting.
4. **Re-implement the video-replay feature** as an `ICamera`/`IReplaySource`
   backend (see `docs/BUILD.md`), replacing the removed `MY_NO_pylon` idea.
5. **Re-implement MED2 in open code** (2-D asymmetric Gaussian + LM, e.g. Eigen)
   so the core science is auditable and testable; keep the DLL as an oracle for
   comparison on the golden dataset.
6. Optional: per-frame uncertainty from the fit, robust (prominence-based) peak
   detector on a long baseline, header/metadata file for the AVI timestamps.

---

## 5. How to build / test / run

```bat
rem build (x64, needs VS2022 + MFC + pylon)
set PYLON_DEV_DIR=C:\Program Files\Basler\pylon 7\Development
msbuild 48well.sln /p:Configuration=Release /p:Platform=x64

rem unit tests (no MFC, no hardware) - MinGW or MSVC
cd tests
g++ -std=c++17 -O2 -Wall -Wextra -I..\include test_core.cpp ..\source\trace.cpp ..\source\circular_buffer.cpp -o test_core.exe
test_core.exe

rem run: FOC48.exe [<parameter file>] [-e <experiment name>]
```

Runtime prerequisites: `my48WellFF_vF.dll` next to the exe, the pylon runtime,
and the Arduino board on the COM port from the parameter file (`arduinoPort`).
Optional: `C:\Labhub\Import\7za.exe` for video compression.

---

## 6. Session log (why things are the way they are)

| Decision | Reason |
|---|---|
| Distance stays in **pixel** in the `.csv` | the external parser/DB schema expects it; mm conversion is UI-only (`pix2mm`) |
| `trace::put(value, time, valid)` | separates "value for the file" from "value for the analysis" |
| Peak = local **minimum** with refractory period | a contraction shortens the distance; the refractory period stops double detections in a flat trough (found by the unit test) |
| Errors are reported via `printf` → `myDBG_print` (OutputDebugString) | no console in a GUI app; MessageBox during acquisition would block |
| `nState` counts *all* finished wells, wait bounded to 5 s | the old prefix-count + `try_lock` could block the UI thread forever |
| `pixel_per_mm = pix2mm` in `InitROIs()` | two conflicting mm scales existed before |
| Peak threshold kept as `peakThresh * range` + `noiseThresh * sigma` | existing lab practice; changing it would make old and new data incomparable |
