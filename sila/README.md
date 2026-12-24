# FOC48SilaServer — SiLA 2 front end (C++)

This folder holds the SiLA 2 server of the FOC48 imager.  It is a **separate
process** from the MFC application on purpose:

```
scheduler / LES ──┐
                  ├── SiLA 2 (gRPC + TLS) ── FOC48SilaServer.exe
GUI SiLA client ──┘                                 │ named pipe
                                                    ▼
                                                FOC48.exe
```

* `FOC48.exe` owns the camera (pylon), the 48 ROI analyses, the ring buffers,
  the stimulation board and the files.  It is single-threaded on the UI thread.
* `FOC48SilaServer.exe` owns nothing but the SiLA feature.  It asks `FOC48.exe`
  over `\\.\pipe\foc48-sila` and maps the answers to SiLA types and errors.
* Why not link SiLA into the MFC program?  The MFC build is static (`/MT`,
  static MFC) and must stay a self-contained `bin\` bundle; `sila_cxx` needs
  C++23 and shared gRPC/OpenSSL libraries.  Two processes keep both promises,
  and a crashing client cannot take the acquisition down.

## Layout

| File | Purpose |
|---|---|
| `CMakeLists.txt` | builds the server, the GUI client and the smoke client against `sila_cxx` |
| `src/Foc48Pipe.hpp/.cpp` | named-pipe client to `FOC48.exe` |
| `src/Foc48Controller.hpp/.cpp` | the `FOC48Controller` feature implementation |
| `src/main.cpp` | argument parsing, server setup (identity, TLS, port), supervision |
| `src/StopSignal.hpp` | Ctrl+C / console-close handling |
| `src/selftest.cpp` | minimal SiLA client used to test a running server |
| `gui/` | `FOC48SilaGui.exe`: the interactive SiLA 2 client window (plain Win32) |

The contract is `../features/FOC48Controller.sila.xml`; both client and server
code are generated from it at build time, so the FDL stays the single source of
truth.

## Feature surface (v1.0)

| Element | Kind | Notes |
|---|---|---|
| `StartMeasurement` | observable command | uses the configured name/path/duration; progress %, frame count; returns name, CSV path, final status |
| `StopMeasurement` | command | stops early and saves headless |
| `UvOn` / `UvOff` | commands | 380 nm UV LEDs of the stimulation board |
| `SetExperimentName` | command | 1..255 characters |
| `SetPath` | command | absolute directory, created if missing |
| `SetDuration` | command | 0..86400 s |
| `Status` | observable property | `Idle`, `Measuring`, `Stopping`, `Error` |
| `Progress` | observable property | 0..100 % |
| `UvState` | observable property | Boolean |
| `ExperimentName`, `Path`, `Duration` | properties | current configuration |
| `LastResult` | property | `MeasurementResult` structure (name, CSV/stats path, start/end, frames, status) |

Defined execution errors: `MeasurementAlreadyRunning`, `NoMeasurementRunning`,
`CameraNotReady`, `InvalidConfiguration`, `InvalidInput`, `InvalidPath`,
`InvalidDuration`, `StimulationBoardNotAvailable`, `OutputError`.

`StartMeasurement` uses `sila::ExecutionPolicy::reject_while_running()`, so a
second start is refused with `COMMAND_EXECUTION_NOT_ACCEPTED` instead of
queueing behind a run that lasts minutes.


## Building

Requirements:

* **Visual Studio 2026 Build Tools** (MSVC 19.5x, C++23) — `sila_cxx` does not
  build with VS 2022 (MSVC 19.4).
* CMake >= 3.28 and Ninja (both ship with the Build Tools).
* `sila_cxx` (https://gitlab.com/SiLA2/sila_cxx) built/installed into a prefix
  that also has its vcpkg dependencies (gRPC, protobuf, OpenSSL, pugixml, mdns).

Build `sila_cxx` once (this takes a while - it builds gRPC from source):

```bat
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
set VCPKG_ROOT=C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\vcpkg
set VCPKG_MAX_CONCURRENCY=2
cd C:\labhub\Repos\SiLA2\sila_cxx
rem release-only triplet: a Debug + Release build of protobuf/gRPC needs hours and
rem runs out of memory with the default -j on a 16 GB machine
cmake --preset windows-msvc-release ^
      -DVCPKG_TARGET_TRIPLET=x64-windows-foc48 ^
      -DVCPKG_HOST_TRIPLET=x64-windows-foc48 ^
      -DVCPKG_OVERLAY_TRIPLETS=C:/labhub/Repos/meyerti/foc48/sila/triplets
cmake --build --preset windows-msvc-release
cmake --install build\windows-msvc-release --prefix C:\labhub\Repos\SiLA2\install
```

The first build compiles abseil, protobuf, gRPC, OpenSSL, pugixml and mdns;
expect **one to two hours** and roughly 4 GB of disk in
`sila_cxx\build\windows-msvc-release\vbt`.  Later builds are incremental.
Keep `VCPKG_MAX_CONCURRENCY` low (2): protobuf and gRPC already compile with
`/MP` (one thread per core per compiler process), so more parallel `cl.exe`
processes only cause thrashing on a 12-core/16 GB machine.

Then the FOC48 server (`build_sila.bat` in the repository root does exactly
this):

```bat
cmake -S sila -B build\sila -G Ninja -DCMAKE_BUILD_TYPE=Release ^
      -DCMAKE_TOOLCHAIN_FILE=C:\labhub\Repos\SiLA2\sila_cxx\build\windows-msvc-release\vcpkg_installed\vcpkg\scripts\buildsystems\vcpkg.cmake ^
      -DCMAKE_PREFIX_PATH=C:\labhub\Repos\SiLA2\install ^
      -DVCPKG_TARGET_TRIPLET=x64-windows-foc48 ^
      -DVCPKG_OVERLAY_TRIPLETS=<repo>\sila\triplets
cmake --build build\sila
```

Deployment: copy `FOC48SilaServer.exe` **and its DLLs** (gRPC, protobuf, OpenSSL,
abseil, ...) into `bin\sila\`.  `FOC48.exe` looks for `bin\sila\FOC48SilaServer.exe`
first and for `bin\FOC48SilaServer.exe` second, so the static GUI bundle stays
unchanged when the server is not deployed.

## Running

```bat
bin\sila\FOC48SilaServer.exe [--host 0.0.0.0] [--port 50052] [--data-dir <dir>] [--pipe <name>] [--no-supervise]
```

* Normally nobody starts it by hand: `FOC48.exe` launches it hidden at startup.
* `--data-dir` (default `%ProgramData%\FOC48\sila`) holds the server UUID and its
  generated certificate, so clients can pin the server across restarts.
* `--host 127.0.0.1` restricts the server to the local machine (default is
  `0.0.0.0` for a lab network).
* Supervision: if `FOC48.exe` is gone for three polls (about 15 s), the server
  shuts itself down so a scheduler sees the instrument as unavailable.
* One instance per session (mutex `Local\FOC48SilaServer`).

The console prints the bound port and the UUID needed by clients:

```
FOC48SilaServer: listening on 0.0.0.0:50052
FOC48SilaServer: trust it with sila::Trust::pin("...")
```

## GUI client (`FOC48SilaGui.exe`)

The interactive counterpart of the server: a small Win32 window that is a
**pure SiLA 2 client** — it never opens the camera, it only calls the feature
that `FOC48SilaServer.exe` serves.

| Area | What it does |
|---|---|
| Server / UUID | address (default `127.0.0.1:50052`) and the server UUID; the UUID is prefilled from `%ProgramData%\FOC48\sila\server-uuid`. `Connect` / `Disconnect` |
| Configuration | `SetExperimentName`, `SetPath` (with folder picker), `SetDuration`; the current values come from the read-only properties |
| Measurement | `StartMeasurement` (observable: progress bar + status + frame-driven progress), `StopMeasurement` |
| UV | `UvOn` / `UvOff`, state from the `UvState` subscription |
| Last result | `LastResult` (name, CSV/stats path, frames, status, timestamps) and "Open folder" |
| Log | every call, result and SiLA error, timestamped |

Threading (important): `_sync` calls and property subscriptions block, so

* one worker thread owns the command queue (connect, set*, start/stop, UV);
* one thread per observable property (`Status`, `Progress`, `UvState`) reads its
  `sila::Subscription<T>`;
* nothing blocks the GUI thread - results arrive as `WM_SILA_EVENT` messages
  (`SilaSession.hpp`), and subscriptions are ended with `cancel()` on disconnect.

Start it from `bin\sila\` (or directly from `build\sila\bin\`) and press
`Connect`.  Without `LockController` in the server, the GUI and an external
scheduler can control the instrument at the same time - run only one of them
until the lock feature is added.

## Testing

```bat
build\sila\bin\foc48-sila-selftest.exe 127.0.0.1:50052 <uuid> 5
```

```bat
build\sila\bin\foc48-sila-selftest.exe 127.0.0.1:50052 <uuid> 5
```

It reads the configuration properties, sets duration/experiment, runs a 5 s
measurement, prints the progress stream and the result, then reads `LastResult`.
Expected: `FinalStatus = Finished` and a CSV under
`<exportPath>\silatest\<YYYYMMDD><a>.csv`.

Without `FOC48.exe` the server still answers `SiLAService` requests, but every
FOC48 command fails with `UndefinedExecutionError` ("FOC48 is not running or does
not accept automation requests").

## Best practices applied (sila-python / unifr conventions)

* Feature, command, property and parameter names are the SiLA identifiers from
  the FDL - no locale-dependent names, `PascalCase` as in the standard.
* Observable property for status/progress/UV; observable command with progress
  and intermediate responses for the long-running measurement.
* Defined execution errors for everything a client must distinguish; unexpected
  failures become `UndefinedExecutionError`.
* All device I/O inside `co_await sila::blocking(...)`; no Executor worker is
  ever blocked, and no `_sync` client call is made from a handler.
* TLS always on, stable UUID/certificate via `persistence()`.
* `LockController` (next step) arbitrates between scheduler/LES and GUI.
