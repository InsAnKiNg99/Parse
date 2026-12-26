# Contributing

Contributions are welcome. Before starting a substantial change, open an issue to describe the problem and agree on the intended scope. Keep pull requests focused and explain the user-visible behavior, design trade-offs and platform impact.

## Development environment

Parse is a C17 project built with CMake and Ninja. Follow the platform dependency and build instructions in the [Parse guide](GUIDE.md#build). The `debug`, `release`, `size` and `sanitized` CMake presets are defined in `CMakePresets.json`.

## Code conventions

- Use C17, four-space indentation and `snake_case`.
- Prefix public Parse symbols with `parse_`.
- Make memory ownership and failure behavior explicit.
- Keep platform-independent modules buildable without the GUI where practical.
- Format original C source with the repository's `.clang-format`; do not reformat vendored code.
- Preserve upstream license notices and update `THIRD_PARTY_NOTICES.md` when dependencies change.
- Avoid unrelated refactors in functional changes.

## Before opening a pull request

Run the tests for the configuration you changed:

```sh
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

For changes to core memory, buffer, parsing or platform code, also run the sanitizer preset where supported:

```sh
cmake --preset sanitized
cmake --build --preset sanitized
ctest --preset sanitized
```

Add regression tests for bug fixes, including failure paths and boundary conditions. For UI, rendering, input, filesystem or packaging changes, test the affected behavior on the actual target platform; CI automation is not a substitute for physical GPU, IME or accessibility checks.

Do not claim a platform was tested unless it was run natively. Do not include personal files, generated build output, private keys, tokens or unreviewed binary artifacts.

## Pull request description

Include:

- What changed and why.
- How the change was tested, including OS, compiler and relevant CMake options.
- Any known limitations or follow-up work.
- Screenshots or a short recording for visible UI changes, when useful.

Keep the README, changelog, implementation status and security or dependency documentation consistent with behavior changes.
