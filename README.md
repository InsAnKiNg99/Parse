# Parse

An Emacs inspired text editor with C.

A keyboard-driven native text editor in C17, programmable through s7 Scheme.

**Status: 0.1.0-dev — an experimental development build, not a stable release.** Parse is an independent project inspired by Emacs's programmable editing model. It does not execute Emacs Lisp packages or install MELPA/ELPA packages.

![Parse development build, captured from its SDL software renderer](docs/preview.png)

## What works in the development build

- UTF-8 gap buffer, incremental line-offset index, grapheme-aware movement, selection, undo/redo, UTF-8 file I/O with BOM and CRLF handling.
- Multiple buffers and split panes sharing document text.
- SDL3 frontend with hardware/software renderer selection; SDL3_ttf provides font rendering when installed.
- Emacs-inspired prefix key sequences, command palette, help prompts, and runtime settings.
- Embedded s7 Scheme: evaluation, buffer access, command registration, keybindings and settings.
- C Tree-sitter parser, incremental reparse, syntax colors and syntax node inspection/selection.
- Asynchronous external processes with bounded captured output and cancellation.
- TinyCC compile/run and trusted libtcc 0.9.27 in-memory C extension SDK.
- Directory listing buffers and explicit nonrecursive file operations.
- TOML settings and read-only customization buffer.
- **Package planning** from a local static TOML index with version constraints, dependency ordering, backtracking and cycle detection.

The secure remote package installation/update/removal pipeline, fully developed international text layout, full Vim emulation, production packaging, and Windows runtime verification are unfinished. See [development status](docs/status.md).

## Build

Requires a C17 compiler, CMake 3.20+, Ninja and SDL3 3.2+ for the GUI. SDL3_ttf 3.2+ is strongly recommended for international glyph rendering. s7, utf8proc, Tree-sitter's C runtime and C grammar, and tomlc17 are vendored with their own licenses.

### Linux (Debian 13 or a distribution providing SDL3)

Install your distribution's C compiler, CMake, Ninja and SDL3/SDL3_ttf development packages. For example on Debian 13:

```sh
sudo apt install build-essential cmake ninja-build libsdl3-dev libsdl3-ttf-dev
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
./build/debug/parse
```

If installed under a custom prefix, configure with `-DCMAKE_PREFIX_PATH=/path/to/prefix`. For an explicitly headless build, use `-DPARSE_GUI=OFF`. When SDL3 is unavailable CMake builds a CLI rather than falsely reporting GUI support.

### Windows (proposed MinGW-w64 UCRT64 workflow)

Install MSYS2, then from its UCRT64 shell install GCC, CMake, Ninja, SDL3 and SDL3_ttf (package availability may vary with distribution updates). Build using the same CMake presets and run `build/debug/parse.exe`. The Windows build and runtime still need CI/native-machine validation; this checkpoint was tested on Linux.

### Launch

```sh
./build/debug/parse example.c
./build/debug/parse --software example.c
./build/debug/parse --config examples/settings.toml --init examples/init.scm
./build/debug/parse --eval '(+ 20 22)'
./build/debug/parse --diagnostics
```

`--init` explicitly executes trusted Scheme source; do not load untrusted scripts. Set `PARSE_FONT` to an absolute font file path. The SDL debug bitmap fallback is ASCII-oriented and not a replacement for SDL3_ttf.

## Keyboard controls

| Key | Action |
|---|---|
| M-x (Alt+x) | Command palette, fuzzy command matching |
| C-x C-f | Open existing file |
| C-x C-s | Save buffer (prompts for path if unnamed) |
| C-x b | Cycle buffers |
| C-x 2 / C-x 3 | Split below / right |
| C-x o | Focus next pane |
| C-x 1 | Keep only selected pane |
| C-/ or C-z | Undo |
| C-Shift-z | Redo |
| C-s | Literal search |
| C-b/f/p/n | Back/forward/up/down |
| C-a/e | Start/end of line |
| C-Space | Select mark |
| Ctrl+Shift+C/V | Copy/paste |
| C-h f / C-h v | Describe function / variable |
| M-: (Alt+Shift+;) | Evaluate Scheme |
| C-g | Cancel |
| C-x C-c | Exit (confirm unsaved changes) |

Type `M-x new-buffer` for a new document; `M-x save-as` saves it. In the command palette, append an argument after a space, then Enter (e.g. `set-variable line-numbers relative`).

## Scripting and customization

```scheme
(set-option! 'line-numbers 'relative)
(set-option! 'font-size 18)
(set-option! 'theme 'dark)
(register-command! 'greet "Insert greeting"
  (lambda (arg) (insert-text! (string-append "Hello " arg "!"))))
(define-key! "C-c g" 'greet)
```

Use `M-x eval-buffer`, `M-x customize`, `M-x set-variable theme light`, and `M-x save-settings /path/settings.toml`. CLI `--config` loads settings without executing code. Read [extension API notes](docs/extensions.md).

## Development tools

Install TinyCC separately (its license is LGPL). `PARSE_TCC` can point to your compiler. Set `PARSE_CC` to GCC or Clang for external compilation.

- `M-x compile-buffer OUTPUT-PATH`: build saved C source (does not overwrite an existing output).
- `M-x run-buffer`: run a saved C file using TinyCC, a Scheme buffer with s7, or a supported script via its interpreter.
- `M-x run-command gcc -Wall example.c -o example`: launch explicit argv, no shell expansion.
- `M-x cancel-process`: terminate the current subprocess.
- `M-x syntax-node-at`; `M-x select-syntax-node`: inspect/choose a C syntax node.
- `M-x compile-trusted-extension yes`: requires an explicitly supplied compatible shared libtcc. Native code executes unrestricted in the editor process; see docs/extensions.md.

To test the trusted libtcc extension SDK, build TinyCC 0.9.27 with a shared libtcc, then configure CMake with `-DPARSE_TEST_LIBTCC=/path/libtcc.so -DPARSE_TEST_TCC_ROOT=/path/lib/tcc`.
Use `PARSE_LIBTCC`, `PARSE_TCC_ROOT` and `PARSE_SDK` at runtime. The example extension lives in examples/native_extension.c.

## Directory and package buffers

`M-x open-directory PATH` lists files; Enter opens a selected record in the latest directory buffer. Commands:

- `directory-create PATH`
- `directory-new-file PATH`
- `directory-copy SOURCE|DESTINATION`
- `directory-move SOURCE|DESTINATION`
- `directory-delete-confirmed yes|PATH` (permanent and nonrecursive; no trash integration yet).

Package planning is read-only:

```sh
./build/debug/parse --package-plan examples/index.toml example-theme
```

Or use `M-x package-plan examples/index.toml|example-theme`. No package archive is installed or executed. Remote signature verification, safe extraction, persistent package transactions and update/remove are intentionally disabled until implemented and validated.

## License

Original Parse code: MIT. Vendored dependencies retain their original licenses; see THIRD_PARTY_NOTICES.md.
