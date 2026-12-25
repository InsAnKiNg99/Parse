"""Automated X11 input method test. Only run under a private dbus-run-session and Xvfb."""
import os
import re
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from test_desktop import linux_keys, wait_for


def run(*args):
    return subprocess.check_output(args, text=True, timeout=15).strip()


def scenario(binary, root):
    # Start the desktop bridge, then opt out of XIM in the editor process.
    # This ensures a real bus is available without two input contexts competing.
    os.environ.update(LC_ALL="C.UTF-8", XMODIFIERS="@im=ibus")
    subprocess.run(["ibus-daemon", "--daemonize", "--xim", "--panel", "disable",
                    "--config", "disable", "--emoji-extension", "disable",
                    "--cache", "none"], check=True, timeout=15)
    for _ in range(100):
        time.sleep(0.1)
        if "ibus" in run("xprop", "-root", "XIM_SERVERS").lower():
            break
    else:
        raise RuntimeError("IBus did not register the XIM server")
    engine = "m17n:ur:phonetic"
    assert engine in run("ibus", "list-engine")
    frame = root / "ready.bmp"
    path = root / "urdu.txt"
    init = root / "keys.scm"
    path.write_bytes(b"")
    init.write_text("""(define-key! "F7" 'save-buffer) (define-key! "F8" 'quit)""")
    env = dict(os.environ, SDL_VIDEODRIVER="x11", SDL_IM_MODULE="ibus", PARSE_IBUS="1",
               XMODIFIERS="@im=none",
               PARSE_INPUT_CHECK="1", PARSE_SMOKE_SCREENSHOT=str(frame))
    with subprocess.Popen([binary, "--software", "--init", init, path], env=env, cwd=root,
                          stdout=subprocess.PIPE, text=True) as p:
        try:
            wait_for(p, lambda: frame.exists() and frame.stat().st_size > 10000)
            press = linux_keys(p.pid, binary)
            time.sleep(0.4)
            # IBus 1.5.32 can return 1 after selecting an engine with no XKB
            # override. Verify the actual active engine and committed text below.
            subprocess.run(["ibus", "engine", engine], timeout=15)
            time.sleep(0.5)
            assert run("ibus", "engine") == engine
            run("xdotool", "key", "--delay", "125", *"slam")
            time.sleep(0.5)
            press(7)
            time.sleep(0.5)
            assert path.read_bytes() == "سلام".encode(), path.read_bytes()
            run("xdotool", "key", "--delay", "125", *"pakstan")
            time.sleep(0.5)
            press(7)
            time.sleep(0.5)
            urdu = "سلامپاکستان"
            assert path.read_bytes() == urdu.encode(), path.read_bytes()
            print("Urdu IBus m17n input and UTF-8 save passed")
            engine = "m17n:vi:telex"
            subprocess.run(["ibus", "engine", engine], timeout=15)
            time.sleep(0.5)
            assert run("ibus", "engine") == engine
            run("xdotool", "key", "--delay", "150", "a", "s", "space")
            time.sleep(0.5)
            press(7)
            time.sleep(0.5)
            press(8)
            output, _ = p.communicate(timeout=8)
            print(output)
            assert p.returncode == 0
            assert path.read_bytes() == (urdu + "á ").encode(), path.read_bytes()
            assert re.search(r"preedits=[1-9]\d* commits=[1-9]\d*", output), output
            print("Vietnamese Telex IBus m17n composition and commit passed")
        finally:
            if p.poll() is None:
                p.kill()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        scenario(Path(sys.argv[1]).resolve(), Path(temp))
