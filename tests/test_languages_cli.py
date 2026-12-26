"""Check the language and Scheme APIs in staged and extracted distributions."""
from pathlib import Path
import subprocess
import sys
import tempfile


def run(app, path, expr):
    p = subprocess.run([app, path, "--eval", expr], cwd=path.parent,
                       capture_output=True, timeout=20)
    assert p.returncode == 0, (path, p.stdout, p.stderr)
    return p.stdout.decode("utf-8").strip()


with tempfile.TemporaryDirectory(prefix="Parse language ") as tmp:
    app = Path(sys.argv[1]).resolve()
    for ext, mode, source, kind in [
        ("py", "python", "def fn():\n    return 123\n", "integer"),
        ("pyi", "python", "limit: int = 123\n", "integer"),
        ("js", "javascript", "const value = 123;\n", "number"),
        ("mjs", "javascript", "export const value = 123;\n", "number"),
        ("json", "json", '{"value":123}', "number"),
        ("go", "go", "package main\nvar n = 123\n", "int_literal"),
        ("rs", "rust", "fn demo() { let n = 123; }\n", "integer_literal"),
        ("toml", "toml", "[app]\nx = 123 # عدد\n", "integer"),
        ("css", "css", ".demo { z-index: 123; }\n", "integer_value"),
        ("html", "html", '<p title="123">سلام</p>\n', "attribute_value"),
        ("htm", "html", "<div id=123>hi</div>", "attribute_value"),
        ("lua", "lua", "local x = 123 -- مرحبا\n", "number"),
        ("c", "c", "int value = 123;\n", "number_literal"),
    ]:
        path = Path(tmp) / ("دنیا." + ext)
        path.write_bytes(source.encode())
        assert run(app, path, "(get-option 'mode)") == f'"{mode}"'
        assert path.name in run(app, path, "(buffer-path)")
        offset = source.index("123")
        expr = f"(select-bytes! {offset} {offset}) (define n (syntax-node)) "
        check = """(define parent (syntax-parent))
            (select-bytes! (caddr n) (cadr n))
            (list (car n) (buffer-slice (cadr n) (caddr n))
                  (equal? parent (syntax-parent))
                  (> (- (caddr parent) (cadr parent)) 3))"""
        assert run(app, path, expr + check) == f'("{kind}" "123" #t #t)'
        run(app, path, expr + """
            (select-bytes! (cadr n) (caddr n))
            (insert-text! (string-append "4" (selection-text)))
            (execute-command 'save-buffer)
        """)
        assert path.read_bytes() == source.replace("123", "4123").encode()
    session = Path(tmp) / "سفر.session"
    run(app, path, """(select-bytes! 2 2) (execute-command 'save-session "سفر.session")""")
    resumed = subprocess.run([app, "--session", session, "--eval",
                              "(list (get-option 'mode) (point-byte))"],
                             cwd=app.parent, capture_output=True, timeout=20, check=True)
    assert resumed.stdout.strip() == b'("c" 2)', resumed.stdout
    path.write_bytes("z  \r\na\t\r\nz  \r\n".encode())
    run(app, path, """
        (execute-command 'delete-duplicate-lines)
        (execute-command 'sort-lines)
        (add-hook! 'before-save 'delete-trailing-whitespace)
        (execute-command 'save-buffer)
    """)
    assert path.read_bytes() == b"a\r\nz\r\n"
    project = Path(tmp) / "outline.py"
    for eol in (b"\n", b"\r\n"):
        source = eol.join([b"def first():", b"    pass", b"", b"def second():",
                           b"    return 42", b""])
        project.write_bytes(source)
        start, end = source.index(b"def second"), len(source) - len(eol)
        # Compare the actual selection before the Windows console translates newlines.
        selected = run(app, project, f"""(execute-command 'next-definition)
            (execute-command 'select-definition)
            (list (selection-range) (equal? (selection-text) (buffer-slice {start} {end})))""")
        assert selected == f"(({start} {end}) #t)", (eol, selected)
        assert project.read_bytes() == source
    project.write_bytes(b"def first():\n    return (42\n")
    assert run(app, project, "(execute-command 'next-syntax-error) (point-byte)") == "17"
    print("Definition navigation, structural selection and parser error checks passed")
    print("Languages, sessions, Scheme hooks and editing checks passed")
