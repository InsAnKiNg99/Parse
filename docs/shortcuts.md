# Keyboard and M-x guide

**F12** switches between Classic and desktop shortcuts. **F1** lists active shortcuts. **F2** lists buffers. **Esc** cancels a prompt or returns from help. Use **Alt+X** to run a named command. In shortcut names, C means Ctrl, M means Alt and S means Shift. Press the chords in sequence, so `C-x C-s` means Ctrl+X followed by Ctrl+S.

## Everyday tasks

- **Preview a theme** with `choose-theme`, filter by name and use arrows to compare colors. Enter applies the choice. Esc cancels. See the [24 palettes](../GUIDE.md#choose-a-theme).
- **Correct a prompt** with Left, Right, Home and End. Hold Shift to select or Ctrl to move by word. Use Ctrl+A/X/C/V to select all, cut, copy or paste. Delete and Backspace remove one text cluster or selection.
- **Create and reopen files** with Ctrl+Enter in the Ctrl+O prompt and Ctrl+Shift+T in a document. You can drop a file onto a window. The status bar includes LF or CRLF. Pasted line endings follow the current document.
- **Control indentation** with `set-variable indent-width 2` (1–8 spaces) or `set-variable auto-indent off`. Enter inherits indentation by default. Shift+Enter always inserts a plain line break. Ctrl+Enter adds a line below and Ctrl+Shift+Enter adds one above.
- **Navigate** with `goto-line 42:7`. Lines and columns start at one. Vertical moves remember the preferred column across short lines.
- **Zoom** with Ctrl+Plus or Ctrl+=, Ctrl+Minus, Ctrl+0 and Ctrl+wheel. Keypad Plus, Minus and 0 work with Ctrl. Sizes range from 8 to 48 and reset to 16.
- **Keep your settings** in portable mode by running `save-settings`. You can also set `keymap = "desktop"` or `keymap = "classic"` under `[editor]` in parse.toml. Run `desktop-keymap` or `classic-keymap` to select one explicitly.
- **Browse commands** with Up, Down, Page Up or Page Down. Complete a name with Tab and run it with Enter. Exact names win over partial matches. Ctrl+V pastes the first clipboard line into a prompt and Ctrl+U clears the prompt.
- **Navigate and select** with the arrows, Home, End and Page Up or Page Down. Add Ctrl to Left or Right to move by word, or to Home or End for document boundaries. Hold Shift to extend the selection. Drag, Shift+click, double-click or triple-click for mouse selection.
- **Find and replace** with `search`, F3 and Shift+F3. Use Alt+R for regex, Alt+C for ignore case and Ctrl+Shift+H for Replace All.
- **Edit lines** with Alt+Up or Alt+Down to move the current line, Ctrl+Shift+D to duplicate it and Ctrl+Shift+K to delete it. Tab indents selected lines and Shift+Tab removes an indent. Alt+semicolon toggles comments using // for C, Go, Rust, JavaScript and JSON, a semicolon for Scheme, -- for Lua, block delimiters for HTML and CSS and # otherwise.
- **Manage files** with Ctrl+O, Ctrl+Shift+S and Ctrl+F2 for Save All. New documents need a filename before Save All can include them. Save As requires an unused destination. Use `select-buffer 2` to jump to buffer number 2.
- **Split panes** with `split-window-right` or `split-window-below`, press F6 to focus the next pane and use `delete-window` or `delete-other-windows` to change the layout.
- **Inspect commands** with `describe-function zoom-in`, `describe-key C-s` and `describe-variable keymap`. `list-commands` includes registered extensions. Use `set-variable font-size 20` to change a variable.
- **Browse directories** with `open-directory PATH`. In a listing, Enter opens the entry, Backspace goes up and F5 refreshes. Deletion is permanent and requires explicit confirmation.

## File and command completion

**Space joins words in M-x.** Type `find file` to see `find-file`, or `go to line 42` to run `go-to-line 42`. Once a name is complete and no longer hyphenated command starts with it, Space begins the argument. For a short command that also starts a longer name, such as `search` or `save`, press Shift+Space for a literal space or Tab to finish the name before Space. Pasted commands, arguments, search text and paths keep their spaces.

- Open with Ctrl+O, C-x C-f or Alt+X `find-file`. From `main.c`, type `sr` and press Tab to complete `src/`. Type `gui` and Tab again, then Enter to open `gui.c`. You can also type `find-file sr` directly in the palette and press Tab.
- Relative paths start beside the active file, inside the current directory listing, or in the working directory for scratch buffers. Absolute paths and `~/` work too. On Windows you can use backslashes or forward slashes. Enter spaces literally, without quotes.
- Tab completes an exact directory with a trailing separator, a single match, or the common prefix. With multiple matches use Up/Down, Shift+Tab or Page Up/Page Down. Tab accepts the highlighted choice or the first row. Enter opens the explicitly selected entry or the typed path. A directory opens a listing. An unsuccessful open leaves the path editable.
- Type a leading dot to include dotfiles. A folder with more than 4,096 matches requires a narrower prefix. Ctrl+Backspace removes the final component, Ctrl+U clears the input and Esc cancels. Save As, session paths, settings paths, compile output and new file and directory prompts support Tab too.
- Press F2, move to a row and press Enter to visit the buffer. `switch-buffer` still cycles without an argument. `switch-buffer main.c` and `select-buffer 2` jump directly. If two files share a name, use the number or full path.
- M-x ranks exact names before prefixes and fuzzy matches. With inline arguments use a full command or a unique prefix. For example `goto-l 42` jumps to line 42. An unknown or ambiguous inline command stays editable. Tab and arrows also work in `describe-function`, `describe-variable` and the variable name prompt of `set-variable`. Try `set-variable`, Enter, `font-s`, Tab, `18`, Enter.

## Search and replacement

Open Find with Ctrl+S (Classic) or Ctrl+F (desktop). Find starts at the cursor and wraps. F3 repeats forward and Shift+F3 repeats backward. In a pattern prompt, Up and Down browse the last 16 distinct queries in this session. Return on an empty Find prompt repeats the last search.

Both modes start off. Alt+R toggles PCRE2 regex syntax and Alt+C toggles Unicode case-insensitive matching. The switches are independent and stay active across buffers. Explicit commands such as `search-regex` enable the named option and leave the other unchanged. `search-literal` turns off regex. Recall a query with the current switches or change them while the pattern prompt is open.

Run `count-matches` to check the document before editing. `replace` uses the current match or searches from the selection start or cursor. `replace-all` changes non-overlapping matches across the entire document as one undoable edit. Enter the pattern and replacement at separate prompts. An empty replacement deletes matches. Inline commands and Scheme use `pattern|replacement` split at the first vertical bar. Use the prompts for alternation.

| Regex pattern | Replacement | Example |
|---|---|---|
| `(\w+)-(\d+)` | `$2:$1` | `item-42` → `42:item` |
| `(?<name>\w+)` | `[${name}]` | `cat` → `[cat]` |
| `^` | `> ` | Prefix each matched line |
| `\d+` | `$$$0` | `42` → `$42` |

In regex mode, `$0` expands the full match, `$$` inserts a dollar, `\n` inserts a line feed, `\r` inserts a carriage return, `\t` inserts a tab and `\\` inserts a backslash. The forms `\1` and `$1` both insert the first capture. An unmatched optional group expands to empty text. In literal mode replacement text is copied verbatim. Anchors are multiline with CRLF, CR or LF. Use `(?s)` for dot to span newlines. Matching is code-point based, without normalization. Use `\X` for a grapheme. Visual selections cover whole graphemes while replacement changes only matched code points. Byte matching with `\C` is disabled.

Use `customize` and `save-settings` or set TOML booleans `search_regex` and `case_fold_search` under `[editor]`. Scheme accepts `(set-option! 'case-fold-search 'on)` and `(set-option! 'search-regex 'off)`. History stays in memory.

Patterns are limited to 65,536 UTF-8 bytes and PCRE2 compilation limits. Complex searches run synchronously with match, depth, heap and elapsed-time checks. Scans can allocate a document snapshot. Replacement refuses changes if the old and new spans together exceed 16 MiB, including text between matches.

## Default bindings

Mode-specific or custom bindings may override this table. A dash indicates a prefix or an unavailable binding for that keymap. Contextual controls such as Esc and the mouse are described above.

| Key sequence | Classic | Desktop |
|---|---|---|
| `C-x C-f` | `find-file` | — |
| `` C-x ` `` | `next-error` | — |
| `M-g n` | `next-error` | `next-error` |
| `M-g p` | `previous-error` | `previous-error` |
| `C-x C-s` | `save-buffer` | — |
| `C-x b` | `switch-buffer` | — |
| `C-x k` | `kill-buffer` | — |
| `C-x 2` | `split-window-below` | — |
| `C-x 3` | `split-window-right` | — |
| `C-x o` | `other-window` | — |
| `C-x 1` | `delete-other-windows` | — |
| `C-x C-c` | `quit` | — |
| `C-/` | `undo` | `toggle-comment` |
| `M-;` | `toggle-comment` | `toggle-comment` |
| `M-Up` | `move-line-up` | `move-line-up` |
| `M-Down` | `move-line-down` | `move-line-down` |
| `C-z` | `undo` | `undo` |
| `C-S-z` | `redo` | `redo` |
| `C-s` | `search` | `save-buffer` |
| `C-b` | `backward-char` | `backward-char` |
| `C-f` | `forward-char` | `search` |
| `C-p` | `previous-line` | `execute-command` |
| `C-n` | `next-line` | `new-buffer` |
| `C-a` | `beginning-of-line` | `select-all` |
| `C-e` | `end-of-line` | `end-of-line` |
| `C-d` | `delete-char` | `duplicate-line` |
| `C-Space` | `set-mark` | `set-mark` |
| `C-g` | `cancel` | `goto-line` |
| `M-x` | `execute-command` | `execute-command` |
| `C-h f` | `describe-function` | — |
| `C-h v` | `describe-variable` | — |
| `M-:` | `eval-expression` | `eval-expression` |
| `C-x` | — | `cut-region` |
| `C-h` | — | `replace` |
| `C-x C-w` | `save-as` | — |
| `C-x s` | `save-all` | — |
| `C-F2` | `save-all` | `save-all` |
| `C-x C-b` | `list-buffers` | — |
| `C-x h` | `select-all` | — |
| `C-x d` | `open-directory` | — |
| `C-x 0` | `delete-window` | — |
| `C-h b` | `describe-bindings` | — |
| `C-h k` | `describe-key` | — |
| `M-g g` | `goto-line` | `goto-line` |
| `M-g M-g` | `goto-line` | `goto-line` |
| `M-f` | `forward-word` | `forward-word` |
| `M-b` | `backward-word` | `backward-word` |
| `M-d` | `delete-word` | `delete-word` |
| `M-Backspace` | `backward-delete-word` | `backward-delete-word` |
| `M-<` | `beginning-of-buffer` | `beginning-of-buffer` |
| `M->` | `end-of-buffer` | `end-of-buffer` |
| `M-w` | `copy-region` | `copy-region` |
| `C-w` | `cut-region` | `kill-buffer` |
| `C-y` | `paste` | `redo` |
| `C-k` | `kill-line` | `kill-line` |
| `C-r` | `find-previous` | `find-previous` |
| `C-l` | `select-line` | `select-line` |
| `M-%` | `replace` | `replace` |
| `C-=` | `zoom-in` | `zoom-in` |
| `C--` | `zoom-out` | `zoom-out` |
| `C-0` | `zoom-reset` | `zoom-reset` |
| `C-o` | `find-file` | `find-file` |
| `C-S-n` | `new-buffer` | `new-buffer` |
| `C-S-s` | `save-as` | `save-as` |
| `C-q` | `quit` | `quit` |
| `C-c` | `copy-region` | `copy-region` |
| `C-v` | `paste` | `paste` |
| `C-S-x` | `cut-region` | `cut-region` |
| `C-S-c` | `copy-region` | `copy-region` |
| `C-S-v` | `paste` | `paste` |
| `C-Insert` | `copy-region` | `copy-region` |
| `S-Insert` | `paste` | `paste` |
| `S-Delete` | `cut-region` | `cut-region` |
| `C-S-a` | `select-all` | `select-all` |
| `C-S-p` | `execute-command` | `execute-command` |
| `C-S-h` | `replace-all` | `replace-all` |
| `M-c` | `toggle-case-fold` | `toggle-case-fold` |
| `M-r` | `toggle-regex` | `toggle-regex` |
| `C-S-f` | `search` | `search` |
| `C-S-d` | `duplicate-line` | `duplicate-line` |
| `C-S-k` | `delete-line` | `delete-line` |
| `C-S-u` | `upcase-region` | `upcase-region` |
| `C-S-l` | `downcase-region` | `downcase-region` |
| `C-Tab` | `switch-buffer` | `switch-buffer` |
| `C-S-Tab` | `previous-buffer` | `previous-buffer` |
| `C-F4` | `kill-buffer` | `kill-buffer` |
| `C-,` | `customize` | `customize` |
| `C-Left` | `backward-word` | `backward-word` |
| `C-Right` | `forward-word` | `forward-word` |
| `C-Home` | `beginning-of-buffer` | `beginning-of-buffer` |
| `C-End` | `end-of-buffer` | `end-of-buffer` |
| `C-Backspace` | `backward-delete-word` | `backward-delete-word` |
| `C-Delete` | `delete-word` | `delete-word` |
| `PageUp` | `page-up` | `page-up` |
| `PageDown` | `page-down` | `page-down` |
| `F1` | `describe-bindings` | `describe-bindings` |
| `F2` | `list-buffers` | `list-buffers` |
| `F3` | `find-next` | `find-next` |
| `S-F3` | `find-previous` | `find-previous` |
| `C-]` | `goto-matching-bracket` | `goto-matching-bracket` |
| `C-S-]` | `select-bracket-pair` | `select-bracket-pair` |
| `C-S-m` | `select-definition` | `select-definition` |
| `F4` | `next-syntax-error` | `next-syntax-error` |
| `S-F4` | `previous-syntax-error` | `previous-syntax-error` |
| `F7` | `next-definition` | `next-definition` |
| `S-F7` | `previous-definition` | `previous-definition` |
| `F6` | `other-window` | `other-window` |
| `F11` | `toggle-fullscreen` | `toggle-fullscreen` |
| `F12` | `toggle-keymap` | `toggle-keymap` |
| `S-Tab` | `outdent` | `outdent` |
| `Left` | `backward-char` | `backward-char` |
| `Right` | `forward-char` | `forward-char` |
| `Up` | `previous-line` | `previous-line` |
| `Down` | `next-line` | `next-line` |
| `Home` | `beginning-of-line` | `beginning-of-line` |
| `End` | `end-of-line` | `end-of-line` |
| `Backspace` | `backward-delete-char` | `backward-delete-char` |
| `Delete` | `delete-char` | `delete-char` |
| `Return` | `newline` | `newline` |
| `S-Return` | `newline-plain` | `newline-plain` |
| `C-Return` | `open-line-below` | `open-line-below` |
| `C-S-Return` | `open-line-above` | `open-line-above` |
| `C-S-j` | `join-lines` | `join-lines` |
| `M-t` | `transpose-chars` | `transpose-chars` |
| `C-S-t` | `reopen-closed-file` | `reopen-closed-file` |
| `Tab` | `indent` | `indent` |


## M-x reference

These commands are included in the full GUI distribution. Scheme, syntax, package and compiler commands depend on the corresponding build options or external tools. Use only trusted code. Commands can prompt for input, or you can append arguments after a space.

| Command | Action |
|---|---|
| `backward-char` | Previous grapheme |
| `backward-delete-char` | Delete previous grapheme |
| `backward-delete-word` | Delete the previous word |
| `backward-word` | Move to the start of the previous word |
| `beginning-of-buffer` | Move to the start of the document |
| `beginning-of-line` | Move to line start |
| `cancel-process` | Stop running process |
| `cancel` | Clear transient state |
| `choose-theme` | Preview and apply a palette |
| `classic-keymap` | Restore Classic shortcuts |
| `compile-buffer` | Compile current file to a new output path |
| `compile-project` | Run a project build command |
| `compile-trusted-extension` | Compile trusted C in process with explicit yes |
| `copy-region` | Copy selection to clipboard |
| `count-matches` | Count non-overlapping matches in this document |
| `count-words` | Count words, graphemes and bytes in the selection or document |
| `create-file` | Create and open a new file at an unused path |
| `customize` | Edit appearance and line numbers |
| `cut-region` | Copy selection then delete it |
| `delete-char` | Delete next grapheme |
| `delete-duplicate-lines` | Keep the first occurrence of each line |
| `delete-line` | Delete current line |
| `delete-other-windows` | Keep selected pane |
| `delete-trailing-whitespace` | Trim trailing spaces and tabs |
| `delete-window` | Close just the focused pane |
| `delete-word` | Delete the next word |
| `describe-bindings` | Show shortcuts for this keymap |
| `describe-function` | Show command help |
| `describe-key` | Look up a shortcut such as C-x C-f |
| `describe-variable` | Show a setting |
| `desktop-keymap` | Use desktop shortcuts |
| `directory-copy` | Copy to a new destination |
| `directory-create` | Create directory |
| `directory-delete-confirmed` | Permanently remove one entry using yes\|PATH |
| `directory-move` | Move to a new destination |
| `directory-new-file` | Create an empty file |
| `directory-parent` | Visit parent directory |
| `directory-refresh` | Refresh the directory listing |
| `directory-rename` | Rename an entry |
| `downcase-region` | Lowercase selected text |
| `duplicate-line` | Duplicate current line |
| `end-of-buffer` | Move to the end of the document |
| `end-of-line` | Move to line end |
| `eval-buffer` | Evaluate current trusted Scheme buffer |
| `eval-expression` | Evaluate trusted Scheme |
| `execute-command` | Open the M-x palette |
| `expand-syntax-selection` | Select the next enclosing syntax node |
| `find-file` | Open a UTF-8 file or browse a directory |
| `find-next` | Repeat the last search forward |
| `find-previous` | Repeat the last search backward |
| `forward-char` | Next grapheme |
| `forward-word` | Move to the end of the next word |
| `goto-line` | Jump to a line or line:column |
| `goto-matching-bracket` | Jump to a matching bracket |
| `indent` | Indent selected lines or insert the configured number of spaces |
| `insert-tab` | Insert a literal tab |
| `insert-text` | Insert an argument string |
| `join-lines` | Join this line with the next |
| `kill-buffer` | Close a saved document in all its panes |
| `kill-line` | Cut to end of line, or cut the line break |
| `line-numbers` | Cycle or set off/absolute/relative |
| `list-buffers` | List open documents and buffer numbers |
| `list-commands` | List commands including extensions |
| `mark-whole-buffer` | Select the entire document |
| `mode` | Show or set the current buffer mode, or use auto to follow its path |
| `move-line-down` | Move current line down |
| `move-line-up` | Move current line up |
| `new-buffer` | Create an empty buffer |
| `newline-plain` | Insert a line break without indentation |
| `newline` | Insert a line break and inherit indentation when enabled |
| `next-definition` | Go to the next definition or structural entry |
| `next-syntax-error` | Go to the next parser error or missing token |
| `next-error` | Visit next compiler diagnostic |
| `next-line` | Move down |
| `normalize-nfc` | Compose the Unicode selection, retaining selection direction |
| `normalize-nfd` | Decompose the Unicode selection, retaining selection direction |
| `open-directory` | Browse a directory (default is current directory) |
| `open-line-above` | Start a new line above this one |
| `open-line-below` | Start a new line below this one |
| `other-window` | Focus next pane |
| `outdent` | Remove one indent level |
| `package-activate` | Run reviewed Scheme with explicit yes |
| `package-install` | Install a package |
| `package-list` | List installed packages |
| `package-plan` | Preview package dependencies |
| `package-remove` | Remove an installed package |
| `package-rollback` | Restore previous package generation |
| `package-show` | Inspect installed source |
| `package-update` | Update packages |
| `page-down` | Move down one page |
| `page-up` | Move up one page |
| `paste` | Insert clipboard text |
| `previous-buffer` | Switch to previous buffer |
| `previous-definition` | Go to the previous definition or structural entry |
| `previous-syntax-error` | Go to the previous parser error or missing token |
| `previous-error` | Visit previous compiler diagnostic |
| `previous-line` | Move up |
| `quit-window` | Return from a generated buffer or close a split |
| `quit` | Exit when buffers are saved |
| `redo` | Redo last edit |
| `reopen-closed-file` | Reopen the last closed file at the saved position |
| `replace-all` | Replace all matches (find\|replacement) |
| `replace-ignore-case-all` | Ignore case and replace all matches |
| `replace-ignore-case` | Ignore case and replace one match |
| `replace-regex-all` | Enable regex and replace all matches |
| `replace-regex` | Enable regex and replace one match |
| `replace` | Replace one match (find\|replacement) |
| `restore-session` | Reopen a saved file layout |
| `reverse-lines` | Reverse the order of lines |
| `revert-buffer` | Reload a clean buffer from disk |
| `run-buffer` | Run the saved file |
| `run-command` | Start an external program |
| `save-all` | Save changed named files, skipping unnamed buffers |
| `save-as` | Save under a new path |
| `save-buffer` | Save buffer (optional path) |
| `save-session` | Remember clean files, positions and split panes |
| `save-settings` | Save preferences to TOML |
| `search-ignore-case` | Ignore case and search |
| `search-literal` | Disable regex and search |
| `search-regex` | Enable regex and search |
| `search` | Search using current regex and case settings |
| `select-all` | Select the entire document |
| `select-buffer` | Visit buffer by number, unique filename or path |
| `select-line` | Select the current line |
| `select-bracket-pair` | Select a bracket pair with its contents |
| `select-definition` | Select the enclosing definition or structural entry |
| `select-syntax-node` | Select current C, Python, JavaScript, JSON, Go, Rust, TOML, Lua, HTML or CSS syntax node |
| `select-word` | Select the word under the cursor |
| `set-mark` | Begin selection |
| `set-variable` | Set an option with NAME VALUE |
| `sort-lines` | Sort lines by UTF-8 bytes |
| `split-window-below` | Split selected pane top/bottom |
| `split-window-right` | Split selected pane left/right |
| `switch-buffer` | Cycle or switch by number, unique filename or path |
| `syntax-node-at` | Show syntax node at point |
| `theme` | Toggle the default dark/light palette or set a named palette |
| `toggle-case-fold` | Toggle case-insensitive matching |
| `toggle-comment` | Toggle line comments on current or selected lines |
| `toggle-fullscreen` | Toggle fullscreen |
| `toggle-keymap` | Switch between Classic and desktop shortcuts |
| `toggle-regex` | Toggle regular expressions for search and replacement |
| `transpose-chars` | Swap adjacent graphemes |
| `undo` | Undo last edit |
| `upcase-region` | Uppercase selected text |
| `zoom-in` | Increase font size |
| `zoom-out` | Decrease font size |
| `zoom-reset` | Reset font size to 16 |

## M-x aliases

These names invoke the listed Parse commands. In particular, isearch-forward uses a submitted search and yank uses the system clipboard.

| Alias | Parse command |
|---|---|
| `close` | `kill-buffer` |
| `copy` | `copy-region` |
| `cut` | `cut-region` |
| `execute-extended-command` | `execute-command` |
| `find` | `search` |
| `go-to-line` | `goto-line` |
| `help` | `describe-bindings` |
| `isearch-forward` | `search` |
| `keyboard-quit` | `cancel` |
| `kill-region` | `cut-region` |
| `kill-ring-save` | `copy-region` |
| `new-file` | `new-buffer` |
| `next-buffer` | `switch-buffer` |
| `open` | `find-file` |
| `open-file` | `find-file` |
| `replace-string` | `replace-all` |
| `reset-zoom` | `zoom-reset` |
| `save` | `save-buffer` |
| `save-buffers-kill-terminal` | `quit` |
| `save-file` | `save-buffer` |
| `search-backward` | `find-previous` |
| `switch-to-buffer` | `select-buffer` |
| `text-scale-decrease` | `zoom-out` |
| `text-scale-increase` | `zoom-in` |
| `undo-redo` | `redo` |
| `write-file` | `save-as` |
| `yank` | `paste` |
