"""Run the Linux asset checks with locally prepared models and a live display."""
from pathlib import Path
import subprocess
import sys
import unittest
import xml.etree.ElementTree as ET


PYTHON_SUITES = (
    "tests.test_crop_fields",
    "tests.test_tree_preparation",
    "tests.test_zombie_lod",
    "tests.test_zombie_prism_lod",
    "tests.test_swift_materials",
    "tests.test_vehicle_ural_fit",
)
VEHICLE_TESTS = ("viewer_vehicle_lod_assets", "viewer_vehicle_lod_renderer")


def main():
    # Build first because unittest evaluates the tool checks at import time.
    subprocess.run([
        "cmake", "--build", "build", "--parallel", "4", "--target",
        "prepare_vegetation", "prepare_zombie_animations",
        "vehicle_mesh_simplify", "zombie_mesh_simplify", "test_vehicle_lod_renderer",
    ], check=True)
    # Match the fixture import path used by "unittest discover -s tests".
    sys.path.insert(0, "tests")
    suite = unittest.defaultTestLoader.loadTestsFromNames(PYTHON_SUITES)
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    if not result.wasSuccessful() or result.skipped:
        raise SystemExit("Local asset checks require every Python test to pass without skips.")

    # CTest exits successfully even if the display or the LoD manifest is missing.
    report = Path("build/local-vehicle-tests.xml").resolve()
    subprocess.run(["ctest", "--test-dir", "build", "--output-on-failure", "--no-tests=error",
                    "-R", f"^({'|'.join(VEHICLE_TESTS)})$", "--output-junit", str(report)], check=True)
    passed = {case.attrib["name"] for case in ET.parse(report).iter("testcase")
              if case.get("status") == "run" and case.find("skipped") is None}
    missing = set(VEHICLE_TESTS) - passed
    if missing:
        raise SystemExit(f"Did not run {', '.join(sorted(missing))}. Check the vehicle LoDs and display.")


if __name__ == "__main__":
    main()
