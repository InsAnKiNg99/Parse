# Implementation status — 0.1.0-dev

| Phase | Status |
|---|---|
| 2 Foundation | Core utilities and platform file/timing operations implemented and tested on Linux. Windows code is unverified. |
| 3 Editing engine | UTF-8 gap buffer, flat incremental line index, grapheme navigation, single-edit undo/redo, search, file I/O implemented. Standalone markers, edit grouping and blocked index remain future work. |
| 4 GUI | SDL3 window, split panes, relative/absolute/off line numbers, text/selection, scrolling, status/minibuffer. Dummy/software window lifecycle tested; interactive real display and GPU need validation. |
| 5 Scripting | s7 evaluation, command registration, configuration and key bindings. Keymap prefix matching uses a flat sequence registry rather than trie; full mode hierarchy, hooks and complete inspection remain future development. |
| 6 Development services | C grammar, incremental parser, syntax highlighting and node selection; asynchronous SDL subprocess capture; TinyCC and dynamic libtcc 0.9.27 trusted extensions. No multi-language grammar package system or diagnostic navigation yet. |
| 7 Dired/customization | Directory entry records, open and explicit nonrecursive operations, settings load/save. No trash integration, recursive operations, persistent sessions or full customization UI. |
| 8 Packages | Local static index and stable-version bounded dependency resolver. Remote download, signed repository metadata, archive verification/extraction, installation, update, removal and rollback are not yet implemented. No direct Emacs package compatibility. |
| 9 Optimization/distribution | Build presets, smoke tests, documentation, CI workflow. Release budgets and native Windows behavior remain unverified. No production installers. |

## Deliberate limitations

There is no claim of full bidirectional visual layout, font fallback, ligature cursor mapping, IME composition preview, horizontal scrolling, graphical accessibility or terminal emulation yet. SDL3_ttf handles glyph shaping but the editor's visual cursor mapping must be improved for complex writing systems. Committed text input, UTF-8 validation and grapheme navigation are supported. The fallback debug font is not suitable for general international editing.

The line index provides logarithmic lookup but uses a contiguous array and can require shifting many entries. Syntax parsing uses bounded snapshots and prefix/suffix edit derivation; it runs synchronously and is capped at 8 MiB. Syntax highlighting is a small C query set. Undo history stores individual replacements, not grouped multi-operation transactions. Large-file, multi-cursor, persistent-undo and arbitrary buffer-specific mode support are pending. External process output is bounded to 1 MiB. Native extension unloading is only performed on app exit.

Filesystem copy/move/new-file reject an already observed destination; they are not race-free no-clobber transactions. Destructive directory operation is explicit permanent nonrecursive deletion only. File save uses same-directory temporary replacement where possible. No malicious file handling sandbox is implied.

The 25 MB installation, 40 MB idle RAM, 200 ms cold startup and edit-latency budgets are targets, not conformance results. Benchmark a production build on native target systems before declaring Phase 9 complete.
