# 2026-12-24 — SiLA 2 server and GUI/automation split

## Done

- `features/FOC48Controller.sila.xml` (FDL 1.0) is now served by a real server:
  `sila/` (CMake + `sila_cxx`) builds `FOC48SilaServer.exe` and
  `foc48-sila-selftest.exe`.  `Foc48Controller` implements StartMeasurement
  (observable, progress + frames), StopMeasurement, UvOn/UvOff,
  SetExperimentName, SetPath, SetDuration, observables Status/Progress/UvState
  and properties ExperimentName/Path/Duration/LastResult.
- **SiLA 2 client GUI: `sila/gui/`** builds `FOC48SilaGui.exe` (plain Win32,
  C++23).  It is a pure SiLA 2 client of the server: connection panel
  (address + UUID, prefilled from `%ProgramData%\FOC48\sila\server-uuid`),
  configuration (`SetExperimentName`, `SetPath` with folder picker,
  `SetDuration`), `StartMeasurement`/`StopMeasurement` with progress bar and
  status, `UvOn`/`UvOff`, `LastResult` view with "Open folder", timestamped log.
  `SilaSession` runs every blocking `_sync` call on one worker thread and each
  observable property (`Status`, `Progress`, `UvState`) on its own subscription
  thread; results are posted as `WM_SILA_EVENT` messages, subscriptions are
  ended with `cancel()` on disconnect.
- `FOC48.exe` stays the program that owns camera/analysis/files and now also
  publishes `\\.\pipe\foc48-sila` (`include/SilaBridge.h`,
  `source/SilaBridge.cpp`) and starts `bin\sila\FOC48SilaServer.exe` at launch
  (`CMainFrame::SilaLaunchServer`).
- Automation block in `source/MainFrm.cpp`: `ExecuteSilaRequest`,
  `OnSilaRequest` (WM_SILA_REQUEST, UI thread), `SilaStartMeasurement`,
  `SilaStopMeasurement`, `SilaSetUv`, `SilaSaveHeadless`, `SilaProgress`,
  `SilaStatus`.  `StopMeasurement()` branches on `bSilaMode`: no dialog, no
  auto-close, headless save.
- `build_sila.bat` builds + deploys the server with its DLLs to `bin\sila\`;
  `run\params_sila_test.xml` keeps the program running for automation
  (duration 6 s, 1000 measurements, no auto save/close).
- Docs: `docs/SILA_SERVER.md` (architecture, feature table, security),
  `sila/README.md` (build/run/test), README SiLA section, `.agents/state.md`.

## Verification

- `FOC48.exe` builds with VS 2022 BuildTools (has MFC); `sila_cxx` needs
  VS 2026/msvc 14.52 (installed 2026-12-24 from
  `https://aka.ms/vs/stable/vs_BuildTools.exe`).
- Pipe protocol end to end (verified: PowerShell named-pipe client):
  `ping` → `OK foc48`; `set.duration 6`, `set.experiment silatest`,
  `set.path <lab-data>\sila` → stored; `measure.start` → `OK started`;
  `status` `Measuring`, `progress` 18→100, `frames` 22→141;
  `last.result` → root, CSV, stats, 55.784, 62.936, 141, `Finished`;
  `measure.stop` afterwards → `ERR no measurement is running`.
- Headless files (verified): `20261224a.csv` (141 rows × 48 wells, all `0.00`),
  `.xml`, `.stats.xml` (`nFail=141`, `nPeak=0`), `.bmp` in
  `run\data\sila\silatest`.
- `sila_cxx`/protobuf builds must run Release-only with
  `VCPKG_MAX_CONCURRENCY=6` on this 16 GB machine; a Debug+Release build with
  `-j13` fails in `libprotoc` (cl.exe dies, exit 0xFFFFFFFF).

## MCP Findings (redacted)

- none — no MCP server was invoked

## Unverified Assumptions

- `FOC48SilaServer.exe` + `foc48-sila-selftest.exe` compile and link: the
  `sila_cxx` build (vcpkg protobuf/grpc/openssl) was still running when this
  note was written; check `build_sila.bat` output and
  `build\sila\bin\FOC48SilaServer.exe`.
- TLS pinning works from an external client (`sila::Trust::pin(<uuid>)`):
  needs a run of `foc48-sila-selftest` against the real server.
- `LockController` is not implemented yet; a scheduler and the GUI client can
  both call the feature at the same time.

## Commit SHA & MCP server/tool versions

- commits: `a009948` (FDL + plan), `b443efa` (server + pipe + headless save),
  plus a follow-up "fix(sila): correct includes ..." commit
- host tools: VS 2022 BuildTools 17.14 (MFC app), VS 2026 BuildTools 18.13 /
  msvc 14.52.37025, CMake 4.3.1, vcpkg 2026-09-26
- MCP servers: none

## Resume Command

```bash
git clone https://github.com/meyerti/foc48.git && cd foc48
# then read, in order:
#   .agents/handoff.md  ->  .agents/state.md  ->  this file  ->  sila/README.md
```
