"""Strict decoder for output-only SGNOWN01 native owner/alias captures.

All physical bytes remain in the comparison image. Origin claims are provenance
metadata, never masks. No decoded value is imported into a native Session.
"""
import argparse
from bisect import bisect_right
import dataclasses
import json
import struct
from pathlib import Path
from evidence import require, sha
from normal_session_wire_policy import FileBudget, MAGICS, policy_for

MAX_IMAGE_BYTES = 256 * 1024 * 1024


def read_wire(path):
    """Bound format3 file reads before allocating its complete byte buffer.

    Legacy formats keep their historical policy. A growing format3 file is
    bounded by the extra-byte check as well as the initial file-size check.
    """
    with Path(path).open('rb') as stream:
        prefix = stream.read(8)
        require(prefix in MAGICS, 'wrong owner capture schema')
        limit = MAGICS[prefix].wire_bytes
        if limit is None:
            return prefix+stream.read()
        require(stream.seek(0, 2) <= limit, 'owner file wire-byte limit')
        stream.seek(8)
        tail = stream.read(limit-8+1)
        require(len(tail) <= limit-8, 'owner file wire-byte limit')
        return prefix+tail


class Reader:
    def __init__(self, raw, budget=None):
        self.raw, self.at = memoryview(raw), 0
        self.budget = budget

    def take(self, n, *, payload=False):
        require(type(n) is int and 0 <= n <= len(self.raw)-self.at, 'truncated owner capture')
        if self.budget is not None:
            self.budget.charge('payload' if payload else 'metadata', n)
        result = bytes(self.raw[self.at:self.at+n])
        self.at += n
        return result

    def u32(self):
        return struct.unpack('<I', self.take(4))[0]

    def text(self):
        n = self.u32()
        require(0 < n <= 512, 'owner label extent')
        text = self.take(n).decode('utf-8')
        require('\0' not in text, 'owner label NUL')
        return text


@dataclasses.dataclass(frozen=True)
class Claim:
    offset: int
    length: int
    origin: int
    name: str


@dataclasses.dataclass(frozen=True)
class Allocation:
    id: int
    address: int
    name: str
    data: bytes
    claims: tuple

    def origin_at(self, offset):
        require(0 <= offset < len(self.data), 'origin outside owner')
        return next(c for c in reversed(self.claims) if c.offset <= offset < c.offset+c.length)


@dataclasses.dataclass(frozen=True)
class Alias:
    name: str
    address: int
    length: int
    owner_id: int
    owner_offset: int
    one_past: bool


@dataclasses.dataclass(frozen=True)
class Snapshot:
    name: str
    allocations: tuple
    aliases: tuple
    version: int = 1
    _ordered: tuple = dataclasses.field(init=False, repr=False, compare=False)
    _starts: tuple = dataclasses.field(init=False, repr=False, compare=False)

    def __post_init__(self):
        ordered = tuple(sorted(self.allocations, key=lambda a: a.address))
        object.__setattr__(self, '_ordered', ordered)
        object.__setattr__(self, '_starts', tuple(a.address for a in ordered))

    @property
    def allocation_limit(self):
        return policy_for(self.version).allocations_per_snapshot

    def containing(self, address, size):
        require(type(address) is int and type(size) is int and size > 0, 'invalid owner read')
        index = bisect_right(self._starts, address)-1
        if index >= 0:
            owner = self._ordered[index]
            if address+size <= owner.address+len(owner.data):
                return owner
        raise ValueError('read outside explicit allocations: '+hex(address))

    def contains_address(self, address):
        index = bisect_right(self._starts, address)-1
        return index >= 0 and address < self._ordered[index].address+len(self._ordered[index].data)

    def owner(self, id):
        require(type(id) is int and 0 < id <= len(self.allocations), 'unknown alias allocation ID')
        return self.allocations[id-1]

    def read(self, address, size):
        a = self.containing(address, size)
        return a.data[address-a.address:address-a.address+size]

    def dependency(self, address, size):
        """Return the exact named origin for each byte; never infer completeness."""
        a = self.containing(address, size)
        return [(a.name, a.origin_at(address-a.address+i)) for i in range(size)]


def parse(raw):
    magic = bytes(memoryview(raw)[:8])
    require(magic in MAGICS, 'wrong owner capture schema')
    policy = MAGICS[magic]
    require(policy.wire_bytes is None or len(raw) <= policy.wire_bytes, 'owner file wire-byte limit')
    budget = FileBudget(policy)
    r = Reader(raw, budget)
    magic = r.take(8)
    count = r.u32()
    require(0 < count <= policy.snapshots, 'owner snapshot count')
    snapshots, labels = [], set()
    total_bytes = 0
    for _ in range(count):
        name, n = r.text(), r.u32()
        require(name not in labels and 0 < n <= policy.allocations_per_snapshot, 'duplicate snapshot or invalid allocation count')
        budget.charge('allocations', n)
        labels.add(name)
        allocations, names = [], set()
        for i in range(n):
            id, address, allocation_name, size = r.u32(), r.u32(), r.text(), r.u32()
            require(id == i+1 and allocation_name not in names, 'allocation identity/name collision')
            names.add(allocation_name)
            require(address > 0 and 0 < size <= policy.allocation_bytes and address+size <= 2**32, 'allocation extent overflow')
            total_bytes += size
            require(total_bytes <= MAX_IMAGE_BYTES, 'owner capture exceeds aggregate byte limit')
            data, claim_count = r.take(size, payload=True), r.u32()
            require(0 < claim_count <= policy.claims_per_owner, 'owner claim count')
            budget.charge('claims', claim_count)
            claims, overlays = [], []
            partition = False
            partition_bytes = 0
            for c in range(claim_count):
                offset, length, origin, label = r.u32(), r.u32(), r.u32(), r.text()
                require(length > 0 and offset+length <= size and origin in (1, 2, 3, 4), 'invalid origin claim')
                if c == 0:
                    partition = policy.version >= 2 and origin in (2, 3)
                    if not partition:
                        require(offset == 0 and length == size and origin in (1, 2, 4), 'initial claim must cover whole allocation')
                    if origin == 2 and not partition:
                        overlays.append((0, size))
                elif not partition:
                    require(origin in (2, 3, 4), 'duplicate live/relocation ownership')
                    overlays.append((offset, offset+length))
                if partition:
                    require(origin in (2, 3), 'invalid or overlapping live record partition')
                    overlays.append((offset, offset+length))
                    partition_bytes += length
                claims.append(Claim(offset, length, origin, label))
            ordered = sorted(overlays)
            require(all(left[1] <= right[0] for left, right in zip(ordered, ordered[1:])),
                    'invalid or overlapping live record partition' if partition else 'duplicate live/relocation ownership')
            if partition:require(partition_bytes == size, 'unrepresented live record bytes')
            # Physical identity is the allocation label, not its last claim label.
            allocations.append(Allocation(id, address, allocation_name, data, tuple(claims)))
        ordered = sorted(allocations, key=lambda a: a.address)
        require(all(a.address+len(a.data) <= b.address for a, b in zip(ordered, ordered[1:])), 'overlapping physical allocations')
        alias_count = r.u32()
        require(alias_count <= policy.aliases_per_snapshot, 'owner alias count')
        budget.charge('aliases', alias_count)
        aliases, names = [], set()
        snapshot = Snapshot(name, tuple(allocations), (), policy.version)
        for _ in range(alias_count):
            name = r.text()
            address, length, owner_id, offset, one_past = (r.u32() for _ in range(5))
            require(name not in names and one_past in (0, 1), 'alias identity/flag collision')
            names.add(name)
            a = snapshot.owner(owner_id)
            require(offset <= len(a.data) and length <= len(a.data)-offset and a.address+offset == address, 'alias escapes its actual owner')
            require(bool(one_past) == (offset == len(a.data)) and (not one_past or length == 0), 'one-past alias mismatch')
            aliases.append(Alias(name, address, length, owner_id, offset, bool(one_past)))
        one_past_targets = {alias.address for alias in aliases if alias.one_past and alias.length == 0}
        for a in allocations:
            for c in a.claims:
                if c.origin != 3:
                    continue
                require(c.length == 4, 'relocation must contain one source pointer')
                target = struct.unpack_from('<I', a.data, c.offset)[0]
                require(target == 0 or snapshot.contains_address(target) or target in one_past_targets,
                        'relocation target outside registered physical owners and explicit one-past aliases')
        snapshots.append(dataclasses.replace(snapshot, aliases=tuple(aliases)))
    require(r.at == len(r.raw), 'trailing owner capture data')
    require(budget.payload+budget.metadata == len(raw), 'owner framing budget mismatch')
    return tuple(snapshots)


def summary(raw):
    snapshots = parse(raw)
    return {'schema': raw[:8].decode('ascii'), 'sha256': sha(raw), 'complete_normal_parent_codec': False,
            'comparison_masks': False, 'snapshots': [
                {'name': s.name, 'allocations': len(s.allocations), 'bytes': sum(len(a.data) for a in s.allocations),
                 'aliases': len(s.aliases), 'one_past_aliases': sum(a.one_past for a in s.aliases),
                 'owner_names': [a.name for a in s.allocations]} for s in snapshots]}


def main():
    p = argparse.ArgumentParser()
    p.add_argument('capture', type=Path)
    p.add_argument('--out', type=Path)
    args = p.parse_args()
    result = summary(read_wire(args.capture))
    if args.out:
        require(not args.out.exists(), 'fresh decoder report required')
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(result, indent=2)+'\n', encoding='utf-8')
    print(json.dumps(result))


if __name__ == '__main__':
    main()
