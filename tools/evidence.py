"""Independent, read-only PE/evidence validator and one-time pristine importer.

Only retail files and Ghidra exports cross the project boundary. No old
reconstruction source, test, binary, configuration or behavior is imported.
"""
from __future__ import annotations
import argparse
import bisect
import csv
import hashlib
import json
from pathlib import Path
import shutil
import struct
import zipfile

ROOT = Path(__file__).resolve().parents[1]
PINS = {
    "d3d": ("StuntGP_D3D.exe", "4a1d234ce1f095a427bb7f2f0174294b8c85a8fdbbc29b62a3863156b2f16a1b"),
    "glide": ("StuntGP_Glide.exe", "2c1513cb0438180db0099850d5a449afe1ac5658c89348e49bb952386a872655"),
}

def sha(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()

def rows(p: Path):
    with p.open(encoding="utf-8-sig", newline="") as f:
        return list(csv.DictReader(f))

def require(value, message):
    if not value:
        raise ValueError(message)

class PE:
    def __init__(self, b):
        self.raw = b
        require(b[:2] == b"MZ", "missing DOS signature")
        pe = struct.unpack_from("<I", b, 0x3c)[0]
        require(b[pe:pe+4] == b"PE\0\0", "missing PE signature")
        machine, count, _, _, _, optional, _ = struct.unpack_from("<HHIIIHH", b, pe+4)
        require(machine == 0x14c, "retail input is not x86")
        opt = pe+24
        require(struct.unpack_from("<H", b, opt)[0] == 0x10b, "expected PE32")
        self.base = struct.unpack_from("<I", b, opt+28)[0]
        size, headers = struct.unpack_from("<II", b, opt+56)
        require(size < 32*1024*1024 and headers <= len(b), "invalid PE size")
        self.mapped = bytearray(size)
        self.mapped[:headers] = b[:headers]
        for n in range(count):
            at = opt+optional+n*40
            virtual, rva, raw_size, raw_at = struct.unpack_from("<IIII", b, at+8)
            require(rva+max(virtual, raw_size) <= size and raw_at+raw_size <= len(b), "invalid PE section")
            self.mapped[rva:rva+raw_size] = b[raw_at:raw_at+raw_size]

    def read(self, va, size):
        at = va-self.base
        require(at >= 0 and at+size <= len(self.mapped), f"unmapped VA {va:08x}")
        return bytes(self.mapped[at:at+size])

def validate_variant(root, variant):
    filename, pinned = PINS[variant]
    raw = (root/"evidence/retail"/filename).read_bytes()
    require(sha(raw) == pinned, f"wrong retail EXE: {variant}")
    pe = PE(raw)
    path = root/"evidence/decomp"/variant/"binary"
    meta = {r["key"]: r["value"] for r in rows(path/"metadata.csv")}
    require(meta["executable_sha256"] == pinned, "Ghidra input identity mismatch")
    memory_count = 0
    for r in rows(path/"memory.csv"):
        block = (path/r["file"]).read_bytes()
        require(len(block) == int(r["size"]) and sha(block) == r["sha256"], "memory checksum mismatch")
        if r["name"] == "tdb":  # explicitly synthetic Ghidra thread database
            continue
        require(block == pe.read(int(r["start"],16), len(block)), "Ghidra memory differs from EXE")
        memory_count += len(block)
    instructions = rows(path/"instructions.csv")
    addresses = [int(r["address"],16) for r in instructions]
    previous_end = 0
    for r in instructions:
        va, size = int(r["address"],16), int(r["size"])
        require(0 < size <= 15 and va >= previous_end, "invalid or overlapping instructions")
        require(bytes.fromhex(r["bytes"]) == pe.read(va,size), f"instruction mismatch {va:08x}")
        previous_end = va+size
    spans = {}
    for r in rows(path/"function-ranges.csv"):
        spans.setdefault(r["entry"], []).append((int(r["start"],16), int(r["end"],16)+1))
    functions = rows(path/"functions.csv")
    for f in functions:
        if f["external"] == "true":
            continue
        ranges = sorted(spans[f["entry"]])
        require(all(a < b for a,b in ranges), "empty/reversed function range")
        require(all(ranges[i-1][1] <= ranges[i][0] for i in range(1,len(ranges))), "overlapping function ranges")
        require(any(a <= int(f["entry"],16) < b for a,b in ranges), "entry outside body")
        body = b"".join(pe.read(a,b-a) for a,b in ranges)
        require(len(body) == int(f["size"]) and sha(body) == f["bytes_sha256"], "function bytes mismatch: "+f["entry"])
        instruction_count=sum(bisect.bisect_left(addresses,b)-bisect.bisect_left(addresses,a) for a,b in ranges)
        require(instruction_count==int(f["instruction_count"]),"missing/extra function instructions: "+f["entry"])
    return {"variant":variant,"sha256":pinned,"mapped_bytes_verified":memory_count,
            "instructions_verified":len(instructions),"functions_verified":len(functions),
            "semantic_equivalence_proven":False,"function_discovery_complete":False}

def import_inputs(source, archive):
    lock = ROOT/"evidence/import-lock.json"
    require(not lock.exists(), "Inputs already imported; use verify. Never silently replace evidence.")
    record = {}
    with zipfile.ZipFile(archive) as z:
        names = {n.lower(): n for n in z.namelist()}
        src = source/"reverse-engineering/original/pc"
        inputs = [src/name for name,_ in PINS.values()]
        inputs += sorted((src/"meshdata").glob("*.PMD"))
        inputs += sorted((src/"wads").glob("*.wad"))
        # Validate the entire selection before writing the first retail file.
        for p in inputs:
            rel = p.relative_to(src).as_posix()
            b = p.read_bytes()
            require(b == z.read(names[("game/"+rel).lower()]), "pristine/ZIP mismatch: "+rel)
            if p.name in {n for n,_ in PINS.values()}:
                require(sha(b) == next(h for n,h in PINS.values() if n == p.name), "unknown EXE")
        for p in inputs:
            folder = "evidence/retail" if p.suffix.lower()==".exe" else "data/retail"
            rel = Path(folder)/p.relative_to(src)
            dst = ROOT/rel
            dst.parent.mkdir(parents=True,exist_ok=True)
            shutil.copyfile(p,dst)
            record[rel.as_posix()] = sha(dst.read_bytes())
    for variant in PINS:
        export = source/"reverse-engineering/decomp/output"
        for p in sorted((export/"binary-evidence"/variant).iterdir()):
            if p.is_file():
                dst = ROOT/"evidence/decomp"/variant/"binary"/p.name
                dst.parent.mkdir(parents=True,exist_ok=True)
                shutil.copyfile(p,dst)
                record[dst.relative_to(ROOT).as_posix()] = sha(dst.read_bytes())
        for name in ("decompiled.c","functions.csv","callgraph.csv","imports.csv","program.properties"):
            p = export/variant/name
            dst = ROOT/"evidence/decomp"/variant/name
            shutil.copyfile(p,dst)
            record[dst.relative_to(ROOT).as_posix()] = sha(dst.read_bytes())
    lock.parent.mkdir(exist_ok=True)
    lock.write_text(json.dumps({"schema":1,"archive_sha256":sha(archive.read_bytes()),
        "source_policy":"pristine ZIP-confirmed inputs and Ghidra exports only",
        "files":record},indent=2)+"\n",encoding="utf-8")

def verify(root=ROOT, report_dir=None):
    lock = json.loads((root/"evidence/import-lock.json").read_text(encoding="utf-8"))
    for name, digest in lock["files"].items():
        require(sha((root/name).read_bytes()) == digest, "import drift: "+name)
    results = [validate_variant(root,v) for v in PINS]
    report = {"passed":True,"imported_files_verified":len(lock["files"]),"binaries":results,
              "full_game_complete":False,"old_reconstruction_code_imported":False}
    # The import remains immutable; only generated report placement is selectable.
    from report_paths import report_directory
    destination=report_directory(report_dir or root/"reports",root=root)
    destination.mkdir(parents=True,exist_ok=True)
    (destination/"evidence.json").write_text(json.dumps(report,indent=2)+"\n",encoding="utf-8")
    print(json.dumps(report,indent=2))
    return report

if __name__ == "__main__":
    p=argparse.ArgumentParser()
    p.add_argument("command", choices=["import","verify"])
    p.add_argument("--source", type=Path)
    p.add_argument("--archive", type=Path)
    p.add_argument("--report-dir",type=Path,default=ROOT/"reports")
    a=p.parse_args()
    if a.command=="import":
        require(a.source and a.archive,"import needs --source and --archive")
        import_inputs(a.source,a.archive)
    verify(report_dir=a.report_dir)
