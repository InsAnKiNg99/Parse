"""Exercise the installed CLI against an ephemeral, locally signed repository."""
from contextlib import contextmanager
from functools import partial
import hashlib
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import ssl as tls
import threading
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile


@contextmanager
def https_server(root, openssl):
    cert, key = root / "localhost.pem", root / "localhost.key"
    subprocess.run([openssl, "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                    "-days", "1", "-subj", "/CN=localhost", "-addext",
                    "subjectAltName=IP:127.0.0.1", "-keyout", key, "-out", cert],
                   check=True, stderr=subprocess.PIPE)
    context = tls.SSLContext(tls.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(cert, key)

    class Handler(SimpleHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
            if self.path.startswith("/redirect/"):
                self.send_response(302)
                self.send_header("Location", self.path[len("/redirect"):])
                self.end_headers()
            else:
                super().do_GET()

    handler = partial(Handler, directory=str(root / "repository"))
    with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
        server.socket = context.wrap_socket(server.socket, server_side=True)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            yield f"https://127.0.0.1:{server.server_port}", cert
        finally:
            server.shutdown()
            thread.join()


def test(root, tool, openssl, url=None, cert=None):
    repo = root / "repository"
    store = root / "store"
    repo.mkdir()
    store.mkdir()
    index = repo / "index.toml"
    signature = repo / "index.toml.sig"
    key = root / "key.pem"
    lock = store / "packages.lock.toml"

    def ssl(*args):
        return subprocess.check_output([openssl, *args])

    ssl("genpkey", "-algorithm", "ED25519", "-out", key)
    der = ssl("pkey", "-in", key, "-pubout", "-outform", "DER")
    assert der[:-32].hex() == "302a300506032b6570032100"
    env = dict(os.environ, PARSE_REPO_KEY=der[-32:].hex(),
               PARSE_PACKAGE_DIR=str(store), PARSE_REPOSITORY=str(repo))

    # Keep OpenSSL available to the fixture but isolate the packaged helper.
    if "PARSE_TEST_TOOL_PATH" in os.environ:
        env["PATH"] = os.environ["PARSE_TEST_TOOL_PATH"]

    def run(*args, fail=False):
        before = lock.read_bytes() if lock.exists() else None
        result = subprocess.run([tool, *args], env=env, capture_output=True, timeout=10)
        assert result.returncode == int(fail), (args, result)
        if fail:
            assert before == (lock.read_bytes() if lock.exists() else None)
            assert not result.stdout
        return result.stdout.decode().replace("\r\n", "\n")

    def package(name, major, dependencies="[]"):
        path = repo / "packages" / name / f"{major}.0.0.zip"
        path.parent.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("main.scm", f'(display "{name}-{major}")\n')
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        return (f'[[packages]]\nname = "{name}"\nversion = "{major}.0.0"\n'
                f'sha256 = "{digest}"\ndependencies = {dependencies}\n')

    def sign(sequence, rows):
        index.write_bytes(f"sequence = {sequence}\n{rows}".encode())
        ssl("pkeyutl", "-sign", "-rawin", "-inkey", key, "-in", index, "-out", signature)

    bases = package("base", 1) + package("base", 2)
    restricted = '[{name="base", minimum="1.0.0", maximum="2.0.0"}]'
    any_base = '[{name="base", minimum="1.0.0"}]'
    old = bases + package("theme", 1, restricted) + package("tools", 1, any_base)
    sign(1, old)
    base = url or str(repo)
    if url:
        env.update(no_proxy="127.0.0.1", NO_PROXY="127.0.0.1", PARSE_REPOSITORY=url)
        env.pop("PARSE_REPO_CA", None)
        run("install", "theme", fail=True)
        env.update(PARSE_REPO_CA=str(cert), PARSE_REPOSITORY=url + "/redirect")
        run("install", "theme", fail=True)
        env["PARSE_REPOSITORY"] = url
    run("install", "../theme", fail=True)
    assert run("install", "theme") == "base 1.0.0 (dependency)\ntheme 1.0.0\n"
    run("remove", "base", fail=True)
    run("rollback", fail=True)
    run("install", "tools")
    env.pop("PARSE_REPOSITORY")
    assert run("remove", "theme") == "base 1.0.0 (dependency)\ntools 1.0.0\n"
    assert "theme 1.0.0" in run("rollback")
    assert run("show", "theme") == '(display "theme-1")\n'
    env["PARSE_REPOSITORY"] = base
    new = old + package("theme", 2, any_base)
    sign(1, new)
    run("update", fail=True)
    sign(2, new)
    signature.write_bytes(bytes(64))
    run("update", fail=True)
    sign(2, new)
    archive = repo / "packages/theme/2.0.0.zip"
    original = archive.read_bytes()
    archive.write_bytes(b"corrupt")
    run("update", fail=True)
    assert "theme 1.0.0" in run("list")
    archive.write_bytes(original)
    assert "theme 2.0.0" in run("update")
    run("update")
    assert "theme 1.0.0" in run("rollback")
    sign(1, old)
    run("update", fail=True)
    run("remove", "theme")
    assert run("remove", "tools") == "No packages installed.\n"
    run("show", "tools", fail=True)
    run("rollback")
    source = (repo / "packages/tools/1.0.0.zip").read_bytes()
    (store / (hashlib.sha256(source).hexdigest() + ".zip")).write_bytes(b"bad")
    run("show", "tools", fail=True)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="parse packages ") as tmp:
        if sys.argv[3:] == ["--https"]:
            with https_server(Path(tmp), sys.argv[2]) as (url, cert):
                test(Path(tmp), sys.argv[1], sys.argv[2], url, cert)
        else:
            test(Path(tmp), *sys.argv[1:])
