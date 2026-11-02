"""Keep each integration series inside its explicitly selected report directory."""
from pathlib import Path
from evidence import ROOT


def report_directory(value, *, root=ROOT):
    root = Path(root).resolve()
    result = (root / Path(value)).resolve()
    if not result.is_relative_to((root / 'reports').resolve()):
        raise ValueError('Report directory must stay inside the active project reports directory')
    return result
