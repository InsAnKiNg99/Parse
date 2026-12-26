# The Parse guide

[Quickstart](README.md#quickstart) · [Build](#build) · [Themes](#choose-a-theme) · [Keyboard](docs/shortcuts.md) · [Extend Parse](#scripting-and-customization)

## Features

- UTF-8 gap buffer, incremental line-offset index, grapheme-aware movement, selection, undo/redo, UTF-8 file I/O with BOM and CRLF handling.
- Literal and PCRE2 regex search, Unicode case matching, capture-based replacement, match counts and search history.
- Multiple buffers, split panes and [saved sessions](#sessions-and-line-editing).
- SDL3 accelerated and software rendering with a reusable glyph atlas, cached text layouts and system font fallback through SDL3_ttf.
- Multi-key shortcuts, command palette, help prompts, and runtime settings.
- Embedded s7 Scheme with evaluation, buffer access, registered commands, keybindings, option inspection and ordered file hooks.
- Tree-sitter highlighting, syntax inspection and structural selection for C, Python, JavaScript, JSON, Go, Rust, TOML, Lua, HTML and CSS.
- Mixed-direction text with FriBidi, grapheme-aware selections and contextual shaping.
- Scheme extensions can inspect syntax and edit selected ranges. Try [wrap-selection.scm](examples/wrap-selection.scm).
- Asynchronous external processes with bounded captured output and cancellation.
- TinyCC, GCC and Clang compile/run and trusted libtcc 0.9.27 in-memory C extension SDK.
- Directory buffers, recursive folder copies, rename, move and explicit nonrecursive deletion.
- Interactive settings, 24 palettes with live preview, eight color overrides, TOML persistence and portable settings.
- [Signed static packages](docs/packages.md) with dependency resolution, install, update, removal, source inspection and offline rollback.

See [supported configurations and limitations](docs/status.md) before deploying Parse. The portable Windows ZIP includes the runtime libraries. Linux uses system libraries.

## [Download the 0.3.1 prerelease for Windows and Linux](https://github.com/InsAnKiNg99/Parse/releases/tag/v0.3.1-pre.1)

- **Windows x86-64** — Extract all of `parse-windows-x86_64-portable.zip` to a writable folder. Open `Parse.cmd`. Keep the DLLs beside the executables. No MSYS2 installation is required. Use `Parse.cmd --software` if the default renderer fails.
- **Linux x86-64** — Install the Debian 13 dependencies below, including `libpcre2-8-0`, `libfribidi0`, `libx11-6` and `libibus-1.0-5`, extract `parse-linux-x86_64.tar.gz` into a new folder and start `./bin/parse --portable`.
- Check the [detached Ed25519 signatures](docs/verification.md) before extracting the archives. Windows binaries have no Authenticode publisher certificate. The separate Windows runtime source archive is for developers.

Press Alt+X and enter `customize`. Use `save-settings` to persist preferences in `bin/parse.toml`. External compilers and script interpreters are separate.

### Linux desktop integration

The Linux archive contains a desktop entry and a 512-pixel icon. Run these commands from the extracted directory for a per-user installation. If you already have another program called `parse` on your PATH, resolve the name conflict first. Keep the extracted files together if you run from the archive instead.

```sh
install -Dm755 bin/parse "$HOME/.local/bin/parse"
install -Dm755 bin/parse-pkg "$HOME/.local/bin/parse-pkg"
install -Dm644 share/applications/io.github.InsAnKiNg99.Parse.desktop "$HOME/.local/share/applications/io.github.InsAnKiNg99.Parse.desktop"
install -Dm644 share/icons/hicolor/512x512/apps/io.github.InsAnKiNg99.Parse.png "$HOME/.local/share/icons/hicolor/512x512/apps/io.github.InsAnKiNg99.Parse.png"
```

Make sure `~/.local/bin` is on your desktop session's PATH. The launcher uses the standard Linux icon theme directories. Windows users can pin `bin/parse.exe` to see the same icon in the taskbar. Use `Parse.cmd` to start with portable settings.

## Development downloads

Open [GitHub Actions](https://github.com/InsAnKiNg99/Parse/actions), select a successful build and download its platform artifact. Use a signed-in GitHub account. The Windows portable artifact wraps the verified ZIP in an Actions download. The Windows UCRT64 development archive and Linux archive use system libraries. They include the editor, package helper, headers, examples, documentation and license notices.

- Windows x86-64 users can extract `parse-windows-ucrt64` and run `./bin/parse.exe --portable` in an MSYS2 UCRT64 shell after installing the runtime packages with `pacman -S --needed mingw-w64-ucrt-x86_64-{sdl3,sdl3-ttf,fribidi,pcre2,libsodium,libarchive,curl}`.
- Debian 13 x86-64 users can unzip the Linux artifact, extract its tar.gz file with `tar xzf parse-linux-x86_64.tar.gz` in a fresh directory and run `./bin/parse --portable`. The Debian dependencies in the build instructions include the required runtime libraries.

## Build

Requires a C17 compiler, CMake 3.20+, Ninja, PCRE2 10.42+ (8-bit library with Unicode support) and SDL3 3.2+ for the GUI. International text rendering uses SDL3_ttf 3.2+ and FriBidi 1.0+. s7, utf8proc, Tree-sitter's C runtime and C grammar, and tomlc17 are vendored with their own licenses.

When Tree-sitter is enabled, the first configure downloads Python, JavaScript, JSON, Go, Rust, TOML, Lua, HTML and CSS grammar sources pinned by version and SHA-256 in [grammars.cmake](cmake/grammars.cmake). The resulting application parses offline. To build offline, point `FETCHCONTENT_SOURCE_DIR_GRAMMAR_PYTHON`, `FETCHCONTENT_SOURCE_DIR_GRAMMAR_JAVASCRIPT`, `FETCHCONTENT_SOURCE_DIR_GRAMMAR_JSON`, `FETCHCONTENT_SOURCE_DIR_GRAMMAR_GO`, `FETCHCONTENT_SOURCE_DIR_GRAMMAR_RUST` and `FETCHCONTENT_SOURCE_DIR_GRAMMAR_TOML` at the corresponding unpacked sources. `-DPARSE_TREE_SITTER=OFF` disables syntax support for a minimal build.

### Linux (Debian 13 or a distribution providing SDL3)

Install your distribution's C compiler, CMake, Ninja and SDL3/SDL3_ttf development packages. For example on Debian 13:

```sh
sudo apt install build-essential cmake ninja-build libsdl3-dev libsdl3-ttf-dev libfribidi-dev pkg-config libx11-dev libibus-1.0-dev fonts-noto-core libpcre2-dev libsodium-dev libarchive-dev libcurl4-openssl-dev python3 openssl
cmake --preset debug -DPARSE_IBUS=ON
cmake --build --preset debug
ctest --preset debug
./build/debug/parse
```

If installed under a custom prefix, configure with `-DCMAKE_PREFIX_PATH=/path/to/prefix`. For an explicitly headless build, use `-DPARSE_GUI=OFF`. When SDL3 is unavailable CMake builds a CLI rather than falsely reporting GUI support.

### Windows (MinGW-w64 UCRT64)

Open the MSYS2 UCRT64 shell and install the dependencies used by [CI](.github/workflows/ci.yml).

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,sdl3,sdl3-ttf,fribidi,pcre2,libsodium,libarchive,curl,python,openssl}
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
./build/debug/parse.exe
```

CI tests software rendering on both platforms, offscreen OpenGL with Mesa on Linux and automatic renderer selection on Windows. Run `parse --smoke-test` to see the selected renderer and frame check. Use `parse --software --smoke-test` to test the software path explicitly. Physical GPU drivers still require testing on real devices.

### Launch

```sh
./build/debug/parse example.c
./build/debug/parse --software example.c
./build/debug/parse --portable
./build/debug/parse --config examples/settings.toml --init examples/init.scm
./build/debug/parse --eval '(+ 20 22)'
./build/debug/parse --diagnostics
```

`--init` explicitly executes trusted Scheme source; do not load untrusted scripts. Set `PARSE_FONT` to an absolute font file path. The SDL debug bitmap fallback is ASCII-oriented and not a replacement for SDL3_ttf.

### Portable settings and colors

Start with `--portable` to read `parse.toml` next to the executable. A missing file leaves defaults intact. In this mode `M-x save-settings` writes that file. The directory must be writable. An explicit path still works. Settings are processed in command-line order. Saving replaces the file with recognized options and discards comments. This mode does not bundle third-party libraries.

Open `M-x customize`. Select a row with Up/Down. Adjust the theme, font size, line numbers, shortcut profile, search options, auto-indent or indent width. Use Left/Right or Enter to change the value. Use `M-x set-variable color-accent #58a6ff` to override a color or `M-x set-variable color-accent default` to inherit it from the theme. Available colors are background, panel, foreground, muted, accent, selection, number and string. For example, append this table to a settings file.

```toml
[colors]
background = "#141821"
foreground = "#eef2fa"
accent = "#58a6ff"
```

### Choose a theme

Run `Alt+X choose-theme`. Use Up/Down to preview a palette on the current file or type part of a name. Tab completes a name. Enter applies the preview and Esc cancels it. In portable mode run `save-settings` to keep the choice for future launches. Existing color overrides take priority over the palette.

![Six themes in the Parse editor](docs/themes.png)

| Dark themes | Light themes |
|---|---|
| `dark` | `light` |
| `monokai` | `paper` |
| `gruber-darker` | `quiet-snow` |
| `gruvbox` | `gruvbox-light` |
| `github-dark` | `github-light` |
| `rose-pine` | `rose-pine-dawn` |
| `catppuccin-mocha` | `catppuccin-latte` |
| `tokyo-night` | `tokyo-day` |
| `solarized-dark` | `solarized-light` |
| `one-dark` | `one-light` |
| `everforest-dark` | `everforest-light` |
| `dracula` | |
| `nord` | |

The familiar names identify Parse adaptations for its eight color roles. Use `theme monokai` to apply a palette directly. A bare `theme` switches to the opposite default. `gruvbox-dark` also selects `gruvbox`. In Scheme use `(set-option! 'theme 'gruber-darker)`, or add the following to `parse.toml`.

```toml
[appearance]
theme = "gruvbox-light"
```

## International text and long lines

Use `Alt+X normalize-nfc` or `normalize-nfd` on selected text to compose or decompose Unicode characters in one undoable edit. Opening and saving a file never triggers normalization. Rendering now reuses clipped layouts, skips offscreen runs and switches to software if the renderer device is lost. High-density displays use pixel coordinates for drawing and window coordinates for mouse and IME events.

The editor previews input method composition at the caret in documents and prompts. Only committed input enters the undo history. Each pane follows the cursor horizontally and clips long lines at grapheme boundaries. The composition preview marks the input method’s selection. Columns count grapheme clusters, so a letter with a combining accent counts as one. Prompt Backspace and search selections respect those boundaries. Mouse clicks use measured text positions.

### International text and rendering

FriBidi resolves direction before clipping lines up to 128 KiB. Longer lines use a bounded window around the viewport with a direction hint from the first 4 KiB. The renderer caches up to 48 recent line layouts with a 256 KiB budget. Parse shapes each run in logical order, keeping Urdu, Arabic, Hebrew, Latin text, emoji and digits together on a single line. Mouse hit testing, syntax colors and selections use these same runs. Arrow keys follow logical text order. Stored bytes stay in their original order. Within a ligature, Parse spaces caret stops by grapheme count. Exact font-specific stops, shaping at clipped edges and complex-script fallback can still vary. See the [desktop test](docs/verification.md#interactive-desktop-check). Install `fonts-noto-core` on Debian for additional coverage, including Urdu punctuation.

On Linux X11, some XIM bridges lose individual characters such as Urdu `پ` and `ک`. The Debian preview includes an optional direct IBus input path. With IBus running, launch `PARSE_IBUS=1 XMODIFIERS=@im=none SDL_VIDEODRIVER=x11 ./bin/parse` to use it. Other platforms use the native SDL input path. To build without direct IBus support, omit `-DPARSE_IBUS=ON`.

For missing characters, set `PARSE_FALLBACK_FONT` to an absolute font file path before startup. Parse tries that font before system alternatives. On Debian, optional packages `fonts-noto-cjk`, `fonts-noto-core` and `fonts-noto-color-emoji` extend coverage. Windows uses installed Segoe fonts and Microsoft YaHei when available. Emoji coverage and joined sequences depend on the installed font.

The renderer keeps up to 128 text layouts with a combined UTF-8 key budget of 32 KiB, plus 16 emoji textures. The software renderer also caches up to 4 MiB of line pixels. SDL3_ttf manages the glyph atlas separately. Font size changes and renderer resets rebuild cached resources. No font files are bundled.

See [performance measurements](docs/performance.md) for the `size` and `release` presets.

## Keyboard controls

Press **F12** to switch between Classic (default) and desktop shortcuts. Press **F1** to see the current bindings. In portable mode, use **Alt+X**, type `save-settings` and press Enter to keep your keymap and font size. Use **Esc** to close help.

| Action | Classic keys | Desktop keys |
|---|---|---|
| Show commands | Alt+X or Ctrl+Shift+P | Alt+X or Ctrl+Shift+P |
| Zoom in, out, reset | Ctrl+Plus, Ctrl+Minus, Ctrl+0 | Same |
| New, open | Ctrl+Shift+N, Ctrl+O | Ctrl+N, Ctrl+O |
| Save, Save As | Ctrl+X then Ctrl+S, Ctrl+Shift+S | Ctrl+S, Ctrl+Shift+S |
| Select all | Ctrl+X then H | Ctrl+A |
| Cut, copy, paste | Ctrl+W, Alt+W, Ctrl+Y | Ctrl+X, Ctrl+C, Ctrl+V |
| Undo, redo | Ctrl+Z, Ctrl+Shift+Z | Ctrl+Z, Ctrl+Y |
| Find, replace | Ctrl+S, Alt+% | Ctrl+F, Ctrl+H |
| Toggle regex, toggle ignore case | Alt+R, Alt+C | Same |
| Replace all | Ctrl+Shift+H | Same |
| Find next, previous | F3, Shift+F3 | Same |
| Go to line | Alt+G then G | Ctrl+G |
| Switch buffers | Ctrl+Tab, Ctrl+Shift+Tab | Same |
| Close saved buffer | Ctrl+X then K | Ctrl+W |
| Quit | Ctrl+Q | Same |

**Ctrl+mouse wheel** also zooms. Hold Shift while navigating to extend a selection, drag to select, double-click a word or triple-click a line.

Open **Alt+X** and use the arrows or Page Up and Page Down to browse, Tab to complete and Enter to run. Try `list-commands`, `goto-line 42`, `replace-all` or `set-variable font-size 18`. See the [full shortcut and M-x guide](docs/shortcuts.md) for editing, split panes, file management, tools and extensions.

### Find and replace

Press **Ctrl+Shift+H** to replace across the document. The prompt shows the current mode. Press **Alt+R** to enable regular expressions and **Alt+C** to ignore case. Enter `(item)-(\d+)`, press Enter, type `$2:$1` and press Enter again. This turns `ITEM-42` into `42:ITEM`. **Ctrl+Z** undoes all replacements together.

Try `M-x count-matches` before a large edit. Up and Down recall recent searches. Both switches start off and apply across buffers. Use `M-x customize` and `M-x save-settings` to persist them. The [search guide](docs/shortcuts.md#search-and-replacement) covers named captures, deletion, configuration and limits.

## Saving and recovering edits

Drop a file onto the window or use Ctrl+O. In the file prompt, Tab completes a path, Enter opens it and Ctrl+Enter creates a new file at an unused path. You can also run `create-file`. Ctrl+Shift+T reopens the last closed file and restores the cursor in this session. Paste adapts clipboard line breaks to the file's LF or CRLF convention.

A save checks whether the on-disk contents changed since the last load or save. If another tool changed or removed the file, your edits remain in memory. Use `M-x save-as PATH` with an unused filename to keep both versions. Save As refuses to overwrite another file. To refresh a clean document from disk, run `M-x revert-buffer`. Reloading clears its undo history and resets all its panes. Closing or reloading a dirty document is blocked until you save or undo its edits.

The check detects ordinary external changes. It cannot exclude a writer racing the final replacement. Keep backups of important files. Settings have a separate save command that replaces the specified TOML file.

## Sessions and line editing

Save your files, then use `M-x save-session` and enter a path such as `work.session`. Start Parse later with `parse --session work.session` or use `M-x restore-session`. Parse records absolute paths, modes, pane splits, active pane, cursor and selection positions and scroll offsets. Existing buffers stay open. An already open file keeps its current mode. A failed restore leaves the pane layout intact.

Session files contain private paths. Only open sessions you trust. Both operations require clean buffers. Sessions hold up to 256 file references in 1 MiB. They omit file contents, undo history, unnamed and generated buffers. Panes showing those buffers reopen on the first saved file.

Select part of a document to process every touched line, or clear the selection for the whole file. Try `M-x sort-lines` (UTF-8 byte order), `reverse-lines`, `delete-duplicate-lines` (keep the first occurrence) or `delete-trailing-whitespace` (spaces and tabs). Each change is one undo step. Operations are limited to 262,144 lines and 8 MiB of input.

## Scripting and customization

Use `M-x mode` to inspect the active buffer, `M-x mode c` to override it, and `M-x mode auto` to restore filename detection. See [language modes and local keymaps](docs/extensions.md#language-modes).

```scheme
(set-option! 'line-numbers 'relative)
(set-option! 'font-size 18)
(set-option! 'theme 'dark)
(register-command! 'greet "Insert greeting"
  (lambda (arg) (insert-text! (string-append "Hello " arg "!"))))
(define-key! "F9" 'greet)
```

Use `M-x eval-buffer`, `M-x customize`, `M-x set-variable theme light`, and `M-x save-settings /path/settings.toml`. CLI `--config` loads settings without executing code. Read [extension API notes](docs/extensions.md).

## Development tools

### Navigating source code

- **F7** and **Shift+F7** move between definitions and wrap within the active file. Try functions in C or Python, methods in Go, Rust implementations, HTML elements, CSS rules, TOML tables or JSON keys. **Ctrl+Shift+M** selects the smallest matching definition around the cursor.
- **F4** and **Shift+F4** visit Tree-sitter errors and missing tokens, including in unsaved edits. Use `next-error` and `previous-error` for diagnostics from a compiler. A clean syntax tree does not guarantee a successful build.
- **Ctrl+]** jumps to the matching bracket. **Ctrl+Shift+]** selects the pair and its contents. Place the cursor on a bracket or just after one. In plain text, matching uses a bounded scan that can include punctuation in strings.
- Press Enter inside an empty bracket pair to put the body on its own indented line. Undo restores the pair in one step. Tab advances to the next indentation stop.

### Running C

Install a C toolchain separately. Save a trusted `.c` file and press Alt+X, type `run buffer` and press Enter. Parse looks for `tcc`, `cc`, `gcc` and `clang` in order. TinyCC can run the file directly. Other compilers build a temporary executable first. The results appear in `*compilation*`. The program runs from Parse's working directory with standard input closed.

If no compiler starts, check `where.exe gcc` in PowerShell or `command -v cc` in a Linux terminal. You can also start Parse with an explicit compiler. Use the installed executable path without flags. For example, from the extracted Windows folder with MSYS2 UCRT64 GCC installed, run these PowerShell commands.

```powershell
$env:PARSE_CC = 'C:\msys64\ucrt64\bin\gcc.exe'
$env:Path = (Split-Path $env:PARSE_CC) + ';' + $env:Path
.\Parse.cmd
```

On Linux with GCC installed, run `PARSE_CC=/usr/bin/gcc ./bin/parse --portable`. Use `PARSE_TCC` for TinyCC. If both settings exist, `compile-buffer` uses `PARSE_CC` and `run-buffer` uses `PARSE_TCC`. A broken explicit setting stops the job. Remove or correct the setting and restart Parse. For projects that need extra flags or libraries, use `compile-project`.

### Build and script commands

- `M-x compile-buffer OUTPUT-PATH`: build saved C source to a new file. Relative paths start beside the source. Windows adds `.exe` to a name without an extension. Parse refuses to overwrite existing files.
- `M-x run-buffer`: run a saved C file with an installed compiler, a Scheme buffer with s7, or a saved script via its interpreter, including Lua (`lua`) and JavaScript (`node`).
- `M-x run-command gcc -Wall example.c -o example`: launch explicit argv, no shell expansion.
- `M-x cancel-process` terminates the current subprocess.
- `M-x next-error` (M-g n) and `M-x previous-error` (M-g p) jump to source locations in the latest process output. Navigation wraps, skips unavailable files and keeps open buffers intact. The parser accepts plain GCC, Clang and MSVC locations and treats reported columns as one-based grapheme positions. Tabs or byte-based compiler columns can cause offsets. Relative paths resolve from the editor's working directory.
- `M-x syntax-node-at` shows the node at point. Run `M-x select-syntax-node` and repeat `M-x expand-syntax-selection` to select successively larger expressions. Use these commands in C, Python, JavaScript, JSON, Go, Rust, TOML, Lua, HTML or CSS mode.
- `M-x compile-trusted-extension yes`: requires an explicitly supplied compatible shared libtcc. Native code executes unrestricted in the editor process; see docs/extensions.md.

To test the trusted libtcc extension SDK, build TinyCC 0.9.27 with a shared libtcc, then configure CMake with `-DPARSE_TEST_LIBTCC=/path/libtcc.so -DPARSE_TEST_TCC_ROOT=/path/lib/tcc`.
Use `PARSE_LIBTCC`, `PARSE_TCC_ROOT` and `PARSE_SDK` at runtime. The example extension lives in examples/native_extension.c.

## Directory and package buffers

`M-x open-directory PATH` lists files; Enter opens the selected entry. Backspace goes to the parent and F5 refreshes the listing while keeping the selection by filename. Navigation reuses one directory buffer.

- `directory-refresh` and `directory-parent` navigate the latest listing.
- `directory-create PATH`
- `directory-new-file PATH`
- `directory-copy SOURCE|DESTINATION` copies a file or directory tree to a new destination.
- `directory-move SOURCE|DESTINATION` and `directory-rename SOURCE|DESTINATION` require a new destination on the same filesystem.
- `directory-delete-confirmed yes|PATH` (permanent and nonrecursive; no trash integration yet).

Folder copies inspect up to 10,000 entries, 64 levels and 4 MiB of path data before writing. Symbolic links, Windows reparse points and special files are unsupported. Copying is synchronous. An I/O error may leave a partial destination. Inspect it before retrying. Copying does not preserve all filesystem metadata. Deletion never recursively removes a tree.

Package planning is read-only:

```sh
./build/debug/parse --package-plan examples/index.toml example-theme
```

Or use `M-x package-plan examples/index.toml|example-theme`. For installation, see the [signed package guide](docs/packages.md). The optional helper requires libcurl 7.85+, libsodium and libarchive. The transaction test uses Python 3 and OpenSSL 3. No packages run automatically. Inspect each dependency in order using `M-x package-show NAME` and use `M-x package-activate yes` only for source you trust.

## License

Original Parse code: MIT. Vendored dependencies retain their original licenses; see THIRD_PARTY_NOTICES.md.

## Assemble a Windows copy from the development archive

Extract the Windows development artifact. Open an MSYS2 UCRT64 shell in the extracted folder and run the commands below. The helper uses the DLLs installed on your machine and creates a new directory. Leave out `--with-packages` for an editor-only copy.

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-{binutils,python,sdl3,sdl3-ttf,fribidi,pcre2,libsodium,libarchive,curl}
python share/parse/tools/portable_windows.py . ../ParsePortable --runtime "$(cygpath -w /ucrt64/bin)" --with-packages
```

Copy the resulting directory to a writable location and launch `Parse.cmd`. The builder follows DLL imports, records hashes in `runtime.json` and runs a software-renderer smoke test with only Windows system directories on PATH. The editor and helper use the DLLs beside them. External compilers, Python and shell interpreters for user scripts remain separate. This is a local assembly tool for personal use. The UCRT64 development artifact excludes the MSYS2 runtime dependencies. Review the applicable notices and source requirements before redistributing a copy containing those DLLs.
