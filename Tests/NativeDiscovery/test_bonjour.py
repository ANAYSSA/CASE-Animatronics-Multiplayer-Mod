"""Run the shipped iOS Bonjour adapter in separate macOS Foundation processes."""
import base64
from pathlib import Path
import platform
import select
import socket
import subprocess
import tempfile
import time
import uuid


def browse(probe, port, record, seconds):
    result = subprocess.run(
        [probe, "browse", str(port), record, str(seconds)],
        capture_output=True, text=True, timeout=seconds + 3,
    )
    if result.returncode == 3:
        return None
    result.check_returncode()
    return result.stdout.strip()


def find_room(probe, port, record):
    # Rescanning tolerates initial mDNS registration and cached TXT before propagation.
    deadline = time.monotonic() + 18
    while time.monotonic() < deadline:
        address = browse(probe, port, record, 2.5)
        if address:
            with socket.create_connection((address, port), timeout=3):
                return address
    raise AssertionError(f"Bonjour did not resolve the advertised IPv4 endpoint and TXT on port {port}")


def main():
    if platform.system() != "Darwin":
        raise SystemExit("This integration test requires macOS and Xcode command-line tools.")
    here = Path(__file__).resolve().parent
    native = here.parents[1] / "Packages/com.casecoop.lan/Plugins/iOS/CaseDiscovery.mm"
    unique = base64.b64encode(("Смена " + uuid.uuid4().hex).encode()).decode()
    lobby, started = "1|1|0|1|" + unique, "1|2|1|1|" + unique
    with tempfile.TemporaryDirectory(prefix="case-bonjour-") as temp:
        probe = Path(temp) / "probe"
        subprocess.run([
            "xcrun", "--sdk", "macosx", "clang++", "-fobjc-arc", "-framework", "Foundation",
            str(here / "BonjourProbe.mm"), str(native), "-o", str(probe),
        ], check=True)
        publisher = subprocess.Popen(
            [probe, "publish", lobby, started], stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, text=True,
        )
        try:
            if not select.select([publisher.stdout], [], [], 5)[0]:
                raise TimeoutError("publisher did not open its listener")
            port = int(publisher.stdout.readline())
            address = find_room(probe, port, lobby)
            publisher.stdin.write("u")
            publisher.stdin.flush()
            find_room(probe, port, started)
            print(f"PASS: Bonjour resolved a live TCP endpoint {address}:{port}, room name, password flag, and updated player count/start state", flush=True)
            publisher.stdin.write("s")
            publisher.stdin.flush()
            publisher.wait(timeout=5)
            if publisher.returncode:
                raise RuntimeError(f"publisher exited with {publisher.returncode}")
            if browse(probe, port, started, 4) or browse(probe, port, lobby, 2):
                raise AssertionError("fresh browse still resolved the stopped host")
            print("PASS: fresh browse after graceful shutdown no longer resolves the room")
        finally:
            if publisher.poll() is None:
                publisher.terminate()
                publisher.wait(timeout=5)
            publisher.stdin.close()
            publisher.stdout.close()


if __name__ == "__main__":
    main()
