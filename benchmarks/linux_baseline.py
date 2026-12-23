"""Measure an installed Linux build using SDL's software renderer and dummy display."""
import json
import os
from pathlib import Path
import statistics
import subprocess
import sys
import tempfile
import time


def measure(stage):
    binary = stage / "bin" / "parse"
    files = [p for p in stage.rglob("*") if p.is_file()]
    if (binary.parent / "parse.toml").exists():
        raise ValueError("Use a fresh stage without personal settings")
    env = dict(os.environ, SDL_VIDEODRIVER="dummy")
    for key in ("PARSE_FONT", "PARSE_SMOKE_SCREENSHOT"):
        env.pop(key, None)
    with tempfile.TemporaryDirectory() as work:
        with subprocess.Popen([binary, "--software", "--portable"], cwd=work, env=env) as proc:
            samples = []
            try:
                for _ in range(5):
                    time.sleep(0.5)
                    if proc.poll() is not None:
                        raise RuntimeError("Editor closed before sampling")
                    status = Path("/proc", str(proc.pid), "status").read_text()
                    rss = next(x for x in status.splitlines() if x.startswith("VmRSS:"))
                    samples.append(int(rss.split()[1]) * 1024)
            finally:
                proc.terminate()
                try:
                    proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait()
    return {"stage": str(stage), "installed_bytes": sum(p.stat().st_size for p in files),
            "idle_rss_bytes": statistics.median(samples), "samples": samples}


if __name__ == "__main__":
    if sys.platform != "linux" or len(sys.argv) < 2:
        raise SystemExit("On Linux run python3 benchmarks/linux_baseline.py STAGE [STAGE...]")
    for path in sys.argv[1:]:
        report = measure(Path(path).resolve())
        print(json.dumps(report))
        if report["installed_bytes"] > 25_000_000 or report["idle_rss_bytes"] > 40_000_000:
            raise SystemExit("Linux release exceeds the installation or idle memory budget")
