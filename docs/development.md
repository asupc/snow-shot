# Developing Snow Shot

Snow Shot uses C++ / Qt for its desktop interface and Rust for native services.
Start with the platform instructions below, and follow [AGENTS.md](../AGENTS.md)
and the [contribution guidelines](../CONTRIBUTING.md) when preparing a change.

## Get the source

```sh
git clone https://github.com/asupc/snow-shot.git
cd snow-shot
```

The drawing, OCR and updater libraries live in this repository, so no additional
checkout step is required.

## Windows

The toolchain requires Visual Studio 2026 developer tools, MSVC 14.51,
CMake 4.2+, Rust 1.97.1, and the repository-managed Qt / vcpkg dependencies.
Run these commands from the repository root in PowerShell:

```powershell
./scripts/bootstrap.ps1
./scripts/build.ps1 -Preset windows-msvc-debug -Target snow_shot
./scripts/run-snow-shot.ps1
```

For ARM64 prerequisites, native validation, and packaging, follow the
[Windows ARM64 guide](../docs-windows-arm64-build.md).

## macOS

Follow the [macOS build guide](../docs-macos-build.md) to provision Xcode,
Qt 6.12.0, Rust, and the native dependencies. An Apple Silicon development build:

```sh
scripts/bootstrap-macos.sh snow-shot-macos-arm64-debug
scripts/build.sh snow-shot-macos-arm64-debug --target snow_shot
scripts/run-snow-shot.sh snow-shot-macos-arm64-debug --no-build
```

Intel Macs use the corresponding `snow-shot-macos-x64-debug` preset.
Release packaging has additional toolchain and signing requirements; use the
platform guide rather than copying development build output into a release.

## Focused validation

Run only tests covering your change. The full test suite is not part of the
default development workflow. Build a related test target before running it:

```sh
ctest --preset test-windows-msvc-debug -R '<related-test-regex>' --output-on-failure
```

For Rust changes, run `cargo test -p <crate>` inside `snow-crates/`.
Use the platform's **performance** preset for related benchmarks.
See [AGENTS.md](../AGENTS.md) for formatting, linting, translations, and test naming.

## Maintain the drawing libraries

`snow-draw-engine/` contains the Rust workspace and C API, and `snow_draw_qt/`
provides the Qt canvas. Both are part of this repository. The Qt target and the
Snow Shot Rust bundle use the same engine sources.
[snow-draw-gpui](https://github.com/mg-chao/snow-draw-gpui) is maintained separately.

After building the Windows dependencies, check the shared API from the repository root.

```powershell
cargo test --locked --manifest-path snow-draw-engine/Cargo.toml -p snow-draw-engine-c abi::layout_tests
./scripts/build.ps1 -Preset windows-msvc-debug -Target snow-canvas-abi-layout-tests
ctest --preset test-windows-msvc-debug -R '^snow-canvas-abi-layout-tests$' --output-on-failure
```

When the C API changes, update the engine and the Qt canvas in the same commit.

```sh
git add snow-draw-engine snow_draw_qt
git commit -m "build(canvas): update drawing libraries"
```

## Maintain the OCR crate

[`snow-crates/crates/simd-paddle-ocr-rs/`](../snow-crates/crates/simd-paddle-ocr-rs/)
is an in-tree crate that keeps its own
[upstream repository](https://github.com/mg-chao/simd-paddle-ocr-rs), history,
branches, and releases. It is excluded from the Snow Crates Cargo workspace so
it retains its own pinned nightly toolchain and lockfile. Run its Cargo
commands from the crate directory.

Follow the crate's README and AGENTS.md for build and validation commands.
Commit OCR changes together with the rest of the repository:

```sh
git add snow-crates/crates/simd-paddle-ocr-rs
git commit -m "build(ocr): update simd paddle ocr crate"
```

## Maintain the updater

Windows builds of Snow Shot and Snow Shot Mini share the Snow Updater sources
at `snow_shot/rust/snow-shot-updater`. It has its own Cargo workspace and
lockfile. Both builds and the release script read the public verification
keys from `resources/update-trusted-keys.json` inside that directory.
The updater includes its own copy of the `snow-diagnostics` panic hook
so it can build independently. Review changes to the shared hook in
`snow-crates/crates/snow-diagnostics` for any fixes the updater also needs.

Run the focused tests from the updater directory.

```sh
cd snow_shot/rust/snow-shot-updater
cargo test --locked -p snow-shot-updater
cargo test --locked -p snow-shot-updater --features mini --lib
```

Commit the updater changes together with the rest of the repository:

```sh
git add snow_shot/rust/snow-shot-updater
git commit -m "build(updater): update snow updater"
```

## Packaging and releases

- [Release and package-manager maintenance](snow-shot-releases.md)
- [macOS packaging and local signing](../docs-macos-build.md#app-bundles-and-packaging)
- [Windows ARM64 release validation](../docs-windows-arm64-build.md#installation-updates-and-release-gates)
- [Microsoft Store packaging](snow-shot-msix.md)

## README assets

The [README asset notes](images/readme/README.md) document the original feature
illustrations and the design references used for the project homepage.
