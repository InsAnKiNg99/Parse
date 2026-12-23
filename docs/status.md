# Implementation status — 0.1.0-alpha.1

| Phase | Status |
|---|---|
| 2 Foundation | Core utilities and platform file/timing operations tested by Linux and Windows CI. |
| 3 Editing engine | UTF-8 gap buffer, flat incremental line index, grapheme navigation, grouped typing undo/redo, search, file I/O implemented. Standalone markers, general edit transactions and blocked index remain future work. |
| 4 GUI | SDL3 window, split panes, relative/absolute/off line numbers, text/selection, scrolling, status/minibuffer. SDL software and offscreen OpenGL rendering tested with frame readback, interactive real display and GPU need validation. |
| 5 Scripting | s7 evaluation, command registration, configuration, option inspection, after-save callback, per-buffer modes and mode-specific key bindings. Keymap prefix matching uses a flat sequence registry rather than trie; minor mode layering, additional hooks and complete inspection remain future development. |
| 6 Development services | C grammar, incremental parser, syntax highlighting and node selection; asynchronous SDL subprocess capture; TinyCC and dynamic libtcc 0.9.27 trusted extensions. Compiler diagnostic navigation supports GCC, Clang and MSVC formats. Additional Tree-sitter grammars are pending. |
| 7 Dired/customization | Directory entry records, open, bounded recursive copy, rename, move, creation and nonrecursive deletion, portable settings, keyboard customization and color overrides. No trash integration or persistent sessions. |
| 8 Packages | Signed static index, local and HTTPS transports, bounded dependency resolution, verified ZIPs, source preview, install, update, removal and offline rollback. Tests cover signed local folders and a private loopback HTTPS server. Public distribution, key rotation and cache cleanup remain unverified or pending. No direct Emacs package compatibility. |
| 9 Optimization/distribution | Size and release presets, smoke tests, CI development archives and [Linux baselines](performance.md). Windows CI assembles a portable ZIP and checks the extracted launcher, multilingual saves and signed package transactions under a restricted PATH. Interactive hardware rendering remains unverified. Windows CI checks the full package-enabled folder against the 25 MB target using reduced package dependencies. See [measurements](performance.md). Alpha archives only. No signed production installers. |

## Deliberate limitations

There is no claim of full bidirectional visual layout, font fallback, ligature cursor mapping, graphical accessibility or terminal emulation yet. SDL3_ttf handles glyph shaping but the editor's visual cursor mapping must be improved for complex writing systems. UTF-8 validation, grapheme navigation, input method composition previews and horizontal cursor following are supported. Preedit selection highlighting and full grapheme-aware viewport clipping are pending. The fallback debug font is not suitable for general international editing.

The line index provides logarithmic lookup but uses a contiguous array and can require shifting many entries. Syntax parsing uses bounded snapshots and prefix/suffix edit derivation; it runs synchronously and is capped at 8 MiB. Syntax highlighting is a small C query set. Adjacent typing within 750 ms shares one undo entry, capped at 4 KiB. Arbitrary multi-operation transactions are pending. Large-file, multi-cursor, persistent-undo and arbitrary buffer-specific mode support are pending. External process output is bounded to 1 MiB. Native extension unloading is only performed on app exit.

Copy, move and new-file operations use exclusive destination creation or no-replace renames. Recursive copy assumes a stable source and trusted parent directories. An I/O failure can leave partial output. Destructive directory operation is explicit permanent nonrecursive deletion only. File save uses same-directory temporary replacement where possible. No malicious file handling sandbox is implied.

The 25 MB installation, 40 MB idle RAM, 200 ms cold startup and edit-latency budgets are targets, not conformance results. Benchmark a production build on native target systems before declaring Phase 9 complete.
