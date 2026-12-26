# Changelog

## 0.3.1-pre.1

- Improve the ten bundled grammars with more precise highlighting, definition selection, navigation and syntax error jumps. Recognize Python stubs. Share editor syntax trees with Scheme commands.
- Discover installed C compilers, report startup failures with actionable paths, run saved files with GCC or Clang when TinyCC is unavailable and protect existing build outputs.
- Match brackets, indent empty pairs, move and duplicate selected blocks, and align tabs with the configured indentation width.
- Cache recent line layouts, accelerate long-line cursor movement and improve scrolling and mixed-direction text clipping.
- Use the white P and green diamond icon on Windows, Linux and the project page.

## 0.3.0-preview.6 (incomplete)

- Preview 22 new themes alongside the original dark and light defaults. Filter `choose-theme`, press Enter to keep a palette, then `save-settings` to save it. Custom color overrides survive palette changes.
- Edit text inside prompts with cursor movement, selections and clipboard shortcuts. Move vertically across short lines without losing the preferred column. Jump directly to a line and column.
- Add configurable indentation, plain line breaks, opening a line above or below, joining lines, literal tabs, grapheme transposition and word counts. Pasting adopts the destination line endings.
- Drop files onto Parse, create new files without overwriting existing paths and reopen the last closed file with Ctrl+Shift+T. Reuse open files reached through equivalent paths.
- Return to the originating document when leaving settings or the file browser with Esc.
- Use Classic and Desktop profile names. Existing keymap settings and command aliases remain supported.
- Test palette persistence, prompt editing, clipboard operations, file safety, creation and reopening. Refresh the quickstart, keyboard reference, screenshots and manual.

## 0.3.0-preview.5 (incomplete)

- Type multiword M-x commands with Space, such as `find file` and `go to line 2`. Use Shift+Space for a literal separator or Tab to finish a command name.
- Exercise Space input in both the desktop file navigation test and the palette smoke tests. Preserve spaces in file paths, inline arguments and pasted text.

## 0.3.0-preview.4 (incomplete)

- Complete file and folder names with Tab. Browse directories with Enter and recover failed paths without retyping. Keep long path endings visible.
- Resolve M-x names consistently with inline arguments, retain ambiguous input, complete command help and variable names, and keep longer matches reachable after an exact alias.
- Visit F2 buffer rows with Enter, switch by name or number, and close a split with `quit-window`.
- Verify every command name and alias resolves. Exercise palette completion and a nested file edit on native Windows and X11 windows.

## 0.3.0-preview.3 (incomplete)

- Add explicit NFC/NFD normalization, more script and font coverage and UTF-8-safe incremental syntax edits.
- Reuse clipped text layouts, skip offscreen runs, map high-density input and recover from renderer loss in software.
- Add Lua, HTML and CSS grammars, comment handling and Lua and JavaScript script runners.
- Add Scheme range and syntax queries and optional ABI 1 native buffer operations.
- Correct the Windows quickstart and include multilingual examples and an 18-second demo.

## 0.3.0-preview.2 (incomplete)

- Preserve mixed-direction context on horizontally scrolled lines up to 128 KiB. Subdivide shaped clusters by grapheme count for caret placement.
- Add Go, Rust and TOML grammars, syntax queries, automatic modes and structural selections.
- Store named sessions with file positions, selections, scroll offsets and pane layouts. Restore saved layouts from the command palette or `--session`.
- Add undoable sorting, reversal, duplicate removal and trailing whitespace cleanup.
- Add ordered file hooks, range replacement and buffer inspection in Scheme. Recover from failed nested callbacks.
- Add opt-in direct IBus input on X11, desktop diagnostics and tests for multilingual saves.
- Sign all three distribution archives and the SHA-256 manifest with a release-specific Ed25519 key.

## 0.3.0-preview.1 (incomplete)

This experimental build follows the original v0.3.0 release. The original tag and downloads remain available.

- Resolve mixed writing directions with FriBidi. Use visual runs for drawing, selection, mouse placement and syntax colors.
- Add Linux and Windows fallback font choices and recognize emoji variation sequences.
- Add Python, JavaScript and JSON to Tree-sitter and support structural selection expansion. Rebuild syntax state after switching modes without editing.
- Add Scheme access to the active file, cursor, selection and syntax node. Reject grapheme-splitting selection ranges.
- Test mixed-direction drawing and clicks, incremental parsing, Unicode file paths and extension-driven edits.

## 0.3.0

- Add Unicode-aware case-insensitive search and PCRE2 regular expressions to Find, Replace and Replace All. Use Alt+C and Alt+R independently.
- Recall 16 recent patterns with Up and Down. Count matches, navigate in both directions and expand numbered or named groups.
- Keep search options in Customize, TOML and Scheme. Preserve detailed regex errors in the prompt area.
- Handle empty matches, CRLF and exact replacement inside a grapheme. Refuse replacements beyond the undo budget before changing text.
- Exercise GUI shortcuts and verify capture replacement on Unicode files in both extracted distributions.

## 0.2.0

- Switch between the default Classic bindings and desktop shortcuts with F12. Save the keymap in TOML.
- Zoom with Ctrl+Plus, Ctrl+Minus, Ctrl+0, the numeric keypad or Ctrl+wheel.
- Browse the entire M-x palette with ranked matches, shortcuts, help, prompts and aliases. F1 lists bindings and F2 lists buffers.
- Add word navigation, mouse selection, clipboard editing, line operations, case conversion, comments, repeated search, replacement, go-to-line, Save All and single-pane close.
- Cover the keymaps, GUI event handling, Unicode edits and settings persistence with regression tests.

## 0.1.2

- Count grapheme clusters in the status bar. Keep prompt deletion, search selections, edits in shared views and undo/redo on cluster boundaries.
- Measure click positions and support right-to-left shaping for single-script Arabic and Hebrew lines. Mixed-direction text remains limited.
- Load optional system fallback fonts and support a custom `PARSE_FALLBACK_FONT`. Scale supported emoji to the text row.
- Reuse SDL3_ttf glyphs and text layouts on accelerated and software renderers. Rebuild the cache after font changes or renderer resets.
- Cache line textures on the software renderer with a 4 MiB pixel budget. Add an optional redraw benchmark.
- Test rendered emoji pixels, text cache limits, Unicode click placement and automatic Windows renderer selection.

## 0.1.1

- Use the sky blue P cursor on the Windows executable, both platforms' windows and the Linux desktop launcher. Verify icons on the extracted distributions.
- Prefer exact M-x command names even when six earlier commands match the same letters.
- Reject malformed UTF-8 and embedded NULs in startup input, and reject invalid Scheme command arguments.
- Keep the current document active when directory or customization views run out of memory. Restore settings if the refreshed view cannot be built.
- Guard string appends against invalid storage.

## 0.1.0

- Detect external changes before save and execution. Protect existing Save As destinations, refuse special input files and support reloading clean documents.
- Restore cursor positions across document changes, add C tracking markers and safely close saved documents across shared panes.
- Clip text at grapheme boundaries, highlight IME selections and allow function-key bindings.
- Reuse process output buffers and require an explicit action to activate a reviewed package preview.
- Test the extracted Windows and Linux distributions through visible windows and verify Unicode, undo and redo on disk.

## 0.1.0-alpha.1

- C17 foundation, checked allocation, CMake presets and tests.
- Native SDL3/s7/Tree-sitter editing prototype with split views and command palette.
- TinyCC process execution and trusted libtcc extension adapter.
- TOML settings, directory listing/operations, static package dependency planner.
- Linux and Windows CI, signed package transactions, offline rollback and source preview.
- Portable settings, keyboard customization and eight color overrides.
- Input method previews, horizontal cursor tracking, size preset and staged development builds.
- Scheme option inspection and an after-save callback with recursive-save protection.
- Group adjacent typing into undo steps and shift shared pane cursors on history replay.
- Buffer-local language modes and mode-specific key sequences in Scheme.
- Verify signed transactions over HTTPS and exercise local Windows portable assembly.
- Verify rendered frames, protect existing files on creation and move, and support bounded directory tree copies.
- Preserve Unicode command-line file paths on Windows and test multilingual saves on both systems.
- Build reduced private package libraries for the Windows development artifact and check the complete portable size in CI.
- Navigate compiler output with next-error and previous-error, and reuse the directory listing across refreshes and parent navigation.
- Package a Windows portable ZIP, verify its extracted launcher, settings, multilingual saves and signed HTTPS package transactions, and publish checksums with the Linux and Windows archives.
