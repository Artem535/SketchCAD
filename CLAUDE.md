# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

`AGENTS.md` is the canonical agent entry point (mandatory workflow, stack boundaries, style, product constraints) and applies here in full. Key points: every task goes Antora spec (behavior, constraints, acceptance criteria) → GitHub issue linking the spec → labels for type, `area:*` and `status:ready` → tests with the expected failure observed (RED) → implementation, passing checks and a PR linked to the issue with a closing keyword (`Closes #N`), with evidence recorded in the issue. Never implement undocumented or untracked behavior; never claim Android support from desktop-only tests; do not add payment integrations or change the license without a recorded project decision (`LICENSE` is the PolyForm Internal Use 1.0.0, source-available and not open source).

## Build and test

Dependencies (Ceres, Eigen, GoogleTest) come from the vcpkg manifest (`vcpkg.json`, pinned baseline); Qt 6.5+ (Quick, Test) comes from the system/SDK (set `CMAKE_PREFIX_PATH` if needed). Qt Keychain (Qt 6) provides the platform secret store; CMake finds an installed `Qt6Keychain` package or fetches 0.16.0, with `libsecret-1-dev` needed for the Linux fallback build.

```bash
cmake -S . -B build/desktop -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build build/desktop -j 4
ctest --test-dir build/desktop --output-on-failure
```

- Core only, no Qt: add `-DSKETCHCAD_BUILD_APP=OFF`.
- Single test binary / case: `ctest --test-dir build/desktop -R sketch_test --output-on-failure`, or `./build/desktop/sketch_test --gtest_filter=Suite.Case`. GoogleTest cases are auto-registered via `gtest_discover_tests`; `sketch_controller_test`, `qml_test` and `qml_smoke` are plain CTest entries.
- QML tests and smoke need `QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software` (CTest sets this itself; set it manually when running the binaries directly). `./build/desktop/sketchcad --smoke` is the app smoke mode.
- Docs and license check: `npm ci && npm run check:license && npm run docs` (Antora). Antora reads Git HEAD, so commit docs before building the site.
- CI (`.github/workflows/ci.yml`) runs the desktop build + ctest on Ubuntu 24.04 and the license check + Antora build. `build/` is a local build directory (it also holds scratch files from backlog tooling); `design/` holds the interactive HTML UI mockups (tablet sketch, part, assembly, drawing).

## Architecture

Layering is deliberate and must be preserved:

- `include/sketchcad/` + `src/` → `sketchcad_core` static library. **Must stay free of Qt and OCCT.** Ceres is a private link dependency.
  - `sketch.h`/`sketch.cpp`: the general validated sketch model (issue #4) — `Sketch` with stable `EntityId` (uint64) entities as a `std::variant` of point/line/circle/arc, construction flag, polylines. Creation functions return `std::optional<EntityId>` (reject invalid/non-finite input); mutations are transactional.
  - `document.h`/`document.cpp`: `Document` (issue #5) — the single change boundary for a `Sketch`: atomic commands on a working copy, a commit-step hook for the future solver, linear snapshot Undo/Redo, grouped gestures and dirty state. Contract in `document-commands.adoc`.
  - `sketch_view.h`/`sketch_view.cpp` and `sketch_tool.h`/`sketch_tool.cpp` (issue #9): Qt-free viewport math (`ViewTransform` world mm Y-up ↔ screen px Y-down, `bounds`, `pick`, simple grid/point `snap`, `grid_step_for_scale`) and the `ToolSession` drawing/selection state machine that issues `Document` commands. Contract in `sketch-viewport.adoc`.
  - `constraint.h` + constraints in `Sketch`, `solver.h`/`constraint_solver.cpp` (issue #6): constraints (coincident, horizontal/vertical, parallel/perpendicular, tangent, equal, fix) share the entity ID allocator and block erasing referenced entities; `solve(Sketch&)` builds one Ceres problem of hard residuals, re-checks every residual against `kLengthTolerance`/`kAngleTolerance` and writes back only on `kSolved` (else `kInvalidInput`, `kUnsatisfied`, `kNumericalFailure`); `solver_step()` is the `Document` commit step. Contract in `constraint-solver.adoc`.
  - Driving dimensions (issue #7): `kLength`, `kDistance` (point–point, point–line with stored side), `kAngle` (undirected, radians) and `kRadius` are constraints with a `value`, created with `add_dimension` and changed with `set_dimension` inside a `Document` command; `measure()` in `solver.h` gives current values. `ToolSession` delete removes the constraints of erased geometry in the same command. Contract in `dimensions.adoc`. The issue #1 `Rectangle` prototype was retired here.
  - `diagnostics.h`/`constraint_diagnostics.cpp` (issue #8): `diagnose(const Sketch&)` solves a copy, takes the row-normalized Jacobian of the persistent constraints, and reports DOF, rank, dependent (redundant/conflicting, not minimal) and violated constraint IDs, or `kUnknown` with a reason instead of guessing. Thresholds and normalization are fixed in ADR-0003; `src/solver_problem.h` is the internal Ceres problem shared with `solve`. Contract in `diagnostics.adoc`.
  - Later increments (contracts in the named pages):
    - `kOnCurve` (point on a line, circle or arc) and the U04 snaps. Snap priority is point → intersection → curve → grid; a vertex snapped onto a curve gets `kOnCurve`. Shared intersection math lives in the internal `src/curve_geometry.h`. See `sketch-editing.adoc`.
    - `drag.h`/`drag.cpp`: `drag_points`, a soft LM phase then projection (U03, U03b, #48). See `constrained-drag.adoc`.
    - `dimension_layout.h`/`.cpp`: ESKD layout in screen px (ADR-0004) with manual placement (U09) and `dimension_placement_at`. See `dimension-style.adoc` and `dimension-placement.adoc`.
    - Reference dimensions: `Constraint::reference`, never solver input (U10). See `reference-dimensions.adoc`.
    - `sketch_edit.h`/`.cpp`: nanoCAD-style `trim`/`extend` (U04 part 2).
    - `ToolSession` also hosts the `kDimension`, `kTrim` and `kExtend` tools, live and automatic dimensions (U08), and curve dragging.
    - Project files (F01): `project_io.h` strict reflect-cpp/yyjson codec, `Sketch::snapshot`/`from_snapshot`, `Document::replace`. See `project-format.adoc`.
    - Autosave and crash recovery (F02): `recovery_io.h` envelope codec (strict JSON helpers shared in internal `src/json_strict.h`), `autosave_schedule.h` (5 s debounce / 30 s cap / 30 s retry), `Document::committed()`/`committed_dirty()`. See `autosave-recovery.adoc`.
- `app/` → Qt layer (U01, issue #9). `SketchController` (`sketchcad_controller` library, Q_PROPERTY/Q_INVOKABLE bridge, snake_case slots) wraps `Document` (with the solver as commit step) + `ToolSession` + `ViewTransform`, exposes `add_dimension`/`set_dimension`/`dimensions` (angles in degrees, failure keys in `message`) and, for U02 (issue #10, `constraint-ui.adoc`), `applicable`/`apply`/`remove_constraint`/`constraints`, the cached `diagnosis`/`dof` and conflict/constraint highlight paths and publishes geometry as SVG path strings in viewport pixels; `SketchViewport.qml` renders them with Qt Quick Shapes (`CurveRenderer`, ADR-0002) and maps pointer input; `Main.qml` is the Material tablet shell (tool rail, context bar with applicable constraint actions, DOF chip, zoom); `DimensionEditor.qml` is the keypad editor, `Inspector.qml` the right panel with the constraint list, `Help.qml`/`HelpPopup.qml` the term help (U07) and `Theme.qml` the light/dark tokens; `project_file`/`ProjectSession` (F01) handle local files and the Save/Discard/Cancel flow; `recovery::Store` (`recovery_store.h`: per-session UUID, QLockFile, QSaveFile checkpoints in `AppLocalDataLocation/recovery`) and `RecoveryCoordinator` (QML `recovery`: autosave, candidate list, restore/discard) implement F02 with `RecoveryDialog.qml`; `main.cpp` builds the `sketchcad` executable (`--smoke`, `--screenshot <file>`, `--recovery-root <dir>`).
- `tests/`:
  - GoogleTest for core, one file per module, e.g. `sketch_tool_test`, `drag_test`, `dimension_layout_test`, `sketch_edit_test`.
  - Qt Test for UI: `sketch_controller_test`, and `qml_test`, which drives actual QML controls offscreen and saves `sketch_u*.png` screenshots next to the binary.

The solver runs on every app command and constraints/dimensions are editable in the UI; the planned sequence lives in the backlog/implementation-plan pages. Modeling constraints from `AGENTS.md` that shape the code: millimeters, finite-parameter validation, transactional solve with rollback, explicit per-residual tolerance checks (Ceres convergence ≠ constraints satisfied), and DOF analysis must exclude drag/stabilization residuals.

## Documentation

Canonical docs are Antora AsciiDoc in `docs/modules/ROOT/pages/*.adoc` (nav in `nav.adoc`): product-vision, scope-0.1/1.0, roadmap, backlog-0.1, decision-log, licensing, sketch-model, build, and `handoff.adoc` (current project state for the next agent — read it first; it is in Russian). README is only a short entry point. Style: Google C++ (`.clang-format` is `BasedOnStyle: Google`), snake_case functions and variables, no owning raw pointers.
