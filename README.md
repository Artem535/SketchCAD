# SketchCAD

Tablet-first parametric CAD, using C++20, Qt Quick and Ceres/Eigen. OCCT follows the sketcher milestone. Official builds are free; support is voluntary pay-what-you-want. The software is source-available under PolyForm Internal Use 1.0.0 (see [LICENSE](LICENSE)), not open source; recipients may not distribute copies.

The first prototype is a constrained rectangle with editable dimensions, translation, anchoring and rollback on conflicts. An Android 2D APK build exists (see the Android build page), but tablet touch, safe-area layout and OCCT/modeling on Android are not validated.

See [prototype specification](docs/modules/ROOT/pages/prototype.adoc), [implementation plan](docs/modules/ROOT/pages/implementation-plan.adoc), [component house status](docs/modules/ROOT/pages/house-component-status.adoc) and [build instructions](docs/modules/ROOT/pages/build.adoc). Dependencies use the pinned vcpkg manifest; Qt is supplied by your Qt SDK.
