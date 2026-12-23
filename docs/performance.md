# Linux development baseline

For a reproducible comparison, configure the same features for both presets. Run the following in the project root on Linux with the dependencies listed in the README. Use new staging directories.

```sh
for mode in size release; do
  cmake --preset "$mode"
  cmake --build --preset "$mode" --parallel --target all parse_buffer_bench
  ctest --preset "$mode"
  cmake --install "build/$mode" --prefix "$PWD/build/$mode-stage" --strip
  for i in 1 2 3 4 5; do "./build/$mode/parse_buffer_bench"; done
done
python3 benchmarks/linux_baseline.py build/size-stage build/release-stage
```

Observed on a shared Linux x86-64 development machine with GCC 14.2, SDL3, SDL3_ttf, s7, Tree-sitter C and the signed package helper. Each staged build includes documentation and headers. Sizes are rounded and may change as documentation grows.

| Preset | Stage | Empty GUI RSS | Load 1 MiB | 1,000 distant inserts |
|---|---:|---:|---:|---:|
| size | 2.94 MB | 10.25 MB | 10.36 ms | 38.74 ms |
| release | 4.22 MB | 10.28 MB | 6.06 ms | 15.93 ms |

Stage size sums file sizes and excludes separately installed libraries, fonts and toolchains. The memory figure is the median of five resident-set samples half a second apart in one process under SDL's dummy display and software renderer. The editor opens empty with no user script. This excludes a live GPU driver, loaded extensions and child processes.

Timings are medians of five runs per build. The benchmark inserts a synthetic ASCII document into an empty gap buffer, then performs 1,000 seeded random single-byte insertions. It excludes disk I/O and rendering. Run times varied on the shared host. The 25 MB installation and 40 MB RAM targets need validation on bundled native builds under real desktop workloads.

## Portable Windows measurements

In [CI run 51252350583](https://github.com/InsAnKiNg99/Parse/actions/runs/51252350583), Windows UCRT64 launched the editor with only Windows system directories on PATH. The base folder included 17 DLLs and measured 16,969,457 bytes. The optional package-enabled build included 35 DLLs and measured 32,693,213 bytes. The editor-only variant met the 25 MB target. The full folder exceeded it by about 7.7 MB. That development artifact required MSYS2 for local assembly. Neither number includes external developer tools such as compilers.

## Graphics checks

With Mesa EGL and OpenGL installed on Linux, configure with `cmake --preset debug -DPARSE_OPENGL_TEST=ON` and run `ctest --preset debug -R gui_` after building. Both tests check the selected SDL backend and read pixels from the first frame. The offscreen test forces software Mesa to exercise the OpenGL path. Physical GPU performance, native IME candidate placement and interactive desktop support still need hardware testing.

The later Windows workflow builds reduced libcurl and libarchive DLLs with the source checksums in `tools/windows_runtime.sh`. Curl uses Windows Schannel, and libarchive retains zlib for ZIP files. The workflow runs the signed repository tests with those DLLs and checks the complete assembled folder before uploading the development artifact. The earlier measurements above used the standard MSYS2 libraries.

[CI run 51255160691](https://github.com/InsAnKiNg99/Parse/actions/runs/51255160691) measured 19,227,653 bytes with 21 DLLs after reducing the package libraries, before collecting extra runtime notices. The release workflow checks the extracted payload against 25,000,000 bytes including notices. The ZIP file size excludes the separate runtime source archive. Windows idle measurements report the median of five working-set samples at half-second intervals using SDL's dummy video driver and software renderer. These figures do not predict interactive GPU usage.

## Distribution checks for 0.1.0

Configure the size preset with `-DPARSE_DISTRIBUTION=ON` to reject missing desktop and package test dependencies. The [pre-release verification run](https://github.com/InsAnKiNg99/Parse/actions/runs/51330405108) used a 19,571,074-byte Windows installation and a 2,963,433-byte Linux installation excluding Linux system libraries. Headless software-renderer idle measurements were 14,364,672 bytes of working set on Windows and 15,282,176 bytes of RSS on Linux. These OS metrics differ.

The desktop test observed a first screenshot after 279 ms on Windows and 121 ms on Linux. This timer includes process creation, Scheme initialization, a test document, SDL startup, a framebuffer readback and BMP output. It is not a cold-start benchmark. The 1 MiB synthetic benchmark averaged 0.013 ms per distant insert on Windows and 0.020 ms on Linux. It excludes rendering and input handling. Refer to the workflow linked on each release for measurements of the exact archives.

## Repeated text redraws

Build the optional benchmark with SDL3_ttf enabled. On Linux, run these commands from the repository root.

```sh
cmake --build --preset size --target parse_text_bench
SDL_VIDEODRIVER=dummy build/size/parse_text_bench software
SDL_VIDEODRIVER=offscreen LIBGL_ALWAYS_SOFTWARE=1 EGL_PLATFORM=surfaceless build/size/parse_text_bench opengl
```

Each pair compares the old surface-to-texture loop and the current renderer on the same 26 unchanged lines. The benchmark alternates their order and reports the mean of 50 frames after 10 warm-up frames. Compare the median of the five trials for each path. The test includes presentation and excludes document editing, event processing and syntax analysis. The offscreen command uses Mesa software OpenGL. Run the benchmark with a native display to investigate a specific GPU.
