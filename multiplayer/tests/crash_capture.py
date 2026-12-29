"""Exercise the actual Linux handler in a disposable, offline child process."""
from pathlib import Path
import resource
import subprocess
import sys
import tempfile
import time


def main():
    test, handler = sys.argv[1:]
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    with tempfile.TemporaryDirectory(prefix="godollo-crash-") as directory:
        child = subprocess.run([test, "--crash-child", directory, handler], timeout=20)
        if child.returncode == 77:
            return 77
        if child.returncode == 0:
            raise RuntimeError("Crash fixture exited cleanly")
        for _ in range(50):
            if list(Path(directory, "crashpad").rglob("*.dmp")):
                break
            time.sleep(.1)
        return subprocess.run([test, "--inspect", directory], timeout=10).returncode


if __name__ == "__main__":
    sys.exit(main())
