# Extension API

## Scheme

`buffer-text` returns the current document.
`insert-text!` inserts a string.
`set-option!` takes a setting name (symbol or string) and a value.
`define-key!` maps a sequence to a registered command name.
`register-command!` takes name, documentation and one-string-argument procedure.
`execute-command` accepts a command and optional string argument.

The interpreter and registered callbacks live on the main thread; always treat configuration and scripts as trusted code. There is no permission sandbox. Script evaluation can block the UI.

## Selection and syntax APIs

Scheme commands share the active editor's syntax tree with highlighting. Use `(execute-command 'select-definition)` followed by `(selection-text)` to read the enclosing declaration. The commands `next-definition`, `previous-definition`, `next-syntax-error`, `previous-syntax-error`, `syntax-node-at`, `select-syntax-node` and `expand-syntax-selection` also work through `execute-command` in builds with Tree-sitter.

To improve a language, update its `Grammar` entry in `src/syntax.c`. Pair its highlight captures with the structural nodes in `TARGETS`. The shared query includes parser errors and missing tokens automatically. Add fixtures to `tests/test_syntax.c` that check highlighting, navigation and recovery after edits. Verify file detection and Scheme behavior in `tests/test_languages_cli.py`.

| Scheme call | Result or effect |
|---|---|
| `(buffer-path)` | Current path as a string, empty for an unnamed buffer |
| `(buffer-size)` | Byte length of the active document |
| `(line-number)` | One-based line at the cursor |
| `(buffer-modified?)` | True when the buffer has unsaved changes |
| `(replace-bytes! start end text)` | Replace a forward half-open range at grapheme boundaries in one undo step |
| `(point-byte)` | Zero-based UTF-8 byte offset of the cursor |
| `(selection-text)` | Selected string in document order or `#f` |
| `(select-bytes! mark point)` | Set both ends of the selection. Equal values move the caret and clear the selection. |
| `(syntax-node)` | List of node type string, start byte and exclusive end byte, or `#f` when unavailable |

Selections use half-open byte ranges in logical order. You can pass the endpoints in reverse. An invalid offset or a boundary inside a grapheme raises a Scheme error and leaves the selection unchanged. `insert-text!` replaces an active selection in one undoable edit. Syntax reads parse a snapshot on demand, so avoid calling `syntax-node` in tight loops. They share the 8 MiB syntax limit.

```scheme
(register-command! 'select-expression "Select the syntax node at point"
  (lambda (arg)
    (let ((node (syntax-node)))
      (if node (select-bytes! (cadr node) (caddr node))))))
(define-mode-key! 'python "C-c s" 'select-expression)
```

Try `parse --init examples/wrap-selection.scm` from the project directory. Select some text and press F8 to wrap it in parentheses. Use Undo to restore the original selection text.

### Reading ranges

`(line-bounds)` returns a list of start and exclusive end offsets without the newline. `(selection-range)` orders the two offsets and returns `#f` for an empty selection. Read grapheme-aligned UTF-8 bytes with `(buffer-slice start end)`. `(syntax-parent)` returns `(type start end)` for the enclosing node of the selection or the node at point, and `#f` if unavailable.

```scheme
(let ((span (or (selection-range) (line-bounds))))
  (buffer-slice (car span) (cadr span)))
```

## Native C SDK

Preview 3 appends optional callbacks to ABI 1. Check `api->abi_version == PARSE_EXTENSION_ABI && api->struct_size >= sizeof(ParseExtensionApi)` before using this header's tail. `buffer_size` and `point_byte` return byte offsets. `read_bytes` copies a half-open range into caller storage without a NUL terminator. `select_bytes` takes mark then point and `replace_bytes` performs an undoable edit. Use grapheme boundaries. See [the SDK](../include/parse/extension.h) for signatures.


Include `parse/extension.h`, implement `int parse_extension_init(const ParseExtensionApi *api)`, check ABI version and struct size, register commands through the supplied interface. Zero means success. Code executed through libtcc has the same privileges and address-space access as Parse.

This experimental interface targets libtcc 0.9.27's two-argument relocation API. Configure a trusted shared library via PARSE_LIBTCC, its runtime root via PARSE_TCC_ROOT (if required), and SDK include directory via PARSE_SDK (defaults to ./include). Run `M-x compile-trusted-extension yes` only on reviewed code. Runtime ABI compatibility with other versions is not claimed. No hot-unload while callbacks may exist.

## Inspect settings and respond to saves

Set the palette with `(set-option! 'theme 'monokai)` and read the active name with `(get-option 'theme)`. See [all 24 names](../GUIDE.md#choose-a-theme). Set `indent-width` to 1–8 and `auto-indent` to `on` or `off`.

`get-option` returns an integer for `font-size` and strings for `theme`, `line-numbers` and the eight `color-*` options. A color returned as `"default"` inherits the selected theme. Unknown options signal a Scheme error. The command palette also supports `M-x describe-variable color-accent`.

```scheme
(define saved-files '())
(register-command! 'record-save "Remember a successfully written file"
  (lambda (path) (set! saved-files (cons path saved-files))))
(after-save! 'record-save)
(get-option 'font-size)
```

A successful `save-buffer` invokes the selected command synchronously with the saved path. The path may be relative. Failed writes skip the callback. There is one callback per editor. Calling `after-save!` again replaces the selection, and `(after-save! #f)` clears it. Register the command first. This legacy callback runs before the ordered after-save hooks.

Recursive saves from a callback are rejected. If a callback fails, the file has already been saved and Parse displays a separate warning. Any buffer edits made by the callback are new unsaved edits. Hooks are for trusted code and run on the editor thread.

## File hooks

Register a command before adding it to `after-open`, `before-save` or `after-save`. Each command receives the file path. Entries run in registration order and repeat registration is harmless. A failing command stops the chain. Failure before saving blocks the write and preserves any edits in memory. The other hooks run after opening or writing has completed. Restoring a session does not fire open hooks. Avoid changing buffers inside hooks. Nested opens, saves and hook list changes are blocked.

```scheme
(register-command! 'trim-file "Trim whitespace before a save"
  (lambda (path)
    (if (not (selection-text))
        (execute-command 'delete-trailing-whitespace))))
(add-hook! 'before-save 'trim-file)
;; To disable it later, evaluate (remove-hook! 'before-save 'trim-file)
```

## Language modes

The status line shows the active buffer mode. Parse recognizes C (.c and .h), Scheme (.scm and .s7), Python (.py and .pyw), JavaScript (.js, .jsx, .cjs and .mjs), JSON (.json and .jsonc), Go (.go), Rust (.rs), shell (.sh), Markdown (.md), TOML (.toml), Lua (.lua), HTML (.htm and .html) and CSS (.css). Other files start in text mode. Generated buffers use special mode. Detection uses lowercase filename extensions. All panes showing one buffer share its mode.

Use `M-x mode scheme` to override detection or `M-x mode auto` to restore it. A custom mode name can contain up to 64 lowercase ASCII letters, digits and hyphens. Changing mode leaves document contents and the modified flag alone.

```scheme
(define-mode-key! 'scheme "C-c e" 'eval-buffer)
(define-mode-key! 'c "C-c e" 'select-syntax-node)
(get-option 'mode)
```

The active mode takes precedence over global bindings, including prefixes. Other keys fall back to the global map. C, Python, JavaScript, JSON, Go, Rust, TOML, Lua, HTML and CSS use Tree-sitter for syntax and selection. JavaScript and JSON modes do not execute external programs. Scheme, Python, shell and C have explicit run-buffer actions. Other modes support contextual keybindings without an implicit compiler. Mode names alone do not load code or install grammars.

## Document markers in C

The core API in `include/parse/buffer.h` exposes `parse_marker_create(buffer, byte, advance)`. Use a UTF-8 boundary. At a replacement or insertion, a marker inside the changed range stays at the start when `advance` is false and follows the replacement when true. Later markers shift by the change in length. Edits, undo and redo use the same rule. Each marker is caller-owned and must be released with `parse_marker_destroy`. A reload, regenerated buffer or closed document detaches outstanding markers. Their positions then return `SIZE_MAX`. Use the API on the editor thread. This is a core C interface, separate from the runtime extension ABI.

Bind plain function keys using their SDL names, for example `(define-key! "F6" 'save-buffer)`. The OS may reserve some combinations.
