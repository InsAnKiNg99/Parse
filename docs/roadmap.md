# Parse release scope

## 0.1.0

The first stable distribution targets everyday UTF-8 editing on Windows x86-64 and Debian 13 x86-64. Its scope includes the core editor, software rendering, scripting, C syntax support, directory commands, configuration and signed package transactions. See [implementation status](status.md) for boundaries and [performance](performance.md) for measurement details. The native extension ABI is experimental. Native compilers and external interpreters remain separate installations.

The release job depends on tests on both platforms, a Linux sanitizer run, the extracted archives, a restricted Windows runtime search path, resource checks, and a Win32 and X11 desktop scenario. The latter uses function keys to split the window, edit, undo, redo, save and quit. The test verifies file bytes after each save. The job checks the version embedded in each binary and publishes archives and checksums for the tested commit only.

## Follow-up work

- Extend text shaping, bidirectional layout, font fallback, accessibility and native IME coverage. Validate physical GPU drivers and desktop latency on additional machines.
- Explore batched editing transactions, a blocked line index, persistent sessions and additional language grammars.
- Extend hooks and minor keymaps. Resolve project-relative diagnostics across different process working directories.
- Provide package cache maintenance, publisher key rotation and a public repository if a publisher is selected.
- Review platform distribution requirements before providing signed installers. Continue regression testing and independent security and dependency reviews.
