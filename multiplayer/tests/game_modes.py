"""Run the integrated game's local modes with separate real remote clients."""
import os
import pathlib
import re
import socket
import subprocess
import sys
import tempfile
import time

client, asset = sys.argv[1:]
base = [client, asset, "--no-trees", "--zombie-count", "0", "--headless"]


def wait_for(process, path, text):
    deadline = time.monotonic() + 12
    while text not in path.read_text():
        if process.poll() is not None or time.monotonic() > deadline:
            raise RuntimeError("Startup failed:\n" + path.read_text())
        time.sleep(.02)


with tempfile.TemporaryDirectory(prefix="godollo-game-modes-") as directory:
    directory = pathlib.Path(directory)
    guest_env = dict(os.environ, GD_CHARACTER_PROFILE=str(directory / "guest" / "character.json"))
    for single in (True, False):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        log = directory / ("single.log" if single else "host.log")
        with log.open("w") as output:
            host = subprocess.Popen([*base, "--single-player" if single else "--host", "--port", str(port),
                                     "--seconds", "2"], stdout=output, stderr=subprocess.STDOUT)
            try:
                wait_for(host, log, "Connected as player")
                actual_port = re.search(r"Listening on UDP (\d+)", log.read_text())[1]
                if not single:
                    conflict = subprocess.run([*base, "--host", "--port", actual_port, "--seconds", ".25"],
                                              capture_output=True, text=True, timeout=10)
                    failure = conflict.stdout + conflict.stderr
                    if conflict.returncode == 0 or "Cannot listen on UDP port" not in failure:
                        raise RuntimeError("Second process did not reject the occupied host port:\n" + failure)
                remote = subprocess.run([*base, "--connect", f"127.0.0.1:{actual_port}", "--seconds", "6"],
                                        capture_output=True, text=True, timeout=12, env=guest_env)
                text = remote.stdout + remote.stderr
                if remote.returncode == 0:
                    raise RuntimeError("Expected rejection/disconnect:\n" + text)
                expected = "Server full" if single else "Host ended the session"
                if expected not in text:
                    raise RuntimeError("Wrong disconnect feedback:\n" + text + "\n" + log.read_text())
                if "Listening on UDP" in text:
                    raise RuntimeError("Joining started a local server")
                if not single and "Connected as player 2" not in text:
                    raise RuntimeError("Remote player could not join integrated host:\n" + text)
                if host.wait(timeout=8):
                    raise RuntimeError("Integrated host failed:\n" + log.read_text())
                if not single and "max_players=2 " not in log.read_text():
                    raise RuntimeError("Host never observed remote player:\n" + log.read_text())
            finally:
                if host.poll() is None:
                    host.kill()
                    host.wait()
    # An abruptly killed host cannot send a reason; clients must still time out.
    log = directory / "killed-host.log"
    remote_log = directory / "remote.log"
    with log.open("w") as output, remote_log.open("w") as remote_output:
        host = subprocess.Popen([*base, "--host", "--port", str(port)], stdout=output, stderr=subprocess.STDOUT)
        remote = None
        try:
            wait_for(host, log, "Connected as player")

            def start_guest():
                return subprocess.Popen([*base, "--connect", f"127.0.0.1:{port}"],
                                        stdout=remote_output, stderr=subprocess.STDOUT, env=guest_env)

            remote = start_guest()
            # Server admission (and even the client's Welcome) can precede the
            # first usable snapshot. Kill only after client-side spawn so this
            # exercises connection loss rather than the longer join timeout.
            wait_for(remote, remote_log, "Spawned as player 2")
            # A new process using the same profile joins as a new player.
            # Only the original process could have resumed player 2.
            remote.kill()
            remote.wait()
            remote = start_guest()
            wait_for(remote, remote_log, "Spawned as player 3")
            lost_at = time.monotonic()
            host.kill()
            host.wait()
            try:
                remote.wait(timeout=42)
            except subprocess.TimeoutExpired as error:
                raise RuntimeError("Lost host did not time out:\n" + remote_log.read_text() +
                                   "\nHost:\n" + log.read_text()) from error
            text = remote_log.read_text()
            if (remote.returncode == 0 or "30-second reconnect window expired" not in text
                    or time.monotonic() - lost_at < 30):
                raise RuntimeError("Lost host did not produce timeout feedback:\n" + text)
        finally:
            for process in (remote, host):
                if process is not None and process.poll() is None:
                    process.kill()
                    process.wait()
print("Private rejection, graceful shutdown, fresh guest join after restart and host loss passed.")
