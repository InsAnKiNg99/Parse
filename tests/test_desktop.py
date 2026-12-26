"""Drive the real application event loop in an isolated Windows or X11 desktop."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time


def windows_keys(pid, binary):
    import ctypes as c
    from ctypes import wintypes as w

    user = c.WinDLL("user32", use_last_error=True)
    callback = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
    user.EnumWindows.argtypes = (callback, w.LPARAM)
    user.IsWindowVisible.argtypes = (w.HWND,)
    user.GetWindowThreadProcessId.argtypes = (w.HWND, c.POINTER(w.DWORD))
    user.GetWindowTextW.argtypes = (w.HWND, w.LPWSTR, c.c_int)
    user.PostMessageW.argtypes = (w.HWND, w.UINT, w.WPARAM, w.LPARAM)
    windows = []

    @callback
    def visit(handle, unused):
        owner = w.DWORD()
        user.GetWindowThreadProcessId(handle, c.byref(owner))
        title = c.create_unicode_buffer(256)
        if owner.value == pid and user.IsWindowVisible(handle):
            user.GetWindowTextW(handle, title, len(title))
            if title.value == "Parse":
                windows.append(handle)
        return True

    user.EnumWindows(visit, 0)
    if len(windows) != 1:
        raise RuntimeError(f"Expected one visible Parse window for {pid}, found {windows}")

    # Inspect resources in the extracted executable and query its live window.
    shell = c.WinDLL("shell32")
    shell.ExtractIconExW.argtypes = [w.LPCWSTR, c.c_int, c.POINTER(w.HICON),
                                    c.POINTER(w.HICON), w.UINT]
    shell.ExtractIconExW.restype = w.UINT
    large, small = w.HICON(), w.HICON()
    count = shell.ExtractIconExW(str(binary), 0, c.byref(large), c.byref(small), 1)
    user.DestroyIcon.argtypes = [w.HICON]
    try:
        if count not in (1, 2) or not large.value or not small.value:
            raise RuntimeError("Missing Windows executable icons")
    finally:
        for handle in (large, small):
            if handle.value:
                user.DestroyIcon(handle)
    user.SendMessageTimeoutW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM, w.UINT, w.UINT,
                                       c.POINTER(c.c_size_t)]
    for kind in (0, 1):
        result = c.c_size_t()
        if not user.SendMessageTimeoutW(windows[0], 0x007f, kind, 0, 2, 3000, c.byref(result)) or not result.value:
            raise RuntimeError("Missing WM_GETICON response")
    print("Verified Windows executable resources and live window icons")

    def press(number):
        if isinstance(number, str) and number not in ("Tab", "Return"):
            for char in number:
                if not user.PostMessageW(windows[0], 0x102, ord(char), 1):
                    raise c.WinError(c.get_last_error())
            return
        vk = (0x70 + number - 1 if isinstance(number, int) else
              {"Tab": 9, "Return": 13}[number])
        scan = user.MapVirtualKeyW(vk, 0) << 16
        for msg, flags in [(0x100, 0), (0x101, 0xC0000000)]:
            if not user.PostMessageW(windows[0], msg, vk, scan | flags | 1):
                raise c.WinError(c.get_last_error())

    return press


def linux_keys(pid, binary):
    window = subprocess.check_output(
        ["xdotool", "search", "--sync", "--onlyvisible", "--pid", str(pid)],
        timeout=5, text=True).splitlines()
    if len(window) != 1:
        raise RuntimeError(f"Expected one visible Parse window for {pid}, found {window}")
    app_id = "io.github.InsAnKiNg99.Parse"
    share = binary.parent.parent / "share"
    desktop = share / "applications" / (app_id + ".desktop")
    icon = share / "icons/hicolor/512x512/apps" / (app_id + ".png")
    source = Path(__file__).resolve().parents[1] / "assets/parse.png"
    if f"Icon={app_id}" not in desktop.read_text().splitlines() or icon.read_bytes() != source.read_bytes():
        raise RuntimeError("Desktop icon is missing or differs from the selected artwork")
    properties = subprocess.check_output(["xprop", "-id", window[0], "-f", "_NET_WM_ICON",
                                          "32c", "WM_CLASS", "_NET_WM_NAME", "_NET_WM_ICON"], text=True, timeout=5)
    if '_NET_WM_NAME(UTF8_STRING) = "Parse"' not in properties:
        raise RuntimeError(f"Unexpected UTF-8 window title: {properties[:250]}")
    if app_id not in properties or not any(size in properties for size in ("64, 64", "64 x 64")):
        raise RuntimeError(f"Unexpected X11 icon or application ID: {properties[:250]}")
    print("Verified Linux desktop file, PNG, X11 application ID and live window icon")
    subprocess.run(["xdotool", "windowfocus", "--sync", window[0]], check=True, timeout=5)

    def press(number):
        if isinstance(number, int):
            number = f"F{number}"
        action = ["key", number] if number in ("Tab", "Return") or number.startswith("F") else [
            "type", "--delay", "15", "--", number]
        subprocess.run(["xdotool", *action], check=True, timeout=5)

    return press


def wait_for(process, condition):
    deadline = time.monotonic() + 12
    while not condition():
        if process.poll() is not None or time.monotonic() >= deadline:
            raise RuntimeError(f"Editor did not reach {condition.__name__}, exit={process.poll()}")
        time.sleep(0.02)


def scenario(binary, root):
    init = root / "bindings.scm"
    init.write_text("""(register-command! 'test-edit "Insert Unicode"
                          (lambda (arg) (insert-text! "café 世界")))
(register-command! 'write-theme "Insert selected theme"
                          (lambda (arg) (insert-text! (get-option "theme"))))
(define-key! "F10" 'write-theme)
(define-key! "F4" 'execute-command)
(define-key! "F5" 'split-window-right)
(define-key! "F6" 'test-edit)
(define-key! "F7" 'save-buffer)
(define-key! "F8" 'quit)
(define-key! "F9" 'undo)
(define-key! "F3" 'redo)
""", encoding="utf-8")
    project = root / "workspace"
    folder = project / "browser controls"
    folder.mkdir(parents=True)
    target = folder / "target file.txt"
    target.write_bytes(b"first\nsecond\n")
    source = project / "desktop test.txt"
    source.write_bytes(b"original\r\n")
    frame = root / "frame.bmp"
    env = dict(os.environ, SDL_VIDEODRIVER="windows" if os.name == "nt" else "x11",
               PARSE_SMOKE_SCREENSHOT=str(frame))
    if os.name == "nt":
        # os.environ is case-insensitive on Windows, an ordinary dict is not.
        windows = Path(os.environ["SystemRoot"])
        env["PATH"] = os.pathsep.join(map(str, (windows / "System32", windows)))
    args = [binary, "--portable", "--software", "--init", init, source]
    start = time.monotonic()
    with subprocess.Popen(args, cwd=root, env=env) as process:
        try:
            def rendered():
                return frame.is_file() and frame.stat().st_size > 100000

            wait_for(process, rendered)
            elapsed = time.monotonic() - start
            time.sleep(0.2)
            press = (windows_keys if os.name == "nt" else linux_keys)(process.pid, binary)

            def saved():
                return source.read_bytes() == "café 世界original\r\n".encode()

            def restored():
                return source.read_bytes() == b"original\r\n"

            for stage, keys, expected in (("edit", (5, 6, 7), saved),
                                          ("undo", (9, 7), restored),
                                          ("redo", (3, 7), saved)):
                for number in keys:
                    press(number)
                    time.sleep(0.06)
                wait_for(process, expected)
                print(f"Desktop {stage} verified on disk")
            # Start outside the project. Both partial names must complete through spaces.
            for step in (4, "find f", "Tab", "Return", "bro", "Tab", "tar", "Tab", "Return",
                         4, "go to line 2", "Return", 6, 7):
                press(step)
                time.sleep(0.08)

            def completed():
                return target.read_bytes() == "first\ncafé 世界second\n".encode()

            wait_for(process, completed)
            if not saved():
                raise RuntimeError("Opening a sibling file modified the original")
            print("M-x Space, folder and file Tab completion, goto-line and save verified on disk")
            created = folder / "new notes.txt"
            for step in (4, "choose theme", "Return", "gruber", "Tab", "Return",
                         4, "create file", "Return", created.name, "Return", 10, 7,
                         4, "kill buffer", "Return", 4, "reopen closed file", "Return", 6, 7):
                press(step)
                time.sleep(0.08)
            wait_for(process, lambda: created.is_file() and
                     created.read_bytes() == "gruber-darkercafé 世界".encode())
            if not completed():
                raise RuntimeError("Reopening modified a sibling file")
            print("Theme picker, file creation and reopen at saved cursor verified on disk")
            press(8)
            if process.wait(timeout=10):
                raise RuntimeError("Unclean shutdown")
            print(f"Desktop {env['SDL_VIDEODRIVER']} passed split/edit/undo/redo/save/quit, "
                  f"first screenshot observed in {elapsed * 1000:.0f} ms")
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()


def compiler_scenario(binary, root):
    """Use a normal toolchain PATH only after testing the self-contained app."""
    source = root / "workspace" / "build me.c"
    source.write_text('#include <stdio.h>\nint main(void) {\n'
                      '    FILE *f = fopen("ran.txt", "w");\n'
                      '    if (!f) return 1;\n    fputs("passed", f);\n'
                      '    return fclose(f);\n}\n', encoding="ascii")
    args = [binary, "--portable", "--software", "--init", root / "bindings.scm", source]
    built = source.with_name("my app.exe" if os.name == "nt" else "my app")
    marker = root / "ran.txt"
    for command, result in (("compile buffer", built), ("run buffer", marker)):
        frame = root / (command + ".bmp")
        env = dict(os.environ, SDL_VIDEODRIVER="windows" if os.name == "nt" else "x11",
                   PARSE_SMOKE_SCREENSHOT=str(frame))
        env.pop("PARSE_CC", None)
        env.pop("PARSE_TCC", None)
        with subprocess.Popen(args, cwd=root, env=env) as process:
            try:
                wait_for(process, lambda: frame.exists() and frame.stat().st_size > 100000)
                time.sleep(0.2)
                press = (windows_keys if os.name == "nt" else linux_keys)(process.pid, binary)
                keys = [4, command, "Return"]
                if result == built:
                    keys.extend(["my app", "Return"])
                for key in keys:
                    press(key)
                    time.sleep(0.08)
                wait_for(process, lambda: result.is_file() and result.stat().st_size > 0)
                time.sleep(0.4)
                if ((result == built and marker.exists()) or
                        (result == marker and marker.read_bytes() != b"passed")):
                    raise RuntimeError(f"Unexpected execution after {command}")
                print(f"Desktop M-x {command} verified using {source.name}")
                press(8)
                if process.wait(timeout=10):
                    raise RuntimeError("Unclean compiler test shutdown")
            finally:
                if process.poll() is None:
                    process.kill()
                    process.wait()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="Parse desktop ") as temp:
        binary = Path(sys.argv[1]).resolve()
        scenario(binary, Path(temp))
        if "--compiler" in sys.argv[2:]:
            compiler_scenario(binary, Path(temp))
