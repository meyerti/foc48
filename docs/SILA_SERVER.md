# FOC48 SiLA 2 server (C++ implementation)

## Status

* Feature definition: `features/FOC48Controller.sila.xml` (validated against
  `FeatureDefinition.xsd`).
* Server: `sila/` (separate executable `FOC48SilaServer.exe`), built with
  `sila_cxx` (C++23, gRPC/TLS).  Toolchain: Visual Studio 2026 Build Tools
  (MSVC 19.5x) - `sila_cxx` does not build with VS 2022 (MSVC 19.4).
* GUI side: `include/SilaBridge.h` / `source/SilaBridge.cpp` (named-pipe server
  in `FOC48.exe`) plus the automation block in `source/MainFrm.cpp`.
* The FDL is the contract for both sides; codegen produces the client types too,
  so a future GUI is a thin SiLA client of this server.

## Architecture (implemented)

```
FOC48.exe (MFC, static /MT, owns camera + analysis + files)
  CMainFrame ── SilaBridge (named pipe \\.\pipe\foc48-sila, UI-thread marshalling)
FOC48SilaServer.exe (sila_cxx, gRPC + TLS, C++23)
  Foc48Controller ── Foc48Pipe (pipe client)
  FOC48SilaGui.exe  ── SiLA 2 ── FOC48SilaServer.exe   (interactive client)
  scheduler / LES   ── SiLA 2 ── FOC48SilaServer.exe   (automation)
```

`FOC48SilaGui.exe` (`sila/gui/`) is the interactive client: connection panel
(address + UUID), configuration (`SetExperimentName`, `SetPath`, `SetDuration`),
`StartMeasurement`/`StopMeasurement` with progress bar, `UvOn`/`UvOff`, the
`LastResult` view and a timestamped log.  It is a pure SiLA 2 client - it never
touches the camera - and it runs the blocking client calls on worker threads
(`SilaSession`), so the window never freezes.

Two processes, not one, because the GUI must stay a self-contained static
bundle (`bin\`, `/MT`, static MFC) while `sila_cxx` needs C++23 and shared
gRPC/OpenSSL libraries.  `FOC48.exe` starts the server hidden at launch and
deletes nothing when it is missing (automation is optional).

No MFC call ever happens on a SiLA worker thread: the pipe thread posts
`WM_SILA_REQUEST` to `CMainFrame`, waits for the UI thread to fill the response
and returns it.  See `include/SilaBridge.h` for the command list.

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

## Integration with the MFC application (implemented)

| SiLA command | C++ action |
|---|---|
| `StartMeasurement` | `CMainFrame::SilaStartMeasurement()` → `StartMeasurement()` with `bSilaMode` set: camera starts, stop timer arms, observable progress |
| `StopMeasurement` | `CMainFrame::SilaStopMeasurement()` → `StopMeasurement()`; sees `bSilaMode`, saves headless and keeps the application alive |
| `UvOn` / `UvOff` | `CMainFrame::SilaSetUv()` → `stimulationBoard.setUV(on/off, bUvFlash, m_camera->ExposureTime())`; error when `bStimulationBoardOK` is false |
| `SetExperimentName` | `expName` + `parameters.ExpName(...)`; `filePath` recomputed |
| `SetPath` | creates the directory, `parameters.ExportPath(...)` + `filePath`, `bFilePathSet = true` |
| `SetDuration` | `measurementDuration` (and `parameters.Duration(...)`) |
| `Status` / `Progress` / `UvState` | `bMeasuring`/`bSilaMode`, elapsed time / `measurementDuration`, `bSilaUvOn` (polled once per second) |
| `LastResult` | `silaRoot`, `silaCsv`, `silaStats`, `silaStartedAt`, `silaFinishedAt`, `silaFrames`, `silaLastStatus` |

`SilaSaveHeadless()` is the dialog-free twin of `Save()`: it picks the first
free `<exportPath>\<experiment>\<YYYYMMDD><a..z>` root, writes `.csv`, `.xml`,
`.stats.xml`, optional `.trace.csv`, `.bmp` and `.avi`, and updates
`%ProgramData%\foc48.json`.  Only simple values cross the pipe (status,
progress, paths); images stay inside the GUI.

## Server configuration / security

* Port: 50052 by default (`--port`, or `FOC48_SILA_PORT`); `--host` defaults to
  `0.0.0.0` for a lab network, `127.0.0.1` restricts it to the machine.
* TLS is always on (SiLA requirement).  On first start the server creates a
  certificate and a UUID in `%ProgramData%\FOC48\sila` (`--data-dir`); clients
  pin the server with `sila::Trust::pin("<uuid>")`.
* Server name/type/description/version: `FOC48`, `FOC48Controller`, `1.0`.
* One server instance per session (mutex `Local\FOC48SilaServer`).
* Supervision: three failed `ping`s (about 15 s) end the server, so a scheduler
  sees the instrument as unavailable instead of a dead feature.
* Next step: `LockController` so an external scheduler and the GUI client cannot
  control the instrument simultaneously.

## Build

```bat
build_sila.bat
```

It configures `sila/` with the VS 2026 toolchain and the `sila_cxx` vcpkg
toolchain, builds `FOC48SilaServer.exe` + `foc48-sila-selftest.exe` and deploys
them with their DLLs to `bin\sila\`.  Details in `sila/README.md`.

`FOC48.exe` does not link SiLA: the static `bin\` bundle (no VC redistributable,
no MFC DLL) only gains the optional `bin\sila\` folder.
