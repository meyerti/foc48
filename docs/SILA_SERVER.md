# FOC48 SiLA 2 server (C++ implementation)

## Status

* Feature definition: `features/FOC48Controller.sila.xml` (validated against
  `FeatureDefinition.xsd`, 2026-12-23).
* Server implementation: **not yet compiled**.
* Intended library: `sila_cxx` (FDL -> generated C++23 server, gRPC).
* Current toolchain: VS 2022 Build Tools 17.14 / MSVC 14.44. `sila_cxx` requires
  **MSVC 19.52 (Visual Studio 2026) or later**; the VS 2026 Build Tools
  bootstrapper is reachable, but that installation is the blocker before the
  server can be built.

## Feature surface (v1.0)

Feature `FOC48Controller`, originator `de.meyerti`, category `instruments`.

| Element | Kind | Contract |
|---|---|---|
| `StartMeasurement` | Observable command | no parameters; uses configured name/path/duration; final `MeasurementName`, `CsvPath`, `FinalStatus`; intermediate `ProgressPercent`, `Frames`; errors `MeasurementAlreadyRunning`, `CameraNotReady`, `InvalidConfiguration`, `OutputError` |
| `StopMeasurement` | Command | response `Stopped`; error `NoMeasurementRunning` |
| `UvOn` | Command | switches the 380 nm UV LEDs on; response `UvIsOn`; error `StimulationBoardNotAvailable` |
| `UvOff` | Command | switches the UV LEDs off; response `UvIsOn`; error `StimulationBoardNotAvailable` |
| `SetExperimentName` | Command | parameter `ExperimentName` (1..255 chars); response `StoredExperimentName`; error `InvalidInput` |
| `SetPath` | Command | parameter `Path` (1..1024 chars); response `StoredPath`; errors `InvalidPath`, `OutputError` |
| `SetDuration` | Command | parameter `Duration` (0..86400 s); response `StoredDuration`; error `InvalidDuration` |
| `Status` | Observable property | `Idle`, `Measuring`, `Stopping`, `Error` |
| `Progress` | Observable property | Real 0..100 |
| `ExperimentName` | Property | current experiment name |
| `Path` | Property | current output directory |
| `Duration` | Property | current duration [s] |
| `UvState` | Observable property | Boolean |
| `LastResult` | Property | `MeasurementResult` structure (name, CSV/stats paths, start/end, frames, status) |

Core features provided by the server framework: `SiLAService`; `LockController`
should be added so an external scheduler and the GUI client cannot control the
instrument simultaneously.

## Integration with the MFC application

```
FOC48.exe (MFC, UI thread)
  CMainFrame ── SilaBridge (command queue / named pipe)
  SilaBridge ── FOC48SilaServer.exe (sila_cxx, gRPC, worker threads)
  GUI client ── SiLA 2 ── FOC48SilaServer.exe
```

Two options:

1. **Separate `FOC48SilaServer.exe` (recommended for the first build).**  Build
   it with CMake/`sila_cxx` and a `/MD` runtime, keep the existing MFC build
   (`/MT`) unchanged, and communicate over a local named pipe.  `FOC48.exe`
   starts it at launch and passes the pipe name/port.
2. **In-process server.**  Link `sila_cxx` and gRPC into the MFC executable.
   This requires matching the C++ standard (23), runtime (`/MT` vs `/MD`) and
   static/dynamic dependencies, and makes the executable much larger.

`SilaBridge` must never call MFC from a gRPC worker thread.  Each command is
queued to the UI thread (`PostMessage`/`WM_APP` + condition variable) and the
handler waits for the result.  Only simple values cross the boundary
(status/progress/paths); images stay out of v1.

Command mapping:

| SiLA command | C++ action |
|---|---|
| `StartMeasurement` | `CMainFrame::StartMeasurement()` (camera must be grabbing; configured duration/path/name) |
| `StopMeasurement` | new `StopMeasurementFromSila()`: stop grabbing/timers, save headless (no `SaveDialog`), keep the app/server alive |
| `UvOn` / `UvOff` | `stimulationBoard.setUV(true/false, bUvFlash, m_camera->ExposureTime())`; error if no board |
| `SetExperimentName` | `parameters.ExpName(...)` + `expName`; reject empty/while measurement if desired |
| `SetPath` | validate/create directory, `parameters.ExportPath(...)` + `filePath` |
| `SetDuration` | `measurementDuration` (and `parameters.Duration(...)`) |
| `Status` / `Progress` | `bMeasuring`, `iFrame`, `measurementStartTime`, `m_time` |
| `LastResult` | headless `rootName`, CSV/stats paths, frame count, timestamps |

`StartMeasurement` currently uses the GUI measurement schedule and `StopMeasurement`
may save/close the application.  For SiLA the first implementation must add
headless start/stop/save paths that do not open dialogs and do not close the
server.

## Server configuration / security

* Port: 50052 by default; host/port configurable in `%ProgramData%\foc48.json`
  (`sila` section) or command line.
* `sila_cxx` requires TLS; it creates a persistent self-signed identity in a data
  directory (`%ProgramData%\FOC48\sila`).  Clients trust the server by UUID or
  certificate; discovery is not supported on Windows in `sila_cxx` 1.0.
* Server name/type/description/version: `FOC48`, `FOC48Controller`, `1.0`.
* Add `LockController`; clients (scheduler/LES or GUI) acquire the lock before
  controlling the instrument.

## Build/toolchain note

`sila_cxx` dependencies: gRPC, protobuf, OpenSSL, pugixml, mdns (vcpkg).  The
repository has CMake 3.31 and vcpkg 2025-11-19; the VS 2026 Build Tools
bootstrapper is available at `https://aka.ms/vs/18/release/vs_BuildTools.exe`.

Until VS 2026 + `sila_cxx` are installed, the generated server C++ cannot be
compiled.  The older `sila_cpp` (C++17, Qt/gRPC) could build with VS 2022 but is
superseded by `sila_cxx`; a hand-written gRPC server is not recommended because
it would lose SiLA conformance, TLS, observability and error handling.
