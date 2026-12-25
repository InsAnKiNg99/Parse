"""Exercise Parse on a real display with a user-selected input method."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--software", action="store_true")
    args = parser.parse_args()
    binary = args.executable.resolve(strict=True)
    expected = input("Exact non-ASCII text to enter with the IME (one line): ")
    if expected.isascii():
        parser.error("Include at least one non-ASCII character")
    with tempfile.TemporaryDirectory(prefix="Parse input ") as temp:
        doc = Path(temp) / "input.txt"
        doc.write_bytes(b"")
        print("In Parse, compose and cancel once. Then compose the requested text, "
              "choose a candidate, save with Ctrl+X Ctrl+S and exit with Ctrl+Q. "
              "This temporary document will be deleted.", flush=True)
        env = dict(os.environ, PARSE_INPUT_CHECK="1")
        env.pop("PARSE_SMOKE_SCREENSHOT", None)
        command = [binary, *(["--software"] if args.software else []), doc]
        run = subprocess.run(command, cwd=temp, env=env, stdout=subprocess.PIPE, check=True)
        match = re.search(rb"Parse input check driver=(S+) renderer=(S+) preedits=(d+) commits=(d+)",
                          run.stdout)
        if not match:
            raise SystemExit("Missing input diagnostics. Use Parse 0.3.0 Preview 2 or later.")
        print(match[0].decode())
        if doc.read_bytes() != expected.encode("utf-8"):
            raise SystemExit("Saved bytes differ from the requested text")
        if not int(match[4]) or not int(match[3]):
            raise SystemExit("Saved text matched, but SDL composition and commit were not both observed")
        if args.software != (match[2] == b"software"):
            raise SystemExit("Unexpected renderer. Check driver availability.")
        print("Composition, commit and saved UTF-8 verified. Confirm candidate placement, "
              "cancellation and physical adapter usage separately.")


if __name__ == "__main__":
    main()
