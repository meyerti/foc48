# Build notes

## Toolchain

* Visual Studio 2022, toolset v143, MFC (x64)
* Basler pylon SDK (development package), `PYLON_DEV_DIR` set
* The project uses the C++17 standard library (`<chrono>`, `<memory>`,
  `<unordered_map>`, `<string>`, `<algorithm>`), so **/std:c++17 or later**.

```bat
set PYLON_DEV_DIR=C:\Program Files\Basler\pylon 7\Development
msbuild 48well.sln /p:Configuration=Release /p:Platform=x64
```

The Win32 configurations were never kept up to date (the pylon Win32 libraries
and the x86 `lib\*.lib` files are missing).  Build **x64**.

## Removing the pylon dependency (porting the camera layer)

Everything that touches the camera is in `source/MainFrm.cpp`:

| Function | Uses pylon for |
|---|---|
| `InitTransportLayer`, `InitCamera` | device enumeration, all GenApi node settings |
| `StartCamera`, `StopCamera` | `Open`, `StartGrabbing`, `StopGrabbing`, `Close` |
| `myCheckFrame` | `RetrieveResult` |
| `addFrameBuffer`, `analyzeFrame` | `CGrabResultPtr`, `CPylonImage::AttachGrabResultBuffer` |
| `drawROIs` | `CPylonBitmapImage::CopyImage` |
| `saveAvi` | `CAviWriter` |

To support another camera:

1. Add `include/ICamera.h`:
   ```cpp
   struct Frame {
       const uint8_t* data;  int width; int height; int stride;
       uint64_t timestampNs; uint64_t frameId;
   };
   class ICamera {
   public:
       virtual ~ICamera() {}
       virtual bool Open(const CameraSettings& s) = 0;
       virtual bool Start() = 0;
       virtual void Stop() = 0;
       virtual bool Grab(Frame& f, int timeoutMs) = 0;   // copies or pins the buffer
   };
   ```
2. Implement `PylonCamera` (move the code from `InitCamera` unchanged) and
   `SimCamera` (synthetic Gaussians, for tests and UI work).
3. Replace the `m_image`/`m_ptrGrabResult` members by `Frame` + a `std::vector<uint8_t>`
   owned by the caller.  `analyzeFrame()` only needs `const uint8_t*` and the
   width/height – it is already camera independent.

This also gives you a recorded-frame replay path (write `Frame`s to disk, feed
them back in) so that the analysis can be validated without the hardware.

## Unit tests

`tests/test_core.cpp` covers the ring buffer, the statistics and the peak
detector.  It needs no MFC:

```bat
cd tests
g++ -std=c++17 -O2 -I..\include test_core.cpp ..\source\trace.cpp ..\source\circular_buffer.cpp -o test_core.exe
test_core.exe
```

Build with MSVC instead:

```bat
cl /std:c++17 /EHsc /I..\include test_core.cpp ..\source\trace.cpp ..\source\circular_buffer.cpp
```

## Static x64 bundle (`bin/`)

`build_static.bat` (repository root) builds Release x64 with the v143 toolset,
the static CRT (`/MT`) and static MFC (`UseOfMfc=Static`), then deploys a
self-contained runtime to `bin\`:

* `FOC48.exe` and `my48WellFF_vF.dll`
* pylon 12 runtime DLLs and GenTL producers (`ProducerU3V.cti`, `ProducerGEV.cti`)
* the app-local VC runtime used by the pylon DLLs (`vcruntime140*`, `msvcp140*`, `concrt140`)

`x64\Release` is the intermediate MSBuild output and is git-ignored; `bin\` is
the tracked, shippable bundle (35 files, ~44.5 MB, no PDB).  Use
`run\run_smoke.bat` for a camera-only 10 s smoke test; it writes to
`run\data\` (git-ignored).

### pylon 12 notes

* `CBaslerUsbInstantCamera` → `CBaslerUniversalInstantCamera`; use
  `Basler_UniversalCameraParams` / `Basler_UniversalStreamParams`.
* `TimestampTickFrequency` is read from the GenApi node (`GetNodeMap()`), with a
  plausibility fallback to the parameter file because some pylon 12 builds
  return a meaningless value.
* Link `PylonBase_v12.lib`, `PylonGUI_v12.lib`, `PylonUtility_v12.lib`,
  `GCBase_MD_VC142_v3_5_Basler_pylon_v1.lib`, `GenApi_MD_VC142_v3_5_Basler_pylon_v1.lib`
  (adjust the version suffix for pylon 7).
* `dumpbin /dependents bin\FOC48.exe` must list only the pylon DLLs and Windows
  system DLLs — no `mfc140u.dll`, `vcruntime140.dll` or `msvcp140.dll`.

### Smart App Control

`FOC48.exe` and `my48WellFF_vF.dll` are unsigned.  Windows 11 Smart App Control
blocks them at process creation.  Turn Smart App Control off (administrator) or
sign both files with a trusted code-signing certificate.  The Basler camera
driver still has to be installed on the acquisition PC.



## Session config and startup resolution

`Foc48Config` (include/Foc48Config.h, source/Foc48Config.cpp) stores a flat
JSON session pointer in `%ProgramData%\foc48.json`:

| Field | Meaning |
|---|---|
| `parameterFile` | absolute path of the parameter XML used |
| `exportPath` | save root of the last session (`C:\labhub\FOC48_DATA` default) |
| `experimentName` / `measurementName` | last saved names |
| `lastCsv` | last written CSV |
| `lastSaved` | date + time of the save |
| `cameraSerial` | serial number of the camera used |

The file is written atomically (`.tmp` + `MoveFileEx`).  On start the program
resolves the parameter file in this order:

1. command-line path (`.xml` parameter file or `.json` config; `-c:`/`--config:` also accepted),
2. `%ProgramData%\foc48.json` if its `parameterFile` exists,
3. `C:\labhub\import\myrPlate.xml`.

The default save root is `C:\labhub\FOC48_DATA`.  `run/params_default.xml` is a
default-path parameter set (no `<exportPath>`), used for the config/session
tests.  A JSON config passed explicitly must contain a valid `parameterFile`;
otherwise the program reports an error instead of silently using another file.


## Code signing / Smart App Control

`bin\FOC48.exe` and `bin\my48WellFF_vF.dll` are Authenticode-signed in this
bundle.  `bin\FOC48-code-signing.cer` is a **self-signed test certificate**
(private key not in the repository); install it into Trusted Root and Trusted
Publishers (administrator) to make the signature valid on that PC.

* Self-signed is **not sufficient for Smart App Control** on Windows 11.  SAC
  requires a trusted/reputable signer: a CA-issued code-signing certificate,
  Microsoft Store/MSIX, or SAC turned off.
* A CA-issued certificate whose root is already trusted needs no administrator
  rights on the target PC to run the signed app.  The Basler camera driver still
  has to be installed once (administrator), and the configured save root must be
  writable by the user.
* `sign_bin.ps1` re-signs both binaries with a PFX (`FOC48_SIGN_PFX` +
  `FOC48_SIGN_PASSWORD`) or a certificate in the user store
  (`FOC48_SIGN_SHA1`); it uses the DigiCert RFC3161 timestamp service.  A
  production build must be signed with the CA certificate and timestamped.
* `build_static.bat` calls `sign_bin.ps1` automatically when one of those
  environment variables is set; otherwise it leaves the binaries unsigned.

### The MED2 DLL

`my48WellFF_vF.dll` is the closed-source pole fitter.  The repository contains
only the DLL (exports `mySTEP1_48`, `mySTEP1_48e`, `mySTEP2_48`, `myTest`); there
is **no static library or source**.  `FOC48.exe` loads it with
`LoadLibrary`/`GetProcAddress`, so it cannot be statically linked into the EXE
from the DLL alone.  Options are:

1. keep the signed DLL next to `FOC48.exe` (current, recommended),
2. obtain a static `.lib` / source from the supplier and link it directly,
3. embed the DLL as an `RT_RCDATA` resource and extract/load it at run time
   (single EXE package, but still a separate loaded module and still subject to
   code-integrity/SAC checks; not true static linking),
4. re-implement MED2 (2-D asymmetric Gaussian + Levenberg-Marquardt) in open
   code and link it statically (planned, but needs validation against the DLL).
