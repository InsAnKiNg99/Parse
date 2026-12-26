# Third-party notices

Original Parse source is licensed MIT. This repository includes vendored upstream source:

| Dependency | Revision | License file |
|---|---|---|
| utf8proc | v2.10.0 | vendor/utf8proc/LICENSE.md |
| s7 | 11.4 (Debian snd 25.3-1 source snapshot) | vendor/s7/LICENSE (0BSD SPDX header in s7.c) |
| Tree-sitter | v0.25.6 | vendor/tree-sitter/LICENSE |
| tree-sitter-c | v0.23.4 | vendor/tree-sitter-c/LICENSE |
| tomlc17 | 93f6a3eedeaeba594cd6b8831222e1e036823142 | vendor/tomlc17/LICENSE |

CMake fetches the MIT-licensed tree-sitter-python v0.23.6, tree-sitter-javascript v0.23.1, tree-sitter-json v0.24.8, tree-sitter-go v0.23.4, tree-sitter-rust v0.23.2, tree-sitter-toml v0.7.0, tree-sitter-lua v0.2.0, tree-sitter-html v0.23.2 and tree-sitter-css v0.23.2 generated parsers. The source URLs and SHA-256 hashes are in `cmake/grammars.cmake`. Installed copies of their licenses are under `share/parse/vendor/tree-sitter-*/LICENSE`.

The optional direct X11 input path dynamically links system libibus (LGPL-2.1-or-later), GLib and Xlib on Linux. The Linux archive relies on distribution packages for these libraries.

The SDL3_ttf renderer links FriBidi (LGPL-2.1-or-later) dynamically. Linux uses the distribution library. Windows bundles the replaceable MSYS2 FriBidi DLL, its package notices and corresponding source in the separate runtime source ZIP.

Parse links the 8-bit PCRE2 library for Unicode search and replacement. PCRE2 is distributed under a BSD-style license. Linux uses the system library. The portable Windows build includes the MSYS2 runtime DLL and its package notices.

SDL3 and SDL3_ttf are installed separately by the builder; they retain their respective licenses, along with FreeType, HarfBuzz and any transitives. TinyCC/libtcc is LGPL and is not redistributed here. An explicitly provided replaceable shared libtcc is loaded at runtime. A binary redistributable package must include a full dependency/license audit and applicable accompanying notices/source obligations. No GNU Emacs source code is incorporated.

The optional parse-pkg executable uses libcurl, libsodium and libarchive. The Windows development workflow builds private libcurl 8.24.0 and libarchive 3.8.12 DLLs using the source URLs and SHA-256 checksums in tools/windows_runtime.sh. Their upstream COPYING notices are installed in share/parse/runtime. The assembly tool uses locally installed runtime DLLs for other dependencies. Linux uses system libraries.

The portable Windows ZIP includes dynamically linked UCRT64 libraries. See share/parse/runtime/providers.txt for the DLL-to-package mapping and the accompanying directories for package metadata and available license files. The separate parse-windows-runtime-sources.zip contains the custom curl and libarchive sources and build script, and matching MSYS2 source packages for GLib, gettext and libiconv when used. Replacement libraries must be ABI compatible. Keep the notices and corresponding source materials with redistributed builds. Other MSYS2 packages are indexed at https://packages.msys2.org/.
