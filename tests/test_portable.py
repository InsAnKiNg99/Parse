"""Test Windows runtime dependency resolution on every build host."""
import hashlib
import json
from pathlib import Path
import zipfile
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from portable_windows import dependencies
from verify_portable import package, validate


class RuntimeTests(unittest.TestCase):
    def test_cycle_and_system_dll(self):
        with tempfile.TemporaryDirectory() as folder:
            runtime = Path(folder) / "runtime"
            system = Path(folder) / "system"
            runtime.mkdir()
            system.mkdir()
            for file in (runtime / "a.dll", runtime / "b.dll", system / "kernel32.dll"):
                file.touch()
            imports = {"parse.exe": ["A.dll", "KERNEL32.DLL", "api-ms-win-core.dll"],
                       "a.dll": ["b.dll"], "b.dll": ["a.dll"]}
            found = dependencies([Path("parse.exe")], runtime, system, lambda p: imports[p.name])
            self.assertEqual(sorted(found), ["a.dll", "b.dll"])

    def test_staged_dll_precedence(self):
        with tempfile.TemporaryDirectory() as folder:
            runtime = Path(folder) / "runtime"
            private = Path(folder) / "private"
            for directory in (runtime, private):
                directory.mkdir()
                (directory / "curl.dll").touch()
            found = dependencies([Path("app.exe")], runtime, Path(folder),
                                 lambda p: ["curl.dll"] if p.suffix == ".exe" else [], private)
            self.assertEqual(found["curl.dll"], private / "curl.dll")

    def test_release_integrity(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp) / "bundle"
            for name in ("Parse.cmd", "bin/parse.exe", "bin/parse-pkg.exe", "bin/a.dll",
                         "share/parse/LICENSE", "include/parse/extension.h",
                         "share/parse/runtime/curl.txt", "share/parse/runtime/libarchive.txt",
                         "share/parse/runtime/providers.txt"):
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.touch()
            (root / "runtime.json").write_text(json.dumps({"a.dll": hashlib.sha256(b"").hexdigest()}))
            destination = Path(temp) / "test.zip"
            expected = package(root, destination)
            with zipfile.ZipFile(destination) as archive:
                archive.extractall(temp)
            self.assertEqual(validate(Path(temp) / "Parse"), expected)
            with self.assertRaises(FileExistsError):
                package(root, destination)
            extra = root / "bin/extra.dll"
            extra.touch()
            with self.assertRaises(ValueError):
                validate(root)
            extra.unlink()
            (root / "bin/a.dll").write_bytes(b"bad")
            with self.assertRaises(ValueError):
                validate(root)
            (root / "bin/a.dll").write_bytes(b"")
            (root / "bin/parse-pkg.exe").unlink()
            with self.assertRaises(ValueError):
                validate(root)

    def test_invalid_dependency(self):
        with tempfile.TemporaryDirectory() as folder:
            for name, error in [("missing.dll", FileNotFoundError), ("../other.dll", ValueError)]:
                with self.assertRaises(error):
                    dependencies(["parse.exe"], Path(folder), Path(folder), lambda _: [name])


if __name__ == "__main__":
    unittest.main()
