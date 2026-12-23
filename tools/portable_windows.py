"""Assemble a private portable copy from an installed Parse and an MSYS2 UCRT64 prefix."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


def imports(binary, objdump):
    text = subprocess.check_output([objdump, "-p", binary], encoding="utf-8", errors="replace",
                                   env=dict(os.environ, LC_ALL="C"))
    return re.findall(r"^\s*DLL Name:\s*([^\r\n]+)", text, flags=re.MULTILINE)


def dependencies(roots, runtime, system, read_imports, private=None):
    pending = list(roots)
    found = {}
    while pending:
        for entry in read_imports(pending.pop()):
            name = entry.strip().lower()
            if not re.fullmatch(r"[a-z0-9_+.\-]+\.dll", name):
                raise ValueError(f"Invalid DLL name {name!r}")
            if name in found or name.startswith(("api-ms-", "ext-ms-")):
                continue
            source = runtime / name
            if private and (private / name).is_file():
                source = private / name
            if source.is_file():
                found[name] = source
                pending.append(source)
            elif not (system / name).is_file():
                raise FileNotFoundError(f"Missing DLL {name} under {runtime} and {system}")
    return found


def assemble(stage, output, runtime, include_packages):
    if os.name != "nt":
        raise SystemExit("Run the builder with the Windows UCRT64 Python interpreter")
    if output.exists() or stage == output or stage in output.parents:
        raise SystemExit("Choose a new destination outside the installed directory")
    windows = Path(os.environ["SystemRoot"])
    system = windows / "System32"
    objdump = runtime / "objdump.exe"
    names = ["parse.exe"]
    if include_packages:
        names.append("parse-pkg.exe")
    closure = dependencies([stage / "bin" / n for n in names], runtime, system,
                           lambda binary: imports(binary, objdump), stage / "bin")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        bundle = Path(tmp) / "Parse"
        binary = bundle / "bin"
        binary.mkdir(parents=True)
        for directory in ("share", "include"):
            shutil.copytree(stage / directory, bundle / directory)
        for name in names:
            shutil.copy2(stage / "bin" / name, binary / name)
        hashes = {}
        for name, source in sorted(closure.items()):
            shutil.copy2(source, binary / name)
            hashes[name] = hashlib.sha256((binary / name).read_bytes()).hexdigest()
        if include_packages and not (stage / "share/parse/runtime/curl.txt").is_file():
            cert = runtime.parent / "etc" / "ssl" / "certs" / "ca-bundle.crt"
            if cert.is_file():
                shutil.copy2(cert, binary / "curl-ca-bundle.crt")
        (bundle / "runtime.json").write_text(json.dumps(hashes, indent=2), encoding="utf-8")
        launcher = '@echo off\r\nsetlocal DisableDelayedExpansion\r\n'
        launcher += 'if not defined PARSE_SDK set "PARSE_SDK=%~dp0include"\r\n'
        if (binary / "curl-ca-bundle.crt").exists():
            launcher += 'set "PARSE_REPO_CA=%~dp0bin\\curl-ca-bundle.crt"\r\n'
        launcher += '"%~dp0bin\\parse.exe" --portable %*\r\n'
        (bundle / "Parse.cmd").write_bytes(launcher.encode("ascii"))
        env = dict(os.environ, PATH=os.pathsep.join([str(system), str(windows)]),
                   SDL_VIDEODRIVER="dummy")
        env.pop("PARSE_FONT", None)
        env.pop("PARSE_SMOKE_SCREENSHOT", None)
        for name in names:
            args = ["--portable", "--software", "--smoke-test"] if name == "parse.exe" else ["--help"]
            subprocess.run([binary / name, *args], cwd=tmp, env=env, check=True, timeout=45)
        size = sum(p.stat().st_size for p in bundle.rglob("*") if p.is_file())
        bundle.rename(output)
        print(f"Portable {output.name} verified with system PATH, {len(closure)} DLLs, {size} bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--runtime", type=Path, required=True, help="UCRT64 bin folder")
    parser.add_argument("--with-packages", action="store_true")
    args = parser.parse_args()
    assemble(args.stage.resolve(), args.output.resolve(), args.runtime.resolve(), args.with_packages)
