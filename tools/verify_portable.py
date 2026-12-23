"""Package a staged portable editor and exercise the exact ZIP on Windows."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile


def inventory(folder):
    files = {}
    for path in sorted(folder.rglob("*")):
        if path.is_symlink():
            raise ValueError(f"Unexpected symlink {path}")
        if path.is_file():
            files[path.relative_to(folder).as_posix()] = hashlib.sha256(path.read_bytes()).hexdigest()
    return files


def validate(folder):
    files = inventory(folder)
    required = {"bin/parse.exe", "bin/parse-pkg.exe", "Parse.cmd", "runtime.json",
                "share/parse/LICENSE", "share/parse/runtime/providers.txt",
                "share/parse/runtime/curl.txt", "share/parse/runtime/libarchive.txt",
                "include/parse/extension.h"}
    if required - files.keys():
        raise ValueError(f"Missing files {required - files.keys()}")
    manifest = json.loads((folder / "runtime.json").read_text(encoding="utf-8"))
    dlls = {name: digest for name, digest in files.items() if name.lower().endswith(".dll")}
    if not dlls or dlls != {"bin/" + name: digest for name, digest in manifest.items()}:
        raise ValueError("Wrong DLL inventory or checksum")
    return files


def package(folder, destination):
    files = validate(folder)
    size = sum((folder / name).stat().st_size for name in files)
    if size > 25_000_000:
        raise ValueError(f"Portable installation exceeds 25 MB at {size} bytes")
    with zipfile.ZipFile(destination, "x", zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for name in files:
            archive.write(folder / name, "Parse/" + name)
    print(f"Full portable including notices: {size} bytes, {len(files)} files, "
          f"ZIP {destination.stat().st_size} bytes", flush=True)
    return files


def verify(folder, destination):
    files = package(folder, destination)
    windows = Path(os.environ["SystemRoot"])
    system_path = os.pathsep.join(map(str, [windows / "System32", windows]))
    env = {k: v for k, v in os.environ.items() if not k.startswith("PARSE_")}
    env.update(PATH=system_path, SDL_VIDEODRIVER="dummy", PARSE_EXPECT_RENDERER="software")
    with tempfile.TemporaryDirectory(prefix="Parse clean install ") as temp:
        with zipfile.ZipFile(destination) as archive:
            archive.extractall(temp)
        root = Path(temp) / "Parse"
        if validate(root) != files:
            raise ValueError("ZIP contents differ from build")
        launcher = [env["COMSPEC"], "/d", "/c", "Parse.cmd"]
        subprocess.run([*launcher, "--software", "--smoke-test"], cwd=root, env=env,
                       check=True, timeout=45)
        output = subprocess.check_output([*launcher, "--diagnostics"], cwd=root, env=env,
                                         timeout=20).decode("utf-8")
        settings = [line.split(": ", 1)[1] for line in output.splitlines()
                    if line.startswith("Portable settings: ")]
        if len(settings) != 1 or Path(settings[0]) != root / "bin" / "parse.toml":
            raise ValueError(output)
        tests = Path(__file__).resolve().parents[1] / "tests"
        subprocess.run([sys.executable, tests / "test_unicode_cli.py", root / "bin/parse.exe"],
                       cwd=temp, env=env, check=True, timeout=90)
        subprocess.run([sys.executable, tests / "test_languages_cli.py", root / "bin/parse.exe"],
                       cwd=temp, env=env, check=True, timeout=90)
        subprocess.run([sys.executable, tests / "test_store.py", root / "bin/parse-pkg.exe",
                        Path(sys.executable).with_name("openssl.exe"), "--https"],
                       cwd=temp, env=dict(os.environ, PARSE_TEST_TOOL_PATH=system_path),
                       check=True, timeout=150)
        print("ZIP verified: launcher, settings, Unicode save and signed HTTPS with system PATH")
    print("Windows ZIP SHA256", hashlib.sha256(destination.read_bytes()).hexdigest())


if __name__ == "__main__":
    verify(Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve())
