# Contributing

Use C17, four spaces, snake_case, parse_ public prefix, explicit memory ownership and public API status values. Keep new platform-independent modules headlessly testable. Format original C source with clang-format (do not reformat vendor code). Build and run CTest before submitting changes. Add failure, boundary and regression tests. Preserve distinct dependency licenses. Verify platform support on actual platform runners; never represent a cross compile as a native runtime test.
