"""Real host/client discovery and local Arena record persistence, without a map."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time

from zombie_loopback import write_glb

client = sys.argv[1]


def wait_for(process, log, text):
    deadline = time.monotonic() + 20
    while text not in log.read_text():
        if process.poll() is not None or time.monotonic() > deadline:
            raise RuntimeError(log.read_text())
        time.sleep(.02)


with tempfile.TemporaryDirectory(prefix="godollo-arena-") as temporary:
    root = Path(temporary)
    character = root / "zombie.glb"
    write_glb(character, upright=True)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    environment = os.environ.copy()
    environment["GD_CHARACTER_PROFILE"] = str(root / "host" / "character.json")
    log = root / "host.log"
    with log.open("w") as output:
        host = subprocess.Popen([client, str(root / "missing-map.glb"), "--host", "--arena", "--headless",
                                 "--zombies", str(character), "--port", str(port), "--seconds", "10"],
                                env=environment, stdout=output, stderr=subprocess.STDOUT)
        try:
            wait_for(host, log, "Spawned as player 1")
            environment["GD_CHARACTER_PROFILE"] = str(root / "remote" / "character.json")
            remote = subprocess.run([client, str(root / "different-missing-map.glb"), "--connect",
                                     f"127.0.0.1:{port}", "--headless", "--zombies", str(character), "--seconds", "1"],
                                    env=environment, capture_output=True, text=True, timeout=20)
            text = remote.stdout + remote.stderr
            if remote.returncode or "Connected as player 2" not in text or "arena_wave=1 equipped_slot=11" not in text:
                raise RuntimeError(text + "\nHost:\n" + log.read_text())
            if host.wait(timeout=20):
                raise RuntimeError(log.read_text())
            if "max_players=2 " not in log.read_text():
                raise RuntimeError("Host did not observe the joining player:\n" + log.read_text())
            for player in ("host", "remote"):
                record = root / player / "arena-records" / "character.json"
                if json.loads(record.read_text())["highest_wave"] != 1:
                    raise RuntimeError(f"{player} did not persist the reached wave")
        finally:
            if host.poll() is None:
                host.kill()
                host.wait()
print("Arena remote discovery, shared wave, axe loadouts and independent saved records passed.")
