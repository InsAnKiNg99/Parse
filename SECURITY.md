# Security

This is an experimental editor and not a security-hardened release. Scheme scripts and native extensions are fully trusted code; child processes are not sandboxed. Only execute code you trust. Native compilation requires explicit confirmation. The optional package helper verifies a signed index and archive hashes. Trust the publisher independently. Installation does not evaluate scripts. See the [package trust model](docs/packages.md).

Report security concerns privately to the repository maintainer through GitHub's private vulnerability reporting if enabled; avoid posting secrets or exploit details in public issues. Do not rely on the development build for sensitive editing workflows or untrusted inputs.
