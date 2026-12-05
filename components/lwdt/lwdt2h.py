import argparse
import datetime
import json
import os
import re
import sys
from lwdt_json5 import parse_lwdt

COPYRIGHT = "Copyright (c) 2026 XXX"

def to_c_ident(s):
    """Convert a device-tree path to a C macro identifier."""
    return re.sub(r'[./@,\-]', '_', s).strip('_')

def safe_int(val):
    """Safely convert a string (hex or decimal) or int to an integer.

    Returns None if conversion fails.
    """
    if isinstance(val, int):
        return val
    if isinstance(val, str):
        try:
            return int(val, 16) if val.startswith('0x') else int(val)
        except ValueError:
            return None
    return None

def _is_phandle_spec(obj):
    """Detect dict forms like { node: "gpio0", pin: 15, flags: 1 }."""
    return isinstance(obj, dict) and any(key in obj for key in ('$ref', 'node', 'phandle'))


def _is_explicit_ref_string(val):
    """Detect string forms that are clearly intended to be node references."""
    return isinstance(val, str) and (
        val.startswith('#')
        or val.startswith('/')
        or val.startswith('./')
        or val.startswith('../')
        or '/' in val
    )


def _is_child_node_dict(key, obj, parent_path=""):
    """Heuristically distinguish child nodes from flat dict properties."""
    if not isinstance(obj, dict) or _is_phandle_spec(obj):
        return False

    # Top-level device-tree objects are nodes by default. Keep /chosen as a
    # flat property bag for the existing generated macro convention.
    if parent_path == "" and key != "chosen":
        return True

    node_keys = {'compatible', 'status', 'reg', 'label', 'ref_arg_count', 'ref_arg_names'}
    if any(key in obj for key in node_keys):
        return True

    return any(isinstance(value, dict) for value in obj.values())


def _format_value(val):
    """Format a scalar value for C macro output."""
    if isinstance(val, bool):
        return '1' if val else '0'
    if val is None:
        return '0'
    if isinstance(val, int):
        return str(val)
    if isinstance(val, str):
        return f'"{val}"'
    # fallback for other scalars
    return f'"{val}"'


class Lwdt:
    def __init__(self, config, prefix="DT"):
        self.config = config
        self.prefix = prefix
        self.registry = {}  # raw_path -> node_info
        self.name_map = {}  # node name -> list of raw_paths
        self.label_map = {}  # label -> raw_path
        self.compat_counters = {}  # normalized compat -> instance count
        self.compat_instances = {}  # normalized compat -> list of inst macro names
        self.inst_for_node = {}  # node_id -> inst macro name
        self.errors = []
        self.warnings = []
        self._build_indexes(config)

    def _normalize_raw_path(self, raw_path: str) -> str:
        """Normalize a raw path like '/a//b/..' to '/a/b'."""
        if not raw_path:
            return "/"
        parts = []
        for part in raw_path.split('/'):
            if part == '' or part == '.':
                continue
            if part == '..':
                if parts:
                    parts.pop()
                continue
            parts.append(part)
        return '/' + '/'.join(parts)

    def _register_node(self, raw_path: str, node_id: str, data: dict):
        raw_path = self._normalize_raw_path(raw_path)
        self.registry[raw_path] = {"node_id": node_id, "data": data}

        name = raw_path.rsplit('/', 1)[-1] if raw_path != '/' else 'root'
        self.name_map.setdefault(name, []).append(raw_path)

        label = data.get('label', None)
        if isinstance(label, str):
            self.label_map[label] = raw_path

    def _build_indexes(self, obj, path="", raw_path="/"):
        """First pass: build global indexes."""
        if not isinstance(obj, dict):
            return

        node_id = f"{self.prefix}_N{to_c_ident(path)}" if path else f"{self.prefix}_N_ROOT"
        self._register_node(raw_path, node_id, obj)

        for k, v in obj.items():
            if isinstance(v, dict):
                new_path = f"{path}_S_{k}" if path else f"_S_{k}"
                new_raw = f"{raw_path}/{k}" if raw_path != "/" else f"/{k}"
                self._build_indexes(v, new_path, new_raw)

    def _resolve_node(self, ref: str, current_raw: str = '/', *, dotted_path=False):
        """Resolve a phandle reference using path scoping rules."""
        if not isinstance(ref, str):
            return None

        # Allow references like "#/soc/gpio0" or "/soc/gpio0".
        r = ref[1:] if ref.startswith('#') else ref
        if r.startswith('/'):
            return self.registry.get(self._normalize_raw_path(r))

        if dotted_path and '/' not in r and '.' in r:
            parts = r.split('.')
            if all(parts):
                return self.registry.get('/' + '/'.join(parts))
            return None

        # Relative path support (e.g. "soc/gpio0" or "../gpio0")
        if '/' in r:
            candidate = self._normalize_raw_path(f"{current_raw.rstrip('/')}/{r}")
            if candidate in self.registry:
                return self.registry[candidate]

        # Lexical lookup: try from current node up to root
        cur = current_raw
        while True:
            cand = self._normalize_raw_path(f"{cur.rstrip('/')}/{r}")
            if cand in self.registry:
                return self.registry[cand]
            if cur in ('', '/'):
                break
            cur = cur.rsplit('/', 1)[0] or '/'

        # Label fallback
        if r in self.label_map:
            lp = self.label_map[r]
            return self.registry.get(lp)

        # If unambiguous, resolve by name
        if r in self.name_map and len(self.name_map[r]) == 1:
            return self.registry.get(self.name_map[r][0])

        # Not found
        return None

    def _format_dict_as_json_string(self, d: dict):
        """Serialize a dict into a C string literal containing JSON."""
        json_text = json.dumps(d, sort_keys=True, separators=(',', ':'))
        return json.dumps(json_text)


    def _node_data_by_id(self, node_id: str):
        for info in self.registry.values():
            if info["node_id"] == node_id:
                return info["data"]
        return None

    def _inst_node_id(self, inst_macro: str):
        for node_id, macro in self.inst_for_node.items():
            if macro == inst_macro:
                return node_id
        return None

    @staticmethod
    def _status_okay(node: dict) -> bool:
        status = node.get("status", "okay")
        return not isinstance(status, str) or status in ("okay", "ok", "enabled", "true")

    def generate_macros(self, strict=False):
        """Second pass: generate C macro definitions from the device tree."""
        lines = []
        self.errors = []
        self.warnings = []

        for path, node in self.registry.items():
            data = node['data']
            if 'ref_arg_names' not in data:
                continue
            names = data['ref_arg_names']
            if not isinstance(names, list) or any(
                not isinstance(name, str)
                or not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*', name)
                or name in {'LEN', 'EXISTS'}
                or name.startswith('IDX_')
                for name in names
            ):
                raise ValueError(f"{path}: ref_arg_names must be an array of non-reserved C identifiers")
            if len(set(names)) != len(names):
                raise ValueError(f"{path}: ref_arg_names must be unique")
            count = data.get('ref_arg_count', len(names))
            if type(count) is not int or count != len(names):
                raise ValueError(f"{path}: ref_arg_count must match the length of ref_arg_names")

        def emit_alias(name):
            lines.append(f"#define {name[:-8]}_PH {name}") if name.endswith('_PHANDLE') else None

        def emit_reference_macros(
            node_id, macro_base, ref, raw_path, label_norm=None, explicit=False,
            dotted_path=False, args=None,
        ):
            """Emit macros for a node reference while preserving the original scalar value."""
            target = self._resolve_node(ref, current_raw=raw_path, dotted_path=dotted_path)
            if not target:
                if dotted_path or args is not None or (strict and explicit):
                    self.errors.append(
                        f"Unresolved node reference '{ref}' at {raw_path} ({macro_base})"
                    )
                return False

            if dotted_path or args is not None:
                names = target['data'].get('ref_arg_names')
                expected = target['data'].get('ref_arg_count', len(names) if names is not None else None)
                actual = len(args) if args is not None else 0
                if ('ref_arg_count' in target['data'] or names is not None) and (
                    type(expected) is not int or expected < 0 or actual != expected
                ):
                    self.errors.append(
                        f"Reference '{ref}' at {raw_path} ({macro_base}) has {actual} args; "
                        f"target requires {expected!r} args as a nonnegative integer"
                    )
                    return False

            lines.append(f"#define {macro_base}_NODE {target['node_id']}")
            lines.append(f"#define {macro_base}_PHANDLE {target['node_id']}")
            emit_alias(f"{macro_base}_PHANDLE")
            if label_norm:
                suffix = f"{macro_base}_NODE"[len(node_id):]
                lines.append(f"#define LWDT_NODELABEL_{label_norm}{suffix} {macro_base}_NODE")
                suffix = f"{macro_base}_PHANDLE"[len(node_id):]
                lines.append(f"#define LWDT_NODELABEL_{label_norm}{suffix} {macro_base}_PHANDLE")
                lines.append(f"#define LWDT_NODELABEL_{label_norm}{suffix[:-8]}_PH {macro_base}_PHANDLE")

            inst_macro = self.inst_for_node.get(node_id)
            if inst_macro:
                suffix = f"{macro_base}_NODE"[len(node_id):]
                lines.append(f"#define {inst_macro}{suffix} {macro_base}_NODE")
                suffix = f"{macro_base}_PHANDLE"[len(node_id):]
                lines.append(f"#define {inst_macro}{suffix} {macro_base}_PHANDLE")
                lines.append(f"#define {inst_macro}{suffix[:-8]}_PH {macro_base}_PHANDLE")

            if args is not None:
                for i, name in enumerate(target['data'].get('ref_arg_names', [])):
                    macro = f"{macro_base}_ARGS_{name}"
                    lines.append(f"#define {macro} {macro_base}_ARGS_IDX_{i}")
                    suffix = macro[len(node_id):]
                    if label_norm:
                        lines.append(f"#define LWDT_NODELABEL_{label_norm}{suffix} {macro}")
                    if inst_macro:
                        lines.append(f"#define {inst_macro}{suffix} {macro}")

            if 'reg' in target['data'] and len(target['data']['reg']) > 0:
                addr = safe_int(target['data']['reg'][0])
                if addr is not None:
                    lines.append(f"#define {macro_base}_VAL_ADDR {hex(addr)}")
                    if label_norm:
                        suffix = f"{macro_base}_VAL_ADDR"[len(node_id):]
                        lines.append(f"#define LWDT_NODELABEL_{label_norm}{suffix} {macro_base}_VAL_ADDR")
                    if inst_macro:
                        suffix = f"{macro_base}_VAL_ADDR"[len(node_id):]
                        lines.append(f"#define {inst_macro}{suffix} {macro_base}_VAL_ADDR")

            return True

        def emit_value(node_id, macro_base, value, raw_path, label_norm=None):
            """Emit macros for a value that may be scalar, list, dict, or phandle."""

            def emit_alias(name):
                if label_norm:
                    # Create a label-based alias (DT_NODELABEL style)
                    alias = f"LWDT_NODELABEL_{label_norm}{name[len(node_id):]}"
                    lines.append(f"#define {alias} {name}")
                # Create a DT_INST-like alias (instance + compat).
                inst_macro = self.inst_for_node.get(node_id)
                if inst_macro:
                    alias = f"{inst_macro}{name[len(node_id):]}"
                    lines.append(f"#define {alias} {name}")

            lines.append(f"#define {macro_base}_EXISTS 1")
            emit_alias(f"{macro_base}_EXISTS")

            if isinstance(value, list):
                for i, item in enumerate(value):
                    emit_value(node_id, f"{macro_base}_IDX_{i}", item, raw_path, label_norm)
                lines.append(f"#define {macro_base}_LEN {len(value)}")
                emit_alias(f"{macro_base}_LEN")
                entries = " ".join(f"fn({macro_base}_IDX_{i})" for i in range(len(value)))
                lines.append(f"#define {macro_base}_FOREACH(fn) {entries}".rstrip())
                emit_alias(f"{macro_base}_FOREACH")
                return True

            if _is_phandle_spec(value):
                explicit_ref = '$ref' in value
                ph = value['$ref'] if explicit_ref else value.get('node') or value.get('phandle')
                args = value.get('args')
                if 'args' in value and (
                    not isinstance(args, list)
                    or any(type(arg) is not int or not 0 <= arg <= 0xFFFFFFFF for arg in args)
                ):
                    self.errors.append(
                        f"Reference args at {raw_path} ({macro_base}) must be an array of uint32 integers"
                    )
                    return False
                if (explicit_ref or args is not None) and (
                    not isinstance(ph, str) or not ph.strip()
                ):
                    self.errors.append(
                        f"Reference target at {raw_path} ({macro_base}) must be a nonempty string"
                    )
                    return False
                if isinstance(ph, str):
                    emit_reference_macros(
                        node_id,
                        macro_base,
                        ph,
                        raw_path,
                        label_norm=label_norm,
                        explicit=True,
                        dotted_path=explicit_ref,
                        args=args,
                    )

                if explicit_ref or args is not None:
                    emit_value(node_id, f"{macro_base}_ARGS", args if args is not None else [],
                               raw_path, label_norm)

                pin = safe_int(value.get('pin', None))
                if pin is not None:
                    lines.append(f"#define {macro_base}_PIN {pin}")
                    emit_alias(f"{macro_base}_PIN")
                flags = safe_int(value.get('flags', None))
                if flags is not None:
                    lines.append(f"#define {macro_base}_FLAGS {flags}")
                    emit_alias(f"{macro_base}_FLAGS")
                return True

            if isinstance(value, dict):
                # Flatten dict values into separate macros so output stays flat.
                for subk, subv in value.items():
                    sub_id = to_c_ident(subk)
                    emit_value(node_id, f"{macro_base}_{sub_id}", subv, raw_path, label_norm)
                return True

            # Scalar (including nested bool/int/str)
            lines.append(f"#define {macro_base} {_format_value(value)}")
            emit_alias(f"{macro_base}")
            if isinstance(value, str):
                emit_reference_macros(
                    node_id,
                    macro_base,
                    value,
                    raw_path,
                    label_norm=label_norm,
                    explicit=_is_explicit_ref_string(value),
                )
            return True

        def traverse(obj, path="", node_id="", raw_path="/"):
            if not isinstance(obj, dict):
                return

            node_id = node_id or self.registry.get(raw_path, {}).get('node_id', '')
            lines.append(f"\n/* Node: {node_id} */")
            lines.append(f"#define {node_id}_EXISTS 1")

            # Track label (if any) so we can emit label-based aliases (DT_NODELABEL style).
            label = obj.get('label', None)
            label_norm = None
            if isinstance(label, str):
                label_norm = to_c_ident(label)
                lines.append(f"#define {node_id}_LABEL \"{label}\"")
                lines.append(f"#define LWDT_NODELABEL_{label_norm} {node_id}")

            # Zephyr-style helpers
            compat = obj.get('compatible', None)
            if isinstance(compat, str):
                lines.append(f"#define {node_id}_COMPATIBLE \"{compat}\"")
                # Create a per-compatible instance macro (DT_INST-like)
                compat_norm = to_c_ident(compat)
                inst = self.compat_counters.get(compat_norm, 0)
                inst_macro = f"{self.prefix}_NS_INST_{inst}_{compat_norm}"
                lines.append(f"#define {inst_macro} {node_id}")
                self.compat_counters[compat_norm] = inst + 1
                self.inst_for_node[node_id] = inst_macro
                self.compat_instances.setdefault(compat_norm, []).append(inst_macro)
            elif isinstance(compat, list) and compat:
                # take first compatible entry if list
                first = compat[0]
                if isinstance(first, str):
                    lines.append(f"#define {node_id}_COMPATIBLE \"{first}\"")
                    compat_norm = to_c_ident(first)
                    inst = self.compat_counters.get(compat_norm, 0)
                    inst_macro = f"{self.prefix}_NS_INST_{inst}_{compat_norm}"
                    lines.append(f"#define {inst_macro} {node_id}")
                    self.compat_counters[compat_norm] = inst + 1
                    self.inst_for_node[node_id] = inst_macro
                    self.compat_instances.setdefault(compat_norm, []).append(inst_macro)
            status = obj.get('status', None)
            if isinstance(status, str):
                lines.append(f"#define {node_id}_STATUS \"{status}\"")
                enabled = 1 if status in ("okay", "ok", "enabled", "true") else 0
                lines.append(f"#define {node_id}_ENABLED {enabled}")
                # Also expose `enabled` as a property macro for consistent access patterns.
                emit_value(node_id, f"{node_id}_P_enabled", enabled, raw_path, label_norm)

            # Expose the first reg entry as a canonical address macro (common in DT)
            if 'reg' in obj and isinstance(obj['reg'], list) and obj['reg']:
                addr = safe_int(obj['reg'][0])
                if addr is not None:
                    lines.append(f"#define {node_id}_REG {hex(addr)}")
                    lines.append(f"#define {node_id}_REG_ADDR {hex(addr)}")

            for k, v in obj.items():
                if k == 'label':
                    continue  # label is not emitted as a property

                prop_id = to_c_ident(k)
                macro_name = f"{node_id}_P_{prop_id}"

                if _is_child_node_dict(k, v, path):
                    # Treat node-like dicts as child nodes; flatten other dicts into property macros.
                    child_path = f"{path}_S_{k}" if path else f"_S_{k}"
                    child_node_id = f"{self.prefix}_N{to_c_ident(child_path)}"
                    traverse(v, child_path, child_node_id, raw_path=f"{raw_path}/{k}" if raw_path != '/' else f"/{k}")
                else:
                    emit_value(node_id, macro_name, v, raw_path, label_norm)

        traverse(self.config)

        # Generate file-scope friendly instance iteration macros.
        # The caller macro receives (inst, node_id). Status filtering follows
        # Zephyr's default: a missing status property means "okay".
        for compat_norm, insts in self.compat_instances.items():
            lines.append(f"\n/* Instance iteration for compat: {compat_norm} */")
            calls = " ".join(f"macro({i}, {inst})" for i, inst in enumerate(insts))
            lines.append(f"#define LWDT_INST_FOREACH_{compat_norm}(macro) {calls}")

            okay_calls = []
            for i, inst in enumerate(insts):
                node_id = self._inst_node_id(inst)
                node = self._node_data_by_id(node_id) if node_id else None
                if node is not None and self._status_okay(node):
                    okay_calls.append(f"macro({i}, {inst})")
            lines.append(f"#define LWDT_INST_FOREACH_STATUS_OKAY_{compat_norm}(macro) {' '.join(okay_calls)}")

            # Backward-compatible generated names. Prefer the public wrappers in
            # lwdt/lwdt.h for new code.
            lines.append(f"#define DT_INST_FOREACH_{compat_norm}(macro) LWDT_INST_FOREACH_{compat_norm}(macro)")
            lines.append(f"#define DT_INST_FOREACH_STATUS_OKAY_{compat_norm}(macro) LWDT_INST_FOREACH_STATUS_OKAY_{compat_norm}(macro)")

        return lines

def main():
    parser = argparse.ArgumentParser(
        description="Generate a C header from a lightweight JSON5-based device tree.",
        epilog=f"{COPYRIGHT}",
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument("input", help="JSON5 device-tree file (.lwdt)")
    parser.add_argument("-o", "--output", default="lwdt_generated.h", help="Output header file")
    parser.add_argument("--prefix", default="LWDT", help="Macro prefix to use for generated symbols")
    parser.add_argument(
        "--basedir",
        default=None,
        help="Additional base directory for JSON5 import resolution",
    )
    parser.add_argument(
        "--overlay",
        action="append",
        default=[],
        help="Overlay file applied after the base input. Can be passed more than once.",
    )
    parser.add_argument("--check", action="store_true", help="Only validate the device tree, do not write output")
    parser.add_argument("--strict", action="store_true", help="Treat unresolved references as errors and exit non-zero")
    parser.add_argument("-q", "--quiet", action="store_true", help="Suppress success messages")
    parser.add_argument("-v", "--version", action="version", version=f"lwdt2h 1.0 ({COPYRIGHT})")
    args = parser.parse_args()

    if not os.path.exists(args.input):
        print(f"Error: File {args.input} not found.", file=sys.stderr)
        sys.exit(1)

    input_file = os.path.abspath(args.input)
    base_dir = os.path.abspath(args.basedir) if args.basedir else None
    overlays = [os.path.abspath(path) for path in args.overlay]
    for overlay in overlays:
        if not os.path.exists(overlay):
            print(f"Error: Overlay file {overlay} not found.", file=sys.stderr)
            sys.exit(1)

    try:
        conf = parse_lwdt(
            input_file,
            include_base_dir=base_dir if args.basedir else None,
            overlays=overlays,
        )
    except (OSError, ValueError, RuntimeError) as e:
        print(f"Error: {e}", file=sys.stderr)
        sys.exit(1)

    # Run engine
    engine = Lwdt(conf, prefix=args.prefix)
    try:
        macros = engine.generate_macros(strict=args.strict)
    except ValueError as e:
        print(f"Error: {e}", file=sys.stderr)
        sys.exit(1)

    if engine.errors:
        for e in engine.errors:
            print(f"Error: {e}", file=sys.stderr)
        sys.exit(1)

    if args.check:
        if not args.quiet:
            print("Device tree validation passed.", file=sys.stderr)
        sys.exit(0)

    # Write output (UTC timestamp)
    now = datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%d %H:%M:%S")
    with open(args.output, "w", encoding="utf-8") as f:
        f.write("/* Auto-generated Light-weight Device Tree Hardware Header */\n")
        f.write(f"/* {COPYRIGHT} */\n")
        f.write(f"/* Generated: {now} UTC */\n")
        f.write("/* DO NOT EDIT - generated by lwdt2h.py */\n")
        f.write(f"#pragma once\n")
        f.write("\n".join(macros))

    if not args.quiet:
        print(f"Successfully generated {args.output}", file=sys.stderr)

if __name__ == "__main__":
    main()
