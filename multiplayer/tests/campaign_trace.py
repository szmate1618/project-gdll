"""Exercise the master switch and the full host -> CSV -> report path."""

import csv
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    executable, level = sys.argv[1:]
    tool = Path(__file__).resolve().parents[2] / "tools/summarize_campaign_trace.py"
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        directory = root / "traces"
        command = [executable, level, str(root / "saves"), "--trace-encounter"]
        environment = dict(os.environ, GD_CAMPAIGN_TRACE_DIR=str(directory))
        output = subprocess.check_output(command, env=environment, text=True)
        if "GD_CAMPAIGN_TRACE=0" in output:
            assert not directory.exists(), "The disabled recorder honored GD_CAMPAIGN_TRACE_DIR"
            return
        import zstandard
        path, = directory.glob("campaign-*/events.csv.zst")
        original = path.read_bytes()
        with zstandard.open(path, "rt", encoding="utf-8") as stream:
            text = stream.read()
        assert "Private" not in text and "host:one" not in text
        assert text.endswith("# end dropped=0 capped=0\n")
        rows = list(csv.DictReader(text.splitlines()[1:-1]))
        assert all(None not in row and None not in row.values() for row in rows)
        assert any(row["event"] == "player" and row["player"] == "1" for row in rows)
        assert any(row["event"] == "heard" and row["zombie"] == "1" and float(row["heard_db"]) >= 20
                   for row in rows)
        actor = [row for row in rows if row["zombie"] == "0"]
        start, lost, found, partial = [row for row in actor if row["event"] in ("chase", "sight")]
        assert start["event"] == "chase" and start["in_view"] == "0" and 80 < float(start["distance_m"]) < 81
        assert start["head"] == start["torso"] == start["feet"] == "clear" and not start["shoulder"]
        assert lost["head"] == lost["torso"] == lost["feet"] == "trunk" and lost["sight"] == "none"
        assert float(lost["target_x"]) == 4 and float(lost["px"]) == 0 and lost["state"] == "chasing"
        assert found["sight"] == "full" and float(found["target_x"]) == -5
        assert partial["head"] == "clear" and partial["torso"] == "trunk" and not partial["feet"]
        assert partial["sight"] == "partial" and float(partial["target_x"]) == 20
        assert actor[-1]["suspended"] == "1" and float(actor[-1]["target_z"]) == 80
        summary = subprocess.check_output([sys.executable, tool, directory], text=True)
        assert "1 at least 50 m" in summary and "Reacquisitions  1" in summary and "WARNING" not in summary
        assert "1.00s from" in summary and "Partial chase refreshes  1" in summary
        timeline = subprocess.check_output([sys.executable, tool, path, "--zombie", "0"], text=True)
        assert "head=trunk" in timeline and "suspended" in timeline and "Z1 " not in timeline

        # A pursuit can end between samples without another sight check.
        ended = root / "ended.csv.zst"
        with zstandard.open(ended, "wt", encoding="utf-8", newline="") as stream:
            stream.write("# gd-campaign-trace-v1\n")
            writer = csv.DictWriter(stream, fieldnames=start.keys())
            writer.writeheader()
            writer.writerows([start, lost, dict(lost, tick=81, seconds="1.350", event="state", state="idle")])
            stream.write("# end dropped=3 capped=0\n")
        report = subprocess.check_output([sys.executable, tool, ended], text=True)
        assert "0.35s from" in report and "Reacquisitions  0" in report and "WARNING" in report

        # No opt-in and an unwritable destination must both leave gameplay intact.
        environment.pop("GD_CAMPAIGN_TRACE_DIR")
        subprocess.run(command, env=environment, check=True)
        assert list(directory.glob("campaign-*/events.csv.zst")) == [path]
        environment["GD_CAMPAIGN_TRACE_DIR"] = str(path)
        subprocess.run(command, env=environment, check=True)
        assert path.read_bytes() == original


if __name__ == "__main__":
    main()
