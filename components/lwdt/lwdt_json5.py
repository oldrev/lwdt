"""Load declarative JSON5 device trees and overlays."""

from pathlib import Path


def _merge(base, patch):
    for key, value in patch.items():
        if isinstance(base.get(key), dict) and isinstance(value, dict):
            _merge(base[key], value)
        else:
            base[key] = value


def parse_lwdt(file_path, include_base_dir=None, overlays=None):
    try:
        import json5
    except ImportError as exc:
        raise RuntimeError("Install JSON5 support with: python -m pip install json5") from exc

    def load(path, parents=()):
        path = Path(path).resolve()
        if path in parents:
            chain = " -> ".join(str(item) for item in (*parents, path))
            raise ValueError(f"include cycle: {chain}")
        try:
            data = json5.loads(path.read_text(encoding="utf-8-sig"), allow_duplicate_keys=False)
        except ValueError as exc:
            raise ValueError(f"{path}: {exc}") from exc
        if not isinstance(data, dict):
            raise ValueError(f"{path}: expected a JSON5 object")
        includes = data.pop("include", [])
        if not isinstance(includes, list) or any(
            not isinstance(item, str) or not item for item in includes
        ):
            raise ValueError(f"{path}: include must be an array of nonempty paths")

        tree = {}
        for name in includes:
            candidates = [path.parent / name]
            if include_base_dir:
                candidates.append(Path(include_base_dir) / name)
            target = next((candidate for candidate in candidates if candidate.is_file()), None)
            if target is None:
                searched = ", ".join(str(candidate) for candidate in candidates)
                raise ValueError(f"{path}: could not include '{name}' (searched: {searched})")
            _merge(tree, load(target, (*parents, path)))
        _merge(tree, data)
        return tree

    tree = load(file_path)
    for overlay in overlays or ():
        _merge(tree, load(overlay))
    return tree
