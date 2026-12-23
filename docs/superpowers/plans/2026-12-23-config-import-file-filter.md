# Project Configuration and Code File Filtering Implementation Plan

> **For agentic workers:** Use superpowers:executing-plans to implement and verify each task.

**Goal:** Save/import project configuration and keep non-code files out of the file tree and formatting batches.

**Architecture:** Reuse ProjectStore JSON validation and atomic writes. Export settings without execution records; import with a new project ID. Share a C/C++ extension whitelist between file collection and QFileSystemModel.

**Tech Stack:** C++17, Qt 5 Widgets/Core/Test, CMake, Windows x64.

**Spec:** User request: 项目配置要可以保存和导入；只读取代码文件，不能处理 PNG 等非代码文件。

## Constraints and verification

- Existing settings still save automatically; explicit export creates a JSON file containing paths, not copies of source/tool/style files.
- Repeated import creates independent IDs and empty history; malformed imports leave existing projects unchanged.
- Code extensions remain c/cc/cpp/cxx/h/hh/hpp/hxx/inl/ipp, case insensitive. Directories remain navigable.
- Existing exclusions, cancellation, junction protection and formatting checks remain in effect.
- Saving an export into the app's internal project directory must not replace active project history.

## Tasks

- [x] Add failing core/UI regressions for PNG/text/config files in the tree and batch results; verify direct formatter rejection.
- [x] Apply the shared name filter to collection and file tree; run regression tests.
- [x] Add save/import round-trip, invalid input, duplicate import and storage protection tests; observe failures.
- [x] Implement ProjectStore export/import and sidebar buttons, sharing JSON serialization/validation; test UI workflows.
- [x] Document behavior; run all three test suites, review the change, rebuild the Windows package and smoke-test it.

## Verification

Final `scripts/build.ps1`: core, formatter and window suites all passed (3/3). Covered PNG byte preservation, uppercase extensions, recursive folder selection, importing into an empty app, duplicate import, invalid JSON, missing-root recovery, Windows case-insensitive internal-storage protection, and cancelling overwrite when a JSON suffix is supplied automatically. Read-only code review passed after correcting suffix handling. Packaged app started with only Windows directories on PATH, exit code 0; screenshot `test-results/packaged-updated.png` shows only main.cpp although the fixture directory also contains PNG, text and style files.
