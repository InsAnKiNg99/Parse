"""Exercise UTF-8 argv, file names, mode selection and save callbacks end to end."""
from pathlib import Path
import subprocess
import sys
import tempfile


def run(binary, path, expression):
    result = subprocess.run([binary, path, "--eval", expression], cwd=path.parent,
                            capture_output=True, timeout=20, check=True)
    return result.stdout.decode("utf-8").strip()


with tempfile.TemporaryDirectory(prefix="Parse CLI ") as tmp:
    app = Path(sys.argv[1]).resolve()
    path = Path(tmp) / "پاکستان test.py"
    initial = "print('世界')\r\n"
    bom = b"\xef\xbb\xbf"
    path.write_bytes(bom + initial.encode())
    assert run(app, path, "(get-option 'mode)") == '"python"'
    value = run(app, path, r"""
        (define saved-path #f)
        (register-command! 'record-save "Capture the path"
          (lambda (path) (set! saved-path path)))
        (after-save! 'record-save)
        (insert-text! "# café\r\n")
        (execute-command 'save-buffer)
        saved-path
    """)
    assert path.name in value, value
    assert path.read_bytes() == bom + ("# café\r\n" + initial).encode()
    assert run(app, path, "(execute-command 'mode 'scheme) (get-option 'mode)") == '"scheme"'

    path.write_bytes(bom + "Écho-12\r\nécho-7".encode())
    run(app, path, r"""
        (set-option! 'case-fold-search 'on)
        (execute-command 'replace-regex-all "(écho)-([0-9]+)|$2:$1")
        (execute-command 'save-buffer)
    """)
    assert path.read_bytes() == bom + "12:Écho\r\n7:écho".encode()

    # Never execute a valid prefix of an invalid startup file.
    init = Path(tmp) / "bad-init.scm"
    for suffix in (b"\x00", b"\xff"):
        init.write_bytes(b"""(insert-text! "changed") (execute-command 'save-buffer)""" + suffix)
        before = path.read_bytes()
        result = subprocess.run([app, path, "--init", init, "--eval", "(+ 1 1)"],
                                cwd=path.parent, capture_output=True, timeout=20)
        assert result.returncode == 1 and b"Scheme input" in result.stderr, result
        assert path.read_bytes() == before
