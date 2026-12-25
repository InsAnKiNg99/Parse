# Security

Parse is intended for trusted local development. Scheme scripts and native extensions run with your privileges. Child processes are not sandboxed. Only execute code you trust. Native compilation requires explicit confirmation. The optional package helper verifies a signed index and archive hashes. Trust the publisher independently. Installation does not evaluate scripts. See the [package trust model](docs/packages.md).

Report security concerns privately to the repository maintainer through GitHub's private vulnerability reporting if enabled; avoid posting secrets or exploit details in public issues. Keep backups. A file change check is performed before saves and external buffer execution, but there is a race between a check and a later filesystem operation. Verify the [release signatures](docs/verification.md) using an independently checked fingerprint before extraction. The Windows executable has no Authenticode certificate.
