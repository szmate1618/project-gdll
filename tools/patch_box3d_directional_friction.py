"""Apply the repository's physics patches to pinned Box3D sources.

Safe to repeat on cached FetchContent sources. A source/patch mismatch fails
rather than silently building a physics engine without the required extension.
"""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def patch_environment(source: Path) -> dict:
    environment = os.environ.copy()
    environment['GIT_CEILING_DIRECTORIES'] = str(source.parent)
    environment.pop('GIT_DIR', None)
    environment.pop('GIT_WORK_TREE', None)
    return environment


def applied_series(source: Path, patches: list[Path]) -> bool:
    # Later patches can change earlier patches' context. Verify the complete
    # result by peeling the series backwards in scratch space, never in the
    # user's dependency tree. This also detects a partially modified dependency.
    command = ['git', 'apply', '--whitespace=nowarn', '--reverse']
    latest = subprocess.run(command + ['--check', str(patches[-1])], cwd=source,
                            capture_output=True, env=patch_environment(source))
    if latest.returncode != 0:
        return False
    with tempfile.TemporaryDirectory(prefix='box3d-patches-') as temporary:
        scratch = Path(temporary)
        files = {line[6:] for patch in patches for line in patch.read_text().splitlines()
                 if line.startswith('+++ b/')}
        for name in files:
            target = scratch / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source / name, target)
        for patch in reversed(patches):
            result = subprocess.run(command + [str(patch)], cwd=scratch,
                                    capture_output=True, env=patch_environment(scratch))
            if result.returncode != 0:
                return False
    return True


def apply(source: Path) -> None:
    directory = Path(__file__).resolve().parents[1] / 'patches'
    patches = [directory / name for name in (
        'box3d-directional-friction.patch', 'box3d-mesh-refit.patch',
        'box3d-spring-torque.patch', 'box3d-wheel-motor.patch',
        'box3d-mesh-seams.patch', 'box3d-tire-rolling.patch',
        'box3d-ccd-stall-timers.patch', 'box3d-optional-profiling.patch')]
    # A cached tree may have an older complete series whose patches overlap.
    # Verify that prefix as a unit before applying any new patches.
    applied = len(patches)
    while applied and not applied_series(source, patches[:applied]):
        applied -= 1
    for patch in patches[applied:]:
        apply_patch(source, patch)


def apply_patch(source: Path, patch: Path) -> None:
    command = ['git', 'apply', '--whitespace=nowarn']
    environment = patch_environment(source)
    # Source archives need not contain a .git directory; git apply still works.
    reverse = subprocess.run(command + ['--reverse', '--check', str(patch)], cwd=source,
                             capture_output=True, text=True, env=environment)
    if reverse.returncode == 0:
        return
    subprocess.run(command + ['--check', str(patch)], cwd=source, check=True, env=environment)
    subprocess.run(command + [str(patch)], cwd=source, check=True, env=environment)


if __name__ == '__main__':
    apply(Path(sys.argv[1]).resolve())
