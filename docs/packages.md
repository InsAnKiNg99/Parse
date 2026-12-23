# Signed package archives

Parse uses a static directory or HTTPS server. No default repository or public signing key ships with Parse. Get the repository address and its Ed25519 public key from a publisher you trust. Verify the key independently before the first install. Use one dedicated writable store per publisher.

## Build and configure

The optional `parse-pkg` program requires development files for libcurl 7.85+, libarchive and libsodium. Build it alongside Parse. The editor starts this helper only when you request a package action. Set these environment variables before starting Parse.

| Variable | Value |
|---|---|
| PARSE_PACKAGE_DIR | Existing private directory for the lockfile and cache. Use an absolute path. |
| PARSE_REPOSITORY | Absolute path to the published directory or an HTTPS base URL without redirects, credentials, queries or fragments. Required for install and update. |
| PARSE_REPO_KEY | Raw 32-byte Ed25519 public key encoded as 64 lowercase hex characters. Required for every operation. |

Example for a trusted local archive in a POSIX shell, with PARSE_REPO_KEY supplied by the user.

```sh
export PARSE_PACKAGE_DIR="$HOME/.local/share/parse/packages"
mkdir -p "$PARSE_PACKAGE_DIR"
export PARSE_REPOSITORY="$HOME/parse-archive"
./build/debug/parse-pkg install example-theme
./build/debug/parse-pkg list
./build/debug/parse-pkg show example-theme
```

| Command in Parse | Helper arguments | Effect |
|---|---|---|
| M-x package-install example-theme | install example-theme | Resolve all requested packages together against the current catalogue. Existing versions may change. |
| M-x package-list | list | Verify installed files and list them in dependency order. |
| M-x package-show example-theme | show example-theme | Inspect the verified main.scm source. |
| M-x package-activate yes | Editor only | Run the current verified source preview once in this session. |
| M-x package-update | update | Refresh the entire set from the signed index. |
| M-x package-remove example-theme | remove example-theme | Remove a directly requested package and unused dependencies. Keep remaining versions pinned. |
| M-x package-rollback | rollback | Swap the current and previous committed sets offline. |

The editor opens results in a `*packages*` buffer. It refuses truncated output above 1 MiB. Use the CLI for larger scripts. Installation never runs scripts. Review each dependency in the order returned by package-list, then the package itself. Run `M-x package-activate yes` in each trusted preview. Activation evaluates exactly the displayed source. A new package operation or one activation attempt invalidates the preview for execution. Use package-show again to retry. The editor blocks eval-buffer on generated output. Removing a package does not revoke commands already loaded in a running session. Scheme runs with your account privileges. There is no auto-loading or package sandbox.

## Publish an archive

Put a single nonempty UTF-8 regular file named `main.scm` in each ZIP at `packages/NAME/MAJOR.MINOR.PATCH.zip`. Package names use lowercase ASCII letters, digits and hyphens. Publish a byte-exact `index.toml` in the repository root. Replace each placeholder with the lowercase SHA-256 digest of the corresponding ZIP.

```toml
sequence = 1

[[packages]]
name = "theme-tools"
version = "1.2.0"
sha256 = "<digest of packages/theme-tools/1.2.0.zip>"

[[packages]]
name = "example-theme"
version = "1.0.0"
sha256 = "<digest of packages/example-theme/1.0.0.zip>"
dependencies = [{name = "theme-tools", minimum = "1.0.0", maximum = "2.0.0"}]
```

The minimum is inclusive and the maximum is exclusive. Increase the positive sequence for every index change. Sign the exact bytes using an Ed25519 key kept outside the public directory. For example, with OpenSSL 3 and a publisher's existing private key, run this in the repository root.

```sh
openssl pkeyutl -sign -rawin -inkey "$PRIVATE_KEY" -in index.toml -out index.toml.sig
```

Publish the raw 64-byte signature alongside the index. Publish ZIPs before the matching index and signature. Keep every previously referenced ZIP immutable. The integration test in `tests/test_store.py` creates a temporary signing key, repository and client store.

## Failure and storage behavior

The helper verifies the index before parsing it and checks the archive digest before reading its single file into memory. Limits are 1 MiB per index, 4 MiB per ZIP, 2 MiB per script, 64 MiB total selected ZIP bytes and 128 selected packages. Failed transactions can leave cached files. An exclusive store lock and a single replacement of `packages.lock.toml` protect the active selection. Each selection pins the signed index by digest and stores exact row numbers and requested roots. A failed update leaves the active selection unchanged.

The highest committed sequence stays in the lockfile across rollback. An older remote index or a different index at that sequence is refused. Deleting or restoring the lockfile resets this protection. Protect the local directory. Removal keeps cached archives for rollback and there is no automatic garbage collection yet. The first install has no previous selection. No public archive, key rotation service or external security audit is included.

## Private HTTPS deployments

By default libcurl verifies the server against its configured trust store. Set `PARSE_REPO_CA` to an absolute path to a trusted PEM CA bundle for an internal server. Certificate and hostname verification remain enabled, and an Ed25519 index signature is still required. The HTTPS test serves temporary packages on loopback, refuses the untrusted certificate and redirects, then repeats the install, corruption, update and rollback checks using the temporary CA.
