# Fixes applied in this revision

Every item refers to the code review.  Format: *location* - *defect* - *fix*.

## P0 - crashes, corruption, hangs, silent data loss

| Location | Defect | Fix |
|---|---|---|
| `myPlot.cpp` `serie::~serie` | `new value[]` released with `free()` -> heap corruption (the reason for the old "HEAP error" comment) | `delete[]` |
| `myPlot.cpp` `serie::Reset` | released the array and left a NULL pointer; the next `AddPoint()` wrote through NULL | keeps/re-creates the buffer |
| `circular_buffer.cpp` `kurtosis()` | divided by `dev`, which was declared `0.0` and never assigned -> `inf`/`NaN` in every `.stats.xml` | `dev = DEV()`, returns 0 when sigma = 0 |
| `Parameters.h write()/read()` | no `<Parameters>` root was written; `gain`/`Gain`, `autoSafe`/`autoSave` mismatched; `bStimulate`, `xGrid`, `yGrid`, `externalTrigger`, `uvFlash`, `interval`, `measurements` were not round-tripped -> a saved parameter file could not be read (NULL dereference) | root element added, all tags symmetric, `read()` returns FALSE on a broken file and tolerates a foreign root |
| `Parameters.h read()` | `elem->GetText()` can be NULL (`<tag/>`) -> crash | `myTagText()` helper |
| `MainFrm.cpp writeTraces()` | for measurements shorter than the ring buffer the newest sample was never written; two index loops | one chronological loop over `firstEle()/NVAL()` |
| `MainFrm.cpp calcDistanceP()` | `double dOut[48]` uninitialised; a failed `myANA_48()` then produced garbage distances | zero-initialised + validity flag |
| `trace.cpp put()/findPeak()` | a failed measurement (0.0) was indistinguishable from a real contraction -> phantom peaks, wrong FOV/RR | `put(value, time, valid)`; invalid samples go to the raw trace only, never to the filters/peaks.  The `.csv` stays numeric (`0.0` = failed) |
| `myEHM_FIT_M_01.cpp FF48()` | `try_lock()` skipped wells under contention; `nState` counted only a prefix -> `myGetANA()` could wait **forever** (hang inside the timer) | each thread owns a fixed well stride (every well exactly once), `nState` counts all finished wells, `myGetANA()` waits at most 5 s |
| `MainFrm.cpp myANA_48/myGetRaw()` | `pFrame` could be NULL | NULL-checked |
| `MainFrm.cpp Save()` | `m_image.Release()` while grabbing -> later `m_image.GetBuffer()` = NULL | saves from a local `CPylonImage` |
| `MainFrm.cpp` dtor | `roiPixList`, `roiPixOffsetX/Y` leaked | released |
| `MainFrm.cpp StopMeasurement()` | a slow measurement plus the periodic start timer started a second measurement on top of the first | `bMeasuring` guard, timers killed |
| `MainFrm.cpp OnClose()` | timers and the camera were left running during teardown | all timers killed, camera stopped, then base class |
| `48well.cpp` | `catch (std::exception ex) { exit; }` - `exit;` is a discarded function pointer, the handler did nothing | proper handler, `InitCamera()` result checked, clean `return FALSE` |
| `DBG_print.h/.cpp` | `printf(format, ...)` macro broke single-argument calls; one static 2 KB buffer shared by 9 threads | variadic macro, stack buffer |

## P1 - scientific correctness

| Location | Defect | Fix |
|---|---|---|
| `trace.cpp findPeak()` | `noiseCut` used the **variance** here but **sigma** in `put()` | both use sigma |
| `trace.cpp findPeak()` | the first peak stored `RR = 0 s` -> `minRR` was always 0 | RR only from the second peak on |
| `trace.cpp findPeak()` | `peakAbs` stored `runMax + peakHeight` (= 2 x baseline - value) -> the peak markers were plotted above the trace | stores the absolute distance at the peak |
| `trace.cpp findPeak()` | phantom peaks from the zero-initialised slots at start-up | detector needs a full `fastTrace` window, and peak times must increase |
| `trace.cpp findPeak()` | no refractory period: a flat trough produced two peaks 0.34 s apart (found by the new unit test) | no two peaks within half the fast window |
| `trace.h getSNR()` | `log10(fraction / variance)` - dimensionally meaningless | `20*log10(peak amplitude[px] / sigma[px])` |
| `MainFrm.cpp drawPlots()` | RR/FOC/baseline/SNR were only refreshed when a peak occurred | refreshed every screen update |
| `MainFrm.cpp InitROIs()` | two different mm scales (`pixel_per_mm` from `Parameters`, `pix2mm` from `xGrid_mm`) | `pixel_per_mm = pix2mm` |
| `MainFrm.cpp InitCamera()` | `cameraClock` taken from the parameter file *after* the first frame; `InitStream()` (dead) set it to 1 | `TimestampTickFrequency` of the camera, used before the first timestamp |
| `MainFrm.cpp calcDistanceP()` (MED1) | cast away `const` and overwrote the camera buffer to blank the background | removed; the image stays immutable |
| `MainFrm.cpp drawROIs()` | wrote the ROI outlines into the camera buffer | drawn with GDI (`drawRoiOverlay`) |
| `MainFrm.cpp writeStats()` | the number of failed samples was not reported | `<nFail>` per well + units in the comments |

## P2 - performance / robustness

| Location | Defect | Fix |
|---|---|---|
| `myPlot.cpp DrawStats/drawTextAlpha` | every paint created a font, a DC and a DIB and scanned every pixel (about 400x per second) | rendered text bitmaps are cached |
| `MainFrm.cpp drawPlots()` | `Invalidate()+UpdateWindow()` for 48 windows, twice per second, blocking acquisition | `Invalidate()` only (coalesced `WM_PAINT`) |
| `myPlot.cpp ComputeRects()` | new GDI font on every resize | only when the zoomed size changes |
| `myPlot.cpp DrawLegendShadow/DrawLegend` | grey box painted although no legend is used | skipped |
| `myPlot.cpp DrawSerie()` | division by zero for a degenerate axis range | guarded |
| `MainFrm.cpp myCheckFrame()` | `RetrieveResult(5000)` blocked the UI thread | 1000 ms + exception guard + timeout counter |
| `MainFrm.cpp StartCamera/StopCamera` | pylon exceptions could escape into the message loop; `Close()` without `StopGrabbing()` | guarded, correct order |
| `MainFrm.cpp` | `clock()` (CPU time, not wall clock) used for fps/countdown | `myNowSec()` (`steady_clock`) |
| `MainFrm.cpp` | `MaxNumBuffer` = 1 (via `InitStream()`, dead) and coupled to the video ring | at least 10 buffers, video ring independent |
| `MainFrm.cpp myTimePass_us()` | `system_clock` truncated to 28 bit | `steady_clock`, 64 bit |
| `MainFrm.cpp numToRYGYR()` | `(V - Yh)` instead of `(V - G)` -> negative colour components | fixed + clamped |
| `USBstimulationBoard.cpp mystrcmp()` | read past the end of A | bounds-safe |
| `USBstimulationBoard.cpp getDeviceName()` | possible 1-byte overflow | clamped |
| `MainFrm.cpp InitStimulationBoard()` | `%d` for `long long`, `%s` for `CString` | `%lld`, `%ls` |

## P3 - housekeeping

* The whole MySQL layer was removed (`contractionDB.*`, `UseDb`, the DB
  parameters, `InitDb`, `saveTracesDb`) - the external parser reads the `.csv`.
* `48well.vcxproj`: MySQL include/library paths and `mysqlcppconn*.dll` removed,
  7 non-existent headers removed from the project, multi-processor compilation on.
* Dead code removed: `calcDistance()` (1-D centroid, mutating), `InitStream()`,
  `InitDb()`, `RowSumL/R`, `wRowSumL/R`, `roiXpos`.
* `circular_buffer`/`trace` no longer depend on ATL (`std::string`) so they can be
  unit tested without MFC.
* All `MY_NO_pylon` sections were removed - the camera path is unconditional now.
  Post-processing of recorded video (the old purpose of that switch) is to be
  re-implemented as a separate replay source behind the camera interface, see
  `docs/BUILD.md`.  The `//#define USE_MY_MEM_FILE` hook and the empty
  `mySetMEMFile()/mySetMEMData()/mySetMEMUser()` stubs are still there as the
  designated place for that feature.
* `README.md`, `docs/BUILD.md` and `tests/test_core.cpp` added.

## Tests

`tests/test_core.cpp` covers the ring buffer, the statistics and the peak
detector (pure C++17, no MFC, no hardware) and currently reports 37 passing
assertions:

```bat
g++ -std=c++17 -O2 -Wall -Wextra -I..\include test_core.cpp ..\source\trace.cpp ..\source\circular_buffer.cpp -o test_core.exe
test_core.exe
```