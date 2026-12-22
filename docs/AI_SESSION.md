# How to continue this work on another machine (AI session handover)

Paste the block below into a fresh chat **after cloning the repository**.  It
gives a new assistant (or a colleague) the state of the work without replaying
the whole conversation.

---

```
You are continuing work on the FOC48 project (48-well tissue plate analysis,
C++/MFC + Basler pylon, Windows x64).  The repository you have cloned already
contains the results of a full code review and fix round.

BEFORE answering anything, read these files in this order:
  1. docs/CONTEXT.md            <- project map, requirements, state, next steps
  2. docs/CHANGELOG-review.md   <- every defect that was fixed and how
  3. docs/BUILD.md              <- toolchain, pylon/ICamera porting notes
  4. README.md                  <- build + file formats
  5. source/MainFrm.cpp header comment (the data flow of one frame)
  6. include/Parameters.h header comment (parameter reference table)
  7. include/trace.h header comment (signal chain + peak detection)
  8. tests/test_core.cpp        <- what is already verified

Current state:
  - The analysis core (circular_buffer, trace, peak detection) compiles
    warning-free and passes 37/37 unit tests (see docs/CONTEXT.md §3).
  - The MFC/pylon units have NOT been compiled yet (the machine where the
    fixes were made had no Visual Studio / MFC / pylon).  The first task is
    therefore: build 48well.sln x64 Release and fix any compiler complaint.
  - The database layer and the MY_NO_pylon build switch were removed on
    purpose, see the "Requirements that must be preserved" section.

Working agreements (do not break them without asking):
  - 0.0 in the .csv means "failed measurement"; it must stay numeric, must be
    flagged invalid internally, and must never create a peak.
  - The .csv has no header line (time in s, then 48 distances in pixel).
  - Unused parameters stay (they are prepared for later use).
  - pixUse = fraction of the brightest pixels of an ROI half; no background
    subtraction.
  - Post-processing of recorded video must be re-implemented as a proper replay
    source behind a camera interface, not as #ifdef switches.
  - pylon is required to build.

Next steps, in priority order (details in docs/CONTEXT.md §4):
  1. First successful x64 Release build + one measurement on the lab machine.
  2. Golden dataset (recorded AVI + raw frames) for regression checks.
  3. Move the frame grab + analysis off the UI thread.
  4. ICamera / IReplaySource abstraction (replay feature).
  5. Re-implement MED2 (2-D asymmetric Gaussian + Levenberg-Marquardt) in
     open code and compare against my48WellFF_vF.dll on the golden dataset.

When you change code, keep the documentation in sync:
  - docs/CHANGELOG-review.md  (what/why, per file)
  - docs/CONTEXT.md           (state, decisions, next steps)
  - the file header comments  (data flow, units, threading)
```

---

## Notes for the human

* `docs/CONTEXT.md` is the single source of truth; update it whenever a
  decision is made or a milestone is reached, then commit.
* The unit tests need neither MFC nor a camera, so they can run in CI:

  ```bat
  cd tests
  g++ -std=c++17 -O2 -Wall -Wextra -I..\include test_core.cpp ^
      ..\source\trace.cpp ..\source\circular_buffer.cpp -o test_core.exe
  test_core.exe
  ```

* The closed-source `my48WellFF_vF.dll` and `lib/*.lib` are versioned in the
  repository; they are required at build and run time.
