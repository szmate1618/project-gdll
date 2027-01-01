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
        assert text.startswith("# gd-campaign-trace-v2\n")
        assert "Private" not in text and "host:one" not in text
        assert text.endswith("# end dropped=0 capped=0\n")
        rows = list(csv.DictReader(text.splitlines()[1:-1]))
        assert all(None not in row and None not in row.values() for row in rows)
        assert any(row["event"] == "player" and row["player"] == "1" for row in rows)
        assert any(row["event"] == "heard" and row["zombie"] == "1" and float(row["heard_db"]) >= 20
                   for row in rows)
        actor = [row for row in rows if row["zombie"] == "0"]
        distant, start, lost, still_hidden, found, partial, covered = [
            row for row in actor if row["event"] in ("chase", "sight")]
        assert distant["reason"] == "range" and not distant["head"] and float(distant["distance_m"]) > 80
        assert start["event"] == "chase" and start["in_view"] == "0" and float(start["distance_m"]) == 10
        assert start["head"] == start["chest"] == start["pelvis"] == "clear" and not start["left_shoulder"]
        assert float(start["awareness"]) == 100 and float(still_hidden["awareness"]) < float(lost["awareness"])
        assert lost["head"] == lost["chest"] == lost["pelvis"] == "trunk" and lost["sight"] == "none"
        assert float(lost["target_z"]) == 10 and float(lost["pz"]) == 80 and lost["state"] == "chasing"
        assert found["sight"] == "full" and float(found["target_x"]) == -5
        assert partial["head"] == "clear" and partial["chest"] == partial["pelvis"] == "trunk"
        assert partial["observed"] == "partial" and partial["sight"] == "none" and float(partial["target_x"]) == -5
        assert any(row["suspended"] == "1" and float(row["target_z"]) == 80 for row in actor)
        assert all(covered[key] == "trunk" for key in
                   ("head", "chest", "pelvis", "left_shoulder", "right_shoulder", "left_knee", "right_knee"))
        driver, = [row for row in rows if row["zombie"] == "2" and row["event"] == "sight"]
        assert driver["observed"] == driver["sight"] == "partial" and driver["state"] == "investigating"
        assert driver["head"] == driver["chest"] == "clear"
        assert driver["pelvis"] == driver["left_knee"] == driver["right_knee"] == "vehicle"
        summary = subprocess.check_output([sys.executable, tool, directory], text=True)
        assert "0 at least 50 m" in summary and "Reacquisitions  1" in summary and "WARNING" not in summary
        assert "1.80s from" in summary and "Partial chase refreshes  0" in summary
        assert "Partial sightings  2    Without target update  1" in summary
        timeline = subprocess.check_output([sys.executable, tool, path, "--zombie", "0"], text=True)
        assert "head=trunk" in timeline and "suspended" in timeline and "Z1 " not in timeline
        assert "observed=partial" in timeline and "awareness=80.000" in timeline and "right_knee=trunk" in timeline

        # Older recordings can end a pursuit between samples without another sight check.
        ended = root / "ended.csv.zst"
        with zstandard.open(ended, "wt", encoding="utf-8", newline="") as stream:
            stream.write("# gd-campaign-trace-v1\n")
            keys = list(start)
            keys[keys.index("awareness"):keys.index("noise")] = ["head", "torso", "feet", "shoulder"]
            writer = csv.DictWriter(stream, fieldnames=keys, extrasaction="ignore")
            writer.writeheader()
            for row in [start, lost, dict(lost, tick=33, seconds="0.550", event="state", state="idle")]:
                writer.writerow(dict(row, torso=row["chest"], feet=row["pelvis"]))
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
