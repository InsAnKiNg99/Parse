# Verifying Parse 0.3.1 Prerelease 1

## Archive signatures

Download the archive, its matching `.sig` file and `parse-release.pem` from the [release](https://github.com/InsAnKiNg99/Parse/releases/tag/v0.3.1-pre.1). Before extracting, check the SHA-256 of the exact public key file against the release job log for the tagged commit. Use a fingerprint obtained through a trusted channel. A key downloaded together with a file cannot establish the publisher’s identity on its own.

Use OpenSSL 3 in a shell or PowerShell. The first command prints the public key fingerprint. Run the verification command for your archive.

```sh
openssl dgst -sha256 parse-release.pem
openssl pkeyutl -verify -pubin -inkey parse-release.pem -rawin -in parse-windows-x86_64-portable.zip -sigfile parse-windows-x86_64-portable.zip.sig
openssl pkeyutl -verify -pubin -inkey parse-release.pem -rawin -in parse-linux-x86_64.tar.gz -sigfile parse-linux-x86_64.tar.gz.sig
```

Stop on any mismatch or nonzero exit code. To verify the complete set, download all three archives, `SHA256SUMS` and `SHA256SUMS.sig`. Verify the manifest signature first, then run `sha256sum -c SHA256SUMS`.

```sh
openssl pkeyutl -verify -pubin -inkey parse-release.pem -rawin -in SHA256SUMS -sigfile SHA256SUMS.sig
```

The workflow generates a fresh signing key on the release runner and removes its private file on exit. Each release has a distinct fingerprint. The key does not carry a Windows Authenticode identity. When the release notes confirm GitHub provenance is available, also check the key and archive against the repository with the GitHub CLI.

```sh
gh attestation verify parse-release.pem --repo InsAnKiNg99/Parse
gh attestation verify parse-windows-x86_64-portable.zip --repo InsAnKiNg99/Parse
```

## Interactive desktop check

Run from the extracted directory containing `bin` and `share` on a physical desktop with Python 3. Use a test phrase with non-ASCII characters. The helper prompts for expected text, opens a temporary file in Parse and removes it after exit. Avoid private content. `PARSE_INPUT_CHECK` prints the SDL driver, renderer and event counts on exit. It does not log the typed string.

```sh
python share/parse/tools/interactive_check.py bin/parse.exe
python3 share/parse/tools/interactive_check.py bin/parse
```

1. Choose the command for your OS. Repeat with `--software` as a baseline. Use the OS graphics tools to confirm Parse uses a physical adapter. Record the adapter and driver version. Renderer names alone cannot distinguish hardware from emulation.
2. With a composition-based IME, start composing, move the candidate selection, then cancel. Check the document remains empty. Compose again, commit the expected text, and confirm exactly one copy appears. Verify the candidate popup follows the caret after zooming and resizing.
3. Press Ctrl+X then Ctrl+S and Ctrl+Q. The helper verifies the saved UTF-8 bytes and requires both preedit and commit events. An IME that commits each key directly cannot exercise the preedit check.
4. Independently check mixed Hebrew, Arabic, Urdu, numbers, `office`, `لَا` and combining marks in split panes. Scroll horizontally, click between graphemes, zoom and resize. Compare the result across renderers and record missing glyphs or misplaced carets with the font and OS version.

For the optional direct IBus path use a running IBus daemon and the X11 backend.

```sh
PARSE_IBUS=1 XMODIFIERS=@im=none SDL_VIDEODRIVER=x11 python3 share/parse/tools/interactive_check.py bin/parse
```

CI exercises SDL software rendering, offscreen Mesa OpenGL, Win32 and X11 windows, synthetic SDL composition and a private IBus service driven by automated keys. Physical GPU use, candidate popup placement and human interaction require separate observation.
