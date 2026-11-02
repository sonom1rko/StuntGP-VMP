"""Independent artifact reader. Standard library only; no C++/project imports.

Validates paired gamma/recipe hash bindings and exact camera field equality.
Recipe geometry/commands still require the existing Main-owned binary decoder;
this reader checks the envelope and tick, not full GPU or geometry semantics.
"""
from pathlib import Path
import argparse
import hashlib
import json
import re
import struct


def require(condition, message):
    if not condition:
        raise ValueError(message)


def json_value(data):
    def pairs(rows):
        result = {}
        for key, value in rows:
            require(key not in result, "duplicate JSON key: " + key)
            result[key] = value
        return result
    def invalid(value):
        raise ValueError("nonfinite JSON token: " + value)
    return json.loads(data, object_pairs_hook=pairs, parse_constant=invalid)


def number(value, minimum=0, maximum=(1 << 64)-1):
    require(type(value) is int and minimum <= value <= maximum, "invalid unsigned integer")
    return value


def read_file(path, maximum=128*1024*1024):
    require(path.is_file() and path.stat().st_size <= maximum, "missing or oversized artifact: " + str(path))
    with path.open("rb") as stream:
        data = stream.read(maximum+1)
    require(len(data) <= maximum, "artifact exceeds extent")
    return data


def bound_file(directory, entry, name):
    require(type(entry) is dict and set(entry) == {"file", "sha256", "bytes"}, "invalid file binding")
    require(entry["file"] == name, "unexpected filename")
    require(type(entry["sha256"]) is str and re.fullmatch("[0-9a-f]{64}", entry["sha256"]), "invalid SHA256")
    data = read_file(directory/name)
    require(number(entry["bytes"]) == len(data), "bound byte count differs")
    require(hashlib.sha256(data).hexdigest() == entry["sha256"], "bound file hash differs")
    return data


def validate_front(directory, record_bytes=None):
    directory = Path(directory)
    record = json_value(read_file(directory/"front.json", 1024*1024) if record_bytes is None else record_bytes)
    keys = {"schema", "complete", "role", "recipe", "gamma", "gamma_encoding", "source_tick", "width", "height", "front_image_tag", "resource_epochs", "world_join", "gpu_pixels_or_portable_replay_proven"}
    require(type(record) is dict and set(record) == keys, "front record schema keys differ")
    require(record["schema"] == "sgn.front-recipe-bundle.v1" and record["complete"] is True and record["role"] == "front", "front record incomplete or wrong role")
    require(record["gpu_pixels_or_portable_replay_proven"] is False, "unsupported GPU claim")
    require(record["gamma_encoding"] == "u16le-R256-G256-B256", "wrong gamma encoding")
    number(record["source_tick"]);number(record["width"], 1, (1 << 32)-1);number(record["height"], 1, (1 << 32)-1)
    tag = record["front_image_tag"]
    require(type(tag) is dict and set(tag) == {"value", "scope"} and tag["scope"] == "process-local-nonportable", "invalid image tag scope")
    number(tag["value"], 1)
    require(type(record["resource_epochs"]) is list and 0 < len(record["resource_epochs"]) <= 16, "invalid segment epochs")
    for epoch in record["resource_epochs"]:
        number(epoch)
    recipe = bound_file(directory, record["recipe"], "recipe.bin")
    gamma = bound_file(directory, record["gamma"], "gamma.u16le")
    require(len(gamma) == 1536, "gamma must have exactly 768 U16 words")
    require(len(recipe) >= 29 and recipe[:8] == b"SGNDRCP\0" and recipe[-8:] == b"ENDDRCP\0", "incomplete recipe envelope")
    require(struct.unpack_from("<I", recipe, 8)[0] in (1, 2) and recipe[12] == 1, "recipe version or presence differs")
    require(struct.unpack_from("<Q", recipe, 13)[0] == record["source_tick"], "recipe tick differs from bound front")
    if record["world_join"] is not None:
        join = json_value(bound_file(directory, record["world_join"], "join.json"))
        require(join["schema"] == "sgn.displayed-world-join.v1" and join["complete"] is True, "world join incomplete")
        require(join["recipe"]["sha256"] == record["recipe"]["sha256"] and int(join["recipe"]["bytes"]) == len(recipe), "world join recipe binding differs")
        require(int(join["record"]["source_tick"]) == record["source_tick"], "world join selected tick differs")
    return {"record": record, "gamma": gamma, "gamma_words": struct.unpack("<768H", gamma), "full_recipe_geometry_validated": False}


def decode_camera(data):
    require(len(data) >= 24 and data[:8] == b"SGNCWIT\0", "camera witness magic/extent")
    version, count = struct.unpack_from("<II", data, 8)
    require(version == 1 and 0 < count <= 2048, "camera witness version/count")
    at = 16
    fields = []
    names = set()
    payload = 0
    for _ in range(count):
        require(at+12 <= len(data), "truncated camera field header")
        name_size, byte_size = struct.unpack_from("<IQ", data, at)
        at += 12
        require(0 < name_size <= 512 and byte_size <= 64*1024*1024 and at+name_size+byte_size <= len(data), "camera field extent")
        name = data[at:at+name_size].decode("ascii");at += name_size
        require(name not in names and all(32 <= ord(c) < 127 for c in name), "duplicate or invalid camera field name")
        names.add(name);fields.append((name, data[at:at+byte_size]));at += byte_size;payload += byte_size
        require(payload <= 64*1024*1024, "camera payload extent")
    require(data[at:] == b"ENDCWIT\0", "camera footer/trailing bytes")
    by_name = dict(fields)
    required_sizes = {"front/present": 1, "front/gamma-u16le": 1536, "front/source-tick": 8,
        "front/width": 4, "front/height": 4, "session/readiness": 4, "session/state-address": 8,
        "camera/matrix-arena": 384*16*4, "camera/shared-model-identity": 64,
        "camera/frame-projection": 64, "camera/frame-world-view": 64, "viewport/full-width": 4,
        "viewport/full-height": 4, "host/clock-tick": 8, "host/completed-tick": 8,
        "host/driver-calls": 8, "host/camera-begin-calls": 8, "host/source-captures": 8}
    def add(prefix, names, size=4):
        for name in names.split():
            required_sizes[prefix+name] = size
    def optional(prefix):
        required_sizes[prefix+"/present"] = 1
        flag = by_name.get(prefix+"/present")
        require(flag in (b"\0", b"\1"), "invalid optional flag: " + prefix)
        if flag == b"\1":
            required_sizes[prefix+"/value"] = 4
    add("front/", "commands events logical-device-address segment-count", 8)
    require(len(by_name.get("front/segment-count", b"")) == 8, "front segment count extent")
    segments = struct.unpack("<Q", by_name["front/segment-count"])[0]
    require(0 < segments <= 16, "front segment count range")
    for i in range(segments):
        add(f"front/segment/{i}/", "frame-address sequence-before sequence-after", 8)
        require(by_name.get(f"front/segment/{i}/frame-address") != b"\0"*8, "missing captured front frame")
    add("source/", "simulation-tick frame-pause")
    add("camera/", "current-controller selected-preset authored-cycle path-speed path-parameter bank-count")
    add("camera/", "bank-address matrix-arena-address shared-model-identity-address", 8)
    for i in range(32):
        prefix = f"camera/bank/{i}/"
        add(prefix, "position target up", 16);add(prefix, "lens tracking twist opaque")
    for i in range(4):
        prefix = f"camera/controller/{i}/"
        add(prefix, "address", 8)
        add(prefix, "active vehicle mode twist lens near-clip far-factor half-width half-height collision-bypass-ticks settle-ticks pending-lens speed-lift height-offset requested-lens camera-to-world-reference world-to-camera-reference linear-speed pending-follow-setup")
        add(prefix, "position target previous-target up side velocity drift stabilized-up angular-velocity angular-acceleration", 16)
        add(prefix, "control-angles", 12)
        add(prefix+"native-only/", "projection camera-to-world-cache world-to-camera-cache", 64)
        add(prefix+"native-only/", "inverse-depth-scale depth-offset")
        add(prefix+"lifecycle/", "scale", 16)
        add(prefix+"lifecycle/", "transform48 transform54 clip-near clip-far base-lens unknown1c8 next-mode pending-mode")
        optional(prefix+"lifecycle/current-record");optional(prefix+"lifecycle/pending-record")
        add(prefix+"presentation/", "up-axis forward-axis", 16);add(prefix+"presentation/", "planes", 64)
        add(prefix+"spline/", "present", 1)
        flag = by_name.get(prefix+"spline/present")
        require(flag in (b"\0", b"\1"), "invalid spline presence")
        if flag == b"\1":
            add(prefix+"spline/descriptor/", "id point-index point-count length")
            add(prefix+"spline/descriptor/", "opaque", 12);add(prefix+"spline/descriptor/", "point-offset", 8)
            add(prefix+"spline/", "storage-address storage-size point-storage-end", 8)
            add(prefix+"spline/", "backing-observed", 1)
            observed = by_name.get(prefix+"spline/backing-observed")
            require(observed in (b"\0", b"\1"), "invalid backing observation flag")
            require(by_name.get("session/readiness") in (struct.pack("<I", 0), struct.pack("<I", 1), struct.pack("<I", 2)), "unknown readiness")
            require((observed == b"\1") == (by_name["session/readiness"] == struct.pack("<I", 2)), "backing observation outside ready domain")
            if observed == b"\1":
                require(len(by_name.get(prefix+"spline/storage-size", b"")) == 8, "spline size extent")
                size = struct.unpack("<Q", by_name[prefix+"spline/storage-size"])[0]
                require(size <= 16*1024*1024, "spline backing too large")
                required_sizes[prefix+"spline/backing"] = size
    add("camera/", "inverse-depth-scale depth-offset matrix-count");optional("camera/matrix-cursor")
    add("viewport/", "width height center-pixel-x center-pixel-y center-x center-y scale-x scale-y right-edge bottom-edge min-x min-y max-x max-y depth-bits bytes-per-pixel full-width full-height cropped selector split-setting origin-x origin-y applied-selector requested-selector ui-scale-x ui-scale-y")
    add("viewport/", "clip-virtual clip-screen clip-expanded", 16)
    add("quality/", "first second restriction");add("light/", "phase-fast phase-slow")
    for i in range(7):
        add(f"glare/{i}/", "texture displacement scale step phase color")
    require(set(by_name) == set(required_sizes), "camera field coverage differs; missing or extra owner field")
    for name, size in required_sizes.items():
        require(name in by_name and len(by_name[name]) == size, "missing/wrong camera field: " + name)
    require(by_name["front/present"] == b"\x01", "recovery witness requires selected front")
    require(by_name["session/readiness"] in (struct.pack("<I", 0), struct.pack("<I", 1), struct.pack("<I", 2)), "unknown session readiness")
    return fields


def validate_front_witness_binding(fields, front):
    values = dict(fields)
    require(values["front/gamma-u16le"] == front["gamma"], "camera witness and selected-front gamma differ")
    require(values["front/source-tick"] == struct.pack("<Q", front["record"]["source_tick"]), "camera witness and front tick differ")
    for dimension in ("width", "height"):
        require(values["front/"+dimension] == struct.pack("<I", front["record"][dimension]), "camera witness and front extent differ")


def validate_interval(directory, require_equal=True):
    directory = Path(directory)
    record = json_value(read_file(directory/"recovery.json", 1024*1024))
    keys = {"schema", "complete", "same_process", "process_id", "recovery_serial", "before", "after", "front_before", "front_after", "equal", "retail_oracle_qualified"}
    require(type(record) is dict and set(record) == keys, "recovery record keys differ")
    require(record["schema"] == "sgn.camera-recovery-witness.v1" and record["complete"] is True and record["same_process"] is True, "recovery record incomplete")
    number(record["process_id"], 1, (1 << 32)-1);number(record["recovery_serial"], 1)
    require(record["retail_oracle_qualified"] is False and type(record["equal"]) is bool, "unsupported recovery claim")
    before = decode_camera(bound_file(directory, record["before"], "before.bin"))
    after = decode_camera(bound_file(directory, record["after"], "after.bin"))
    for side, fields in (("before", before), ("after", after)):
        encoded = bound_file(directory, record["front_"+side], "front-"+side+"/front.json")
        front = validate_front(directory/("front-"+side), encoded)
        validate_front_witness_binding(fields, front)
    equal = before == after
    require(record["equal"] == equal, "claimed field equality differs from actual bytes")
    if require_equal:
        require(equal, "camera/front fields changed within recovery interval")
    return {"status": "PASS_EXACT_FIELD_AND_PAIRED_GAMMA_BINDINGS" if equal else "OBSERVED_FIELD_DIFFERENCE", "fields": len(before), "equal": equal, "retail_or_GPU_qualification": False, "full_recipe_geometry_validated": False}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kind", choices=("front", "interval"));parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    if args.kind == "interval":
        result = validate_interval(args.directory)
    else:
        value = validate_front(args.directory)
        result = {"status": "PASS_FRONT_BINDINGS", "gamma_bytes": len(value["gamma"]), "source_tick": value["record"]["source_tick"], "full_recipe_geometry_validated": False}
    print(json.dumps(result, indent=2))
