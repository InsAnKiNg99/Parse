"""Test Windows runtime dependency resolution on every build host."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from portable_windows import dependencies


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

    def test_invalid_dependency(self):
        with tempfile.TemporaryDirectory() as folder:
            for name, error in [("missing.dll", FileNotFoundError), ("../other.dll", ValueError)]:
                with self.assertRaises(error):
                    dependencies(["parse.exe"], Path(folder), Path(folder), lambda _: [name])


if __name__ == "__main__":
    unittest.main()
