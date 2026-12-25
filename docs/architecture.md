# Architecture

Parse original code is C17. Core library sources are independent of SDL3, which is used by the desktop frontend and its portable process/filesystem facilities. s7 is optional at build time. Unicode segmentation uses vendored utf8proc. The optional syntax module compiles Tree-sitter with seven grammars. C is vendored and six pinned archives are fetched at configure time. The platform implementation uses POSIX and Win32 APIs. External native C extensions are allowed only through the explicit trusted SDK and dynamically loaded libtcc.

Modules:
- foundation: checked allocation, strings, vectors, map, arena
- platform: atomic-ish file replacement and monotonic clock
- buffer: gap buffer, UTF-8, line offsets, history and generated read-only buffers
- editor: buffer registry, views, split layout, commands and editable prefix key sequences
- `session` serializes file references and pane layouts. It stages file loads and validates the layout before replacing the current views.
- `scheme` owns rooted procedures and catches exceptions before returning to C. The editor dispatches registered file hooks on the main thread.
- `bidi` and `text_render` use FriBidi visual runs and SDL3_ttf shaping for drawing, selection and pointer placement.
- `ibus_x11` optionally delivers direct IBus preedit and commit events through the SDL queue.
- syntax: revision tracking and incremental syntax tree, query captures
- config: transactional TOML settings validation, portable paths and palette overrides
- services: SDL process management and structured directory listing
- native: trusted libtcc ABI, callback ownership
- package: stable-version dependency solver and TOML index planning
- parse-pkg: separate signed archive helper, verified in-memory reads and transactional lockfile
- gui: SDL renderer, event-driven UI and command prompt

The main thread owns mutable editor state. Ordinary external processes are independent child processes; no security sandbox is implied. No project-local or third-party scripts are silently evaluated at startup. Native extensions remain resident for the GUI session. Low-level source and public headers have documented ownership contracts where practical; further ADRs and API documentation are planned.
