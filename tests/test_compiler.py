"""Feed real GCC/Clang output into the editor's diagnostic navigation logic."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile


with tempfile.TemporaryDirectory(prefix="Parse compiler ") as directory:
    compiler, test = sys.argv[1:]
    source = Path(directory) / "broken example.c"
    source.write_bytes(b"int main(void) {\n  return missing_name;\n}\n")
    result = subprocess.run([compiler, "-fsyntax-only", "-fdiagnostics-color=never", source.name],
                            cwd=directory, capture_output=True, env=dict(os.environ, LC_ALL="C"),
                            timeout=30)
    if result.returncode == 0:
        raise RuntimeError("Expected a diagnostic for an undeclared identifier")
    log = Path(directory) / "build.log"
    log.write_bytes(result.stderr)
    print(result.stderr.decode(errors="replace"))
    subprocess.run([test, log.name, source.name], cwd=directory, check=True, timeout=10)
