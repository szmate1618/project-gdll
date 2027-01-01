"""Check the same item definitions and raw fingerprint bytes on both desktop platforms."""
from pathlib import Path
import tomllib


def check_inventory_package(package):
    source = Path(__file__).resolve().parents[2] / "storage"
    installed = package / "storage"
    if (package / "inventory.toml").read_bytes() != (source.parent / "inventory.toml").read_bytes():
        raise RuntimeError("Packaged starting items or placements differ from the current loadout")
    if any(installed.rglob("*.tags.txt")):
        raise RuntimeError("Package contains retired item tag files")
    for directory in ("weapons", "ammo", "medical", "items"):
        catalog = {path.name: path for path in (source / directory).glob("*.toml")}
        target = installed / directory
        if not catalog or {path.name for path in target.glob("*.toml")} != catalog.keys():
            raise RuntimeError(f"Incorrect packaged item catalog in {directory}")
        for name, path in catalog.items():
            data = (target / name).read_bytes()
            if data != path.read_bytes():
                raise RuntimeError(f"Changed packaged item definition {name}")
            if name.endswith(".inventory.toml"):
                item = tomllib.loads(data.decode("utf-8"))
                if item["schema_version"] != 3 or not item["tags"]:
                    raise RuntimeError(f"Missing current item tags in {name}")
