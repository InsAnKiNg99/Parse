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
