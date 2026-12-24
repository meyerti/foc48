# FOC48 – 48 well tissue plate analysis

Online analysis of 48-well plates.  A Basler USB3 camera streams video, the
image is cut into 48 wells with two sub-regions each (the two fluorescent
poles), the geometric centre of each pole is measured and the distance between
the two poles of a well is recorded over time.

```
camera ──► 48 ROI pairs ──► pole centre (MED1: weighted centroid / MED2: 2-D
                            asymmetric Gaussian fit inside my48WellFF_vF.dll)
        ──► distance per well ──► raw trace ──► peak detection
        ──► <measurement>.csv / .stats.xml / .xml / .bmp / .avi
```

## Project background (myrImager / FOC48)

**myrImager** is the optical instrument around this analysis program: a 48-well
myrPlate (6 x 8 wells, 9 x 18 mm pitch), a Basler USB3 camera + telecentric lens,
a tablet/PC and a base with an optical/electrical stimulation board and a
barcode reader.  Each well contains an engineered tissue construct - usually an
**engineered human myocardium (EHM) ring** - cast around two flexible poles.
The camera measures the inter-pole distance; contraction pulls the poles
together, so the distance trace is a direct optical readout of contractility.
The instrument exists as a desktop and an incubator version.

**Workflow:** cast the constructs (day 0) and culture them; load/identify the
plate and verify the ROI/plate view; record a time series (30-60 fps, minutes,
optional repeats every few hours, optional UV/optogenetic/electrical
stimulation); analyze/fit peaks and export metrics; repeat over hours/days and
upload to the database for longitudinal analysis.  EHM contracts
spontaneously/optogenetically/electrically; ECT is non-contractile (baseline
tension); ESM is stimulated tetanically.

**Why time series:** contractility is dynamic - frequency, amplitude,
contraction/relaxation velocities, arrhythmia, baseline drift and chronic drug
effects need many frames and repeated measurements.  Each well can serve as its
own baseline; failed frames must never look like contractions (`0.0` in the CSV
is "failed", flagged invalid internally).

**Why the database:** a screen is many plates x 48 wells x many days x
conditions.  The CSV is the raw trace; the database stores the plate/ring/
measurement event tree, per-well forces, peaks, metrics and control/day-0
references for cross-plate queries, normalization, QC and provenance.  The
Python successor `smartlab-network/open-foc48` implements the per-plate SQLite
schema and upload; `%ProgramData%\foc48.json` is only a local session pointer.

**SiLA 2 / GUI separation:** the acquisition is meant to run unattended in a
laboratory automation environment *and* be operated interactively.  The C++
program therefore exposes a SiLA 2 server (`FOC48SilaServer.exe`,
`features/FOC48Controller.sila.xml`) that an external scheduler/LES **or** a GUI
acting as a SiLA client can drive: start/stop measurement, UV on/off, set
experiment name, output path and duration, observable status/progress/UV and the
last result.  `FOC48.exe` starts the server at launch and stays the component
that owns camera, analysis and files; the server reaches it over the local
automation pipe (`\\.\pipe\foc48-sila`), so no SiLA worker thread ever touches
pylon or MFC.  `SiLAService` is mandatory; `LockController` arbitrates between
scheduler and GUI.  See `docs/SILA_SERVER.md` and `sila/README.md`.

**Stimulation board:** Arduino-compatible ATmega32U4 board in the instrument
base, optical or electrical variants.  The optical board uses UV LEDs (~380 nm)
to excite pole fluorescence for contrast/pole tracking and ~525 nm LEDs to
stimulate optogenetically modified cardiomyocytes; camera Line 4 / Exposure
Active can synchronize the flash (verify the board revision).  The board is
optional for camera-only runs (`bStimulate = 0`).

The full student introduction, workflow, database model, SiLA plan and glossary
is in the Python successor repository: `open-foc48/docs/PROJECT_OVERVIEW.md`.


## Building

### Requirements

| Component | Needed for | Notes |
|---|---|---|
| Visual Studio 2022 (v143) with **MFC for v143** | the GUI | Project: `48well.sln`, configuration **x64** |
| **Basler pylon 6/7 SDK** | camera access | `PYLON_DEV_DIR` must point at the pylon development folder |
| `my48WellFF_vF.dll`, `lib/*.lib` | pole fitting (MED2) | already in the repository |
| 7-Zip (`C:\Labhub\Import\7za.exe`) | optional video compression | see `parameters.CompressVideo` |

> **MySQL is no longer required.**  The database code was removed; a separate
> lightweight parser reads the `.csv` files and pushes them into the results
> database.

### Do I need the pylon SDK, or can I use a generic camera driver?

**The pylon SDK is required to compile this program as it stands.**  The source
uses pylon's C++ API directly, not a generic image-source interface:

* `Pylon::CBaslerUsbInstantCamera`, `CGrabResultPtr`, `CPylonImage`,
  `CPylonBitmapImage`, `CAviWriter`, `CPylonImageWindow`
* GenApi node names that are Basler specific: `ShutterMode_GlobalResetRelease`,
  `LineSelector_Line4`, `LineSource_ExposureActive`, `BalanceRatioSelector`,
  `ReverseX`, `MaxNumBuffer`, `TimestampTickFrequency`, …

A generic GenICam/GenTL driver ("henicam" style vendor DLL) or a Hikvision/Huawei
SDK cannot be dropped in: the class names, the node names and the image/bitmap/
AVI helpers do not exist there.  The options are:

1. **Install pylon** (free download, works with any Basler camera, and only
   needed on the build machine) – recommended, no source change.
2. **Port the camera layer** to GenICam GenTL / the vendor SDK.  That means
   replacing the camera setup in `CMainFrame::InitCamera()` and the grab calls
   (`StartCamera`, `StopCamera`, `myCheckFrame`) with an interface such as
   `ICamera { bool Open(); bool Start(); bool Grab(CGrabResult&); ... }`.
   Everything else (ROI geometry, fitting, traces, peak detection, file output)
   is camera independent – see `docs/BUILD.md`.
3. **Post-processing of recorded video** (analysis without a camera) is planned
   to be re-implemented as a separate replay source behind the same camera
   interface.  It is not available in this revision.

### Build with MSBuild (command line)

```bat
set PYLON_DEV_DIR=C:\Program Files\Basler\pylon 7\Development
msbuild 48well.sln /p:Configuration=Release /p:Platform=x64
```

The executable and all required DLLs must be in the same folder
(`my48WellFF_vF.dll`, the pylon runtime, `mysqlcppconn*.dll` is **gone**).

### Unit tests (no Visual Studio, no pylon needed)

The analysis core (`circular_buffer`, `trace`, peak detection) is free of MFC and
can be built with any C++17 compiler:

```bat
cd tests
g++ -std=c++17 -O2 -I..\include test_core.cpp ..\source\trace.cpp ^
    ..\source\circular_buffer.cpp -o test_core.exe
test_core.exe
```

### Static, self-contained x64 build

`build_static.bat` builds Release x64 with the static CRT (`/MT`) and static
MFC (`UseOfMfc=Static`) and then deploys the runtime next to the executable:
the pylon runtime DLLs, the GenTL producers (`*.cti`), the app-local VC runtime
used by pylon and `my48WellFF_vF.dll`.  The resulting `bin\` folder needs
**no Visual C++ redistributable and no MFC DLL**; only the camera driver
(pylon) has to be installed on the acquisition PC.  `x64\Release` is the
intermediate MSBuild output (git-ignored); the shippable, tracked bundle is
`bin\` (see `bin\README.md`).

The stimulation board is optional when `bStimulate` is `0` (camera-only
acquisition).  A camera-only smoke test that runs one measurement and writes
the usual files under `run\data\` is `run\run_smoke.bat`.


## Running

```bat
bin\FOC48.exe [<parameter file>] [-e:<experiment name>]
```

Without an argument, FOC48 resolves the parameter file in this order:

1. the command-line path (XML parameter file, or a JSON session config with `parameterFile`),
2. `%ProgramData%\foc48.json` (written by the last save),
3. `C:\labhub\import\myrPlate.xml`.

The default save root is `C:\labhub\FOC48_DATA`.

### Session config (`%ProgramData%\foc48.json`)

The program creates this file on first start and updates it after every saved
measurement.  It is a flat JSON object:

```json
{
  "version": 1,
  "parameterFile": "C:\\labhub\\import\\myrPlate.xml",
  "exportPath": "C:\\labhub\\FOC48_DATA",
  "experimentName": "20261223a",
  "measurementName": "20261223a",
  "lastCsv": "C:\\labhub\\FOC48_DATA\\20261223a\\20261223a.csv",
  "lastSaved": "20261223 12:58:38",
  "cameraSerial": "24495703"
}
```

`parameterFile` is an **absolute** path; `exportPath` is applied as the save
root when the parameter XML has no `<exportPath>` tag; `experimentName` is
resumed when no `-e:` is given.  An explicit path can be passed as the first
argument (XML parameter file or JSON config) or with
`-c:<config.json>` / `--config:<config.json>`.

Startup resolution order:

1. the command-line path (XML or JSON),
2. `%ProgramData%\foc48.json` (if it points to an existing parameter file),
3. `C:\labhub\import\myrPlate.xml`.

### SiLA 2 automation (scheduler, LES or GUI client)

```
   scheduler / LES ──┐
                     ├─ SiLA 2 (gRPC + TLS) ── FOC48SilaServer.exe
   GUI (SiLA client) ┘                                │  named pipe
                                                      ▼
                                                  FOC48.exe  (camera, analysis, files)
```

* `FOC48.exe` creates the pipe and starts `bin\sila\FOC48SilaServer.exe` at
  launch (hidden).  The GUI keeps working exactly as before; the server is
  optional and its absence only means "no automation".
* `bin\sila\FOC48SilaGui.exe` is the interactive SiLA 2 client: connect to the
  server, set experiment/path/duration, start/stop a measurement (progress bar),
  switch the UV light, read the last result.  It talks only SiLA 2 - never the
  camera.
* The server serves `FOC48Controller` 1.0 from
  `features/FOC48Controller.sila.xml`: `StartMeasurement` (observable, with
  progress and frame count), `StopMeasurement`, `UvOn`, `UvOff`,
  `SetExperimentName`, `SetPath`, `SetDuration`; observables `Status`,
  `Progress`, `UvState`; properties `ExperimentName`, `Path`, `Duration`,
  `LastResult`.
* Measurements started over SiLA are **headless**: no save dialog, no
  auto-close.  Files are written as
  `<exportPath>\<experiment>\<YYYYMMDD><a..z>.{csv,xml,stats.xml,bmp,avi}`.
* TLS is always on (SiLA requirement).  On first start the server creates a
  certificate and a UUID in `%ProgramData%\FOC48\sila`; clients pin the server
  with `sila::Trust::pin("<uuid>")`.  Port 50052 by default
  (`--port`, or `FOC48_SILA_PORT`).
* A smoke client is built with the server:
  `foc48-sila-selftest <host:port> <uuid> [duration]`.

Building the server needs the `sila_cxx` C++23 toolchain (Visual Studio 2026 /
MSVC 19.5x, vcpkg for gRPC, protobuf, OpenSSL, pugixml, mdns); see
`sila/README.md`.  The MFC program itself does **not** link SiLA - it only needs
the pipe, so the static `bin\` bundle stays self-contained.



For every measurement `<root name>.*`:

| File | Content |
|---|---|
| `.csv` | numeric only: `time_s, well A1 … H6` – distances in **pixel**; `0.0` = failed measurement |
| `.stats.xml` | per well: peaks, RR, baseline, noise, SNR (dB), failed samples |
| `.xml` | the parameter set used for the measurement |
| `.bmp` | last frame |
| `.avi` | video ring (optional, `imageBuffer` frames) |

The `.csv` contains no header line on purpose – values are read numerically and
`0.0` marks a failed measurement.

## Documentation

* `docs/CONTEXT.md` – project map, requirements, current state, next steps,
  **and how to hand the work over to another machine / AI session**
* `docs/AI_SESSION.md` – copy-paste prompt to continue the work in a new session
* `docs/BUILD.md` – detailed build / porting notes
* `docs/CHANGELOG-review.md` – list of the defects fixed in this revision
