"""Offline, independent camera observation decoder for loaded nonempty Session.

No C++ mapping is imported. Build CameraCompare before Compare.execute, obtain
expected_pmd_patches(), and apply those explicit patches to the full expected
track PMD before its single whole-owner comparison. Then execute this reader
after model and race-prefix comparison. Gaps remain unrepresented, not masks.
This module neither invokes the game nor qualifies a normal-parent execution.
"""
from dataclasses import dataclass
import json

from evidence import require, sha
from normal_session_native_readback import pack, u32, u64


CONTROLLER_BASE = 0x498248
CONTROLLER_STRIDE = 0x74c
BANK_BASE, BANK_SIZE = 0x4722d8, 32 * 64
ARENA_BASE, ARENA_SIZE = 0x61c7cc, 384 * 64

# Independent source offsets. Values are never parsed out of the C++ adapter.
CAMERA_FIELDS = {
    'active': (0x000, 4), 'mode': (0x004, 4), 'position': (0x008, 16),
    'scale': (0x018, 16), 'target': (0x028, 16), 'up': (0x038, 16),
    'transform-word48': (0x048, 4), 'transform-word54': (0x054, 4),
    'previous-target': (0x068, 16), 'twist': (0x078, 4), 'side': (0x07c, 16),
    'up-axis': (0x08c, 16), 'forward-axis': (0x09c, 16),
    'lens': (0x0b0, 4), 'near-clip': (0x0b4, 4), 'far-factor': (0x0b8, 4),
    'half-width': (0x0bc, 4), 'half-height': (0x0c0, 4), 'velocity': (0x0c4, 16),
    'linear-speed': (0x0d4, 4), 'drift': (0x0d8, 16), 'control-angles': (0x0e8, 12),
    'angular-velocity': (0x0f4, 16), 'angular-acceleration': (0x104, 16),
    'planes': (0x118, 64), 'clip-near': (0x198, 4), 'clip-far': (0x19c, 4),
    'base-lens': (0x1a0, 4), 'collision-bypass-ticks': (0x1a4, 4),
    'stabilized-up': (0x1ac, 16), 'settle-ticks': (0x1bc, 4),
    'speed-lift': (0x1c0, 4), 'height-offset': (0x1c4, 4), 'unknown1c8': (0x1c8, 4),
    'next-mode': (0x1d0, 4), 'pending-follow-setup': (0x1d4, 4),
    'pending-mode': (0x1dc, 4), 'pending-lens': (0x1e0, 4), 'requested-lens': (0x1e4, 4),
}
GLOBAL_FIELDS = {
    'path-speed': (0x499f88, 4), 'path-parameter': (0x499f8c, 4),
    'record-count': (0x499f90, 4), 'authored-cycle': (0x499f94, 4), 'selected-preset': (0x60f020, 4),
    'frame-projection': (0x61c3e8, 64), 'frame-world-view': (0x61c594, 64),
    'inverse-depth-scale': (0x61c534, 4), 'depth-offset': (0x61c538, 4), 'arena-count': (0x6227d0, 4),
    'viewport/width': (0x576b80, 4), 'viewport/height': (0x576b84, 4),
    'viewport/center-pixel-x': (0x576b8c, 4), 'viewport/center-pixel-y': (0x576b90, 4),
    'viewport/center-x': (0x576b94, 4), 'viewport/center-y': (0x576b98, 4),
    'viewport/scale-x': (0x576b9c, 4), 'viewport/scale-y': (0x576ba0, 4),
    'viewport/right-edge': (0x576ba4, 4), 'viewport/bottom-edge': (0x576ba8, 4),
    'viewport/min-x': (0x576bac, 4), 'viewport/min-y': (0x576bb0, 4),
    'viewport/max-x': (0x576bb4, 4), 'viewport/max-y': (0x576bb8, 4),
    'viewport/depth-bits': (0x576bbc, 4), 'viewport/bytes-per-pixel': (0x576bc0, 4),
    'viewport/full-width': (0x576bc4, 4), 'viewport/full-height': (0x576bc8, 4),
    'viewport/cropped': (0x576bd8, 4), 'viewport/selector': (0x576bdc, 4),
    'viewport/split-setting': (0x576be0, 4), 'viewport/origin-x': (0x576be4, 4), 'viewport/origin-y': (0x576be8, 4),
    'viewport/clip-virtual': (0x576c04, 16), 'viewport/clip-screen': (0x576c14, 16), 'viewport/clip-expanded': (0x576c24, 16),
    'viewport/applied-selector': (0x624988, 4), 'viewport/requested-selector': (0x62498c, 4),
    'viewport/ui-scale-x': (0x624990, 4), 'viewport/ui-scale-y': (0x624994, 4),
    'quality/first': (0x624980, 4), 'quality/second': (0x624984, 4), 'quality/legacy-driver-restriction': (0x589e08, 4),
    'light/phase-fast': (0x589df8, 4), 'light/phase-slow': (0x589dfc, 4), 'glare/elements': (0x477b88, 168),
}
DESCRIPTOR_FIELDS = {'id': (0, 4), 'point-index': (4, 4), 'point-count': (8, 4),
                     'opaque': (12, 12), 'length': (24, 4), 'point-offset': (32, 8)}


@dataclass(frozen=True)
class PmdPatch:
    offset: int
    data: bytes
    origin: int
    label: str


@dataclass(frozen=True)
class PmdExpectedPatches:
    model_index: int
    model_identity: int
    guest_base: int
    pmd_sha256: str
    pmd_size: int
    descriptor_offset: int
    descriptor_count: int
    point_offset: int
    point_size: int
    patches: tuple

    def apply(self, model_index, authored_pmd, expected_pmd, occupied_ranges=()):
        """Return a full PMD copy with exact patches, rejecting peer overlaps.

        Call only for this plan's model. occupied_ranges contains (offset,size)
        of other live/relocated writes already placed in expected_pmd. It is a
        provenance collision check, never a comparison mask. Compare all bytes
        of the returned PMD exactly once with the common Compare.
        """
        require(model_index == self.model_index, 'camera patches applied to another model')
        require(len(authored_pmd) == len(expected_pmd) == self.pmd_size and sha(authored_pmd) == self.pmd_sha256,
                'camera expected PMD input identity')
        occupied = tuple(occupied_ranges)
        for at, size in occupied:
            require(type(at) is int and type(size) is int and 0 <= at and 0 < size <= self.pmd_size-at,
                    'camera peer patch extent')
        result = bytearray(expected_pmd)
        for patch in self.patches:
            at, size = patch.offset, len(patch.data)
            require(all(at+size <= begin or begin+length <= at for begin, length in occupied),
                    'camera PMD patch overlaps peer provenance '+patch.label)
            require(result[at:at+size] == authored_pmd[at:at+size], 'camera PMD patch replaces non-authored bytes '+patch.label)
            result[at:at+size] = patch.data
        return bytes(result)


class CameraCompare:
    def __init__(self, base, observations):
        self.base, self.obs = base, dict(observations)
        self.used = set()
        self.plan = None
        self.descriptors = []
        self.hosts = []
        self.gaps, self.native_only = [], []
        self.compared = 0
        self.executed = False

    def get(self, key, size=None, metadata=False):
        require(key in self.obs, 'missing camera observation '+key)
        value = self.obs[key]
        require(size is None or len(value.data) == size, 'camera observation width '+key)
        require(type(value.address) is int and 0 <= value.address < 2**64, 'camera native address width '+key)
        require(value.address == 0 if metadata else value.address > 0, 'camera observation provenance '+key)
        require(value.address+len(value.data) <= 2**64, 'camera native extent overflow '+key)
        self.used.add(key)
        return value

    def number(self, key, metadata=False):
        return u32(self.get(key, 4, metadata).data)

    def wide(self, key, metadata=False):
        return u64(self.get(key, 8, metadata).data)

    def present(self, key):
        value = self.number(key, True)
        require(value in (0, 1), 'camera optional discriminator '+key)
        return bool(value)

    def host(self, begin, size, guest, key):
        require(begin and size and begin+size <= 2**64 and guest+size <= 2**32, 'camera host range '+key)
        for start, end, source, name in self.hosts:
            if begin < end and start < begin+size:
                require(guest-begin == source-start, 'camera native views disagree '+key+' '+name)
        self.hosts.append((begin, begin+size, guest, key))

    def owner(self, address, size, exact=False):
        matches = [a for a in self.base.snapshot.allocations if a.address <= address and address+size <= a.address+len(a.data)]
        require(size > 0 and len(matches) == 1, 'camera missing/ambiguous physical owner '+hex(address))
        owner = matches[0]
        if exact:
            require(owner.address == address and len(owner.data) == size, 'camera physical allocation shape '+hex(address))
        return owner

    def provenance(self, address, data, origin, label):
        owner = self.owner(address, len(data))
        offset = address-owner.address
        for at in range(offset, offset+len(data)):
            claim = owner.origin_at(at)
            require(claim.origin == origin and claim.name == label, 'camera byte provenance '+label)

    def whole(self, key, address, size):
        value = self.get(key, size)
        self.owner(address, size, True)
        self.provenance(address, value.data, 2, key)
        self.base.compare(address, value.data, key)
        self.host(value.address, size, address, key)
        self.compared += size

    def alias(self, name, address, size, owner_address, owner_length, one_past=False):
        require(name in self.base.aliases, 'camera expected alias absent '+name)
        self.base.alias(name, address, size, owner_address=owner_address,
                        owner_length=owner_length, one_past=one_past)

    def pointer(self, name, address, target, extent=0, owner_address=None, owner_length=None):
        require(0 <= target < 2**32 and (target or extent == 0), 'camera target width/extent '+name)
        self.owner(address, 4, True)
        self.provenance(address, pack(target), 3, name)
        self.base.compare(address, pack(target), name)
        self.compared += 4
        if target:
            require(owner_address is not None and owner_length is not None, 'camera pointer lacks explicit physical owner')
            self.alias(name+'/target', target, extent, owner_address, owner_length)

    def already_compared(self, address, data, label, exact=True):
        owner = self.owner(address, len(data), exact)
        offset = address-owner.address
        require(all(self.base.coverage[owner.id][offset:offset+len(data)]), 'camera peer bytes not yet compared '+label)
        require(self.base.snapshot.read(address, len(data)) == data, 'camera shared native/wire bytes differ '+label)
        return owner

    def raw_descriptor(self, key, address=None):
        values = {}
        for name, (offset, size) in DESCRIPTOR_FIELDS.items():
            value = self.get(key+'/'+name, size)
            if address is None and name == 'id':
                address = value.address
            require(value.address == address+offset, 'camera native descriptor member identity '+key+'/'+name)
            values[name] = value.data
        return values

    def expected_pmd_patches(self):
        """Independently derive the one track's complete spline-section writes.

        This reads observations and a pinned imported PMD, never Image bytes or
        C++ offsets, to compute expectations. Idempotent on this immutable copy
        of the observations. Must run before common full-PMD comparison.
        """
        if self.plan is not None:
            return self.plan
        model = self.base.obs
        def scalar(key):
            require(key in model and len(model[key].data) == 4, 'camera missing model identity '+key)
            require(model[key].address == 0, 'camera model identity must be metadata '+key)
            return u32(model[key].data)
        count, track_identity = scalar('model-count'), scalar('track')
        require(2 <= count <= 32 and track_identity, 'camera actual model registry')
        indices = [i for i in range(count) if scalar(f'model/{i}/identity') == track_identity]
        require(len(indices) == 1, 'camera actual track model identity')
        index = indices[0]
        require(f'model/{index}/name' in model, 'camera model name absent')
        name = model[f'model/{index}/name'].data.decode('utf-8')
        require(name and name not in ('.', '..') and not any(c in name for c in '/\\\0'), 'camera model filename')
        imports = json.loads((self.base.root/'evidence/import-lock.json').read_text(encoding='utf-8'))['files']
        candidates = [path for path in imports if path.casefold() == f'data/retail/meshdata/{name}.PMD'.casefold()]
        require(len(candidates) == 1, 'camera track import identity')
        raw = (self.base.root/candidates[0]).read_bytes()
        require(sha(raw) == imports[candidates[0]] and 328 <= len(raw) < 0x400000 and raw[:10] == b'PMD V1.83\0', 'camera pinned PMD')
        observed_track = self.get('camera/track-pmd')
        storage = self.get('camera/splines/storage')
        require(observed_track.data == storage.data == raw, 'camera canonical track backing bytes differ')
        descriptors_address = self.wide('camera/splines/address', True)
        descriptor_count = self.wide('camera/splines/count', True)
        stride = self.number('camera/splines/native-stride', True)
        require(descriptors_address and stride == 40, 'camera descriptor owner requires actual Windows x64 layout')
        descriptor_at, points_at = 328+u32(raw, 0x78), 328+u32(raw, 0x74)
        descriptor_size, points_size = u32(raw, 0x10c), u32(raw, 0x108)
        require(descriptor_size % 28 == 0 and points_size % 16 == 0 and descriptor_count == descriptor_size//28 and descriptor_count > 0,
                'camera loaded nonempty spline domain/shape')
        require(descriptor_at <= len(raw) and descriptor_size <= len(raw)-descriptor_at and points_at <= len(raw) and points_size <= len(raw)-points_at,
                'camera PMD spline section bounds')
        require(points_at+points_size <= descriptor_at or descriptor_at+descriptor_size <= points_at, 'camera PMD spline section overlap')
        require(descriptors_address+descriptor_count*stride <= 2**64, 'camera descriptor native extent overflow')
        owners = [(descriptors_address, descriptor_count*stride), (storage.address, len(storage.data)),
                  (observed_track.address, len(observed_track.data))]
        require(all(a+na <= b or b+nb <= a for i, (a, na) in enumerate(owners) for b, nb in owners[i+1:]),
                'camera canonical descriptors/backing/input must have distinct native allocation owners')
        require(self.wide('camera/splines/point-storage-end', True) == points_at+points_size, 'camera canonical point end')
        base = 0x60000000+index*0x400000
        patches = []
        if points_size:
            patches.append(PmdPatch(points_at, storage.data[points_at:points_at+points_size], 2, 'camera/spline-points'))
        for i in range(descriptor_count):
            key = f'camera/spline/{i}'
            native = self.wide(key+'/address', True)
            require(native == descriptors_address+i*stride, 'camera canonical descriptor array identity')
            d = self.raw_descriptor(key, native)
            at = descriptor_at+i*28
            for label, offset, size in [('id', 0, 4), ('point-index', 4, 4), ('point-count', 8, 4), ('opaque', 12, 12), ('length', 24, 4)]:
                require(d[label] == raw[at+offset:at+offset+size], 'camera descriptor differs from loaded PMD '+key+'/'+label)
            point_index, point_count = u32(d['point-index']), u32(d['point-count'])
            point_offset = u64(d['point-offset'])
            require(point_count > 0 and (point_index+point_count)*16 <= points_size and point_offset == points_at+point_index*16,
                    'camera observed spline point range')
            patches.extend((PmdPatch(at, d['id'], 2, key+'/id'),
                            PmdPatch(at+4, pack(base+point_offset), 3, key+'/points'),
                            PmdPatch(at+8, d['point-count'], 2, key+'/count'),
                            PmdPatch(at+12, d['opaque'], 2, key+'/opaque'),
                            PmdPatch(at+24, d['length'], 2, key+'/length')))
            self.descriptors.append((native, d))
        patches.sort(key=lambda p: p.offset)
        require(all(a.offset+len(a.data) <= b.offset for a, b in zip(patches, patches[1:])), 'overlapping camera expected patches')
        require(sum(len(p.data) for p in patches) == descriptor_size+points_size, 'camera spline section bytes missing')
        self.plan = PmdExpectedPatches(index, track_identity, base, sha(raw), len(raw), descriptor_at, descriptor_count,
                                       points_at, points_size, tuple(patches))
        return self.plan

    def matrix_target(self, token):
        if token == 0:
            return 0, None, None
        if token == 1:
            return 0x61c468, 0x61c468, 64
        require(2 <= token < 2+ARENA_SIZE and (token-2) % 64 == 0, 'camera matrix token outside actual arena')
        return ARENA_BASE+token-2, ARENA_BASE, ARENA_SIZE

    def gap(self, name, address, size, source_evidence):
        require(all(address+size <= a.address or a.address+len(a.data) <= address for a in self.base.snapshot.allocations),
                'camera source gap was allocated without a new qualified reader '+name)
        self.gaps.append({'name': name, 'address': address, 'size': size, 'source_evidence': source_evidence})

    def execute(self):
        require(not self.executed, 'camera comparison already executed')
        plan = self.expected_pmd_patches()
        self.executed = True
        self.hosts = list(self.base.hosts)
        pmd_owner = self.owner(plan.guest_base, plan.pmd_size, True)
        require(all(self.base.coverage[pmd_owner.id]), 'camera patches need full expected PMD comparison first')
        for patch in plan.patches:
            address = plan.guest_base+patch.offset
            self.already_compared(address, patch.data, patch.label, False)
            self.provenance(address, patch.data, patch.origin, patch.label)
        storage = self.get('camera/splines/storage')
        if plan.point_size:
            self.host(storage.address+plan.point_offset, plan.point_size, plan.guest_base+plan.point_offset, 'camera/spline-points')
        for suffix, offset, size in [('descriptor-owner', plan.descriptor_offset, plan.descriptor_count*28), ('point-owner', plan.point_offset, plan.point_size)]:
            self.alias('camera/spline-'+suffix, plan.guest_base+offset, size, plan.guest_base, plan.pmd_size, offset == plan.pmd_size)
        for i, (_, d) in enumerate(self.descriptors):
            self.alias(f'camera/spline/{i}/point-view', plan.guest_base+u64(d['point-offset']), u32(d['point-count'])*16, plan.guest_base, plan.pmd_size)
        self.pointer('camera/spline-root', 0x624474, plan.guest_base+plan.descriptor_offset, plan.descriptor_count*28, plan.guest_base, plan.pmd_size)
        self.owner(0x624498, 4, True)
        self.provenance(0x624498, pack(plan.descriptor_count), 2, 'camera/spline-count')
        self.base.compare(0x624498, pack(plan.descriptor_count), 'camera/spline-count')
        self.compared += 4
        self.whole('camera/records', BANK_BASE, BANK_SIZE)
        bank = self.get('camera/records', BANK_SIZE)
        for key, address, size in [('camera/matrix-arena', ARENA_BASE, ARENA_SIZE), ('camera/shared-identity', 0x61c468, 64)]:
            value = self.get(key, size)
            self.already_compared(address, value.data, key)
            require(self.base.pointer(value.address) == address and self.base.pointer(value.address+size-1) == address+size-1,
                    'camera shared owner uses another native allocation '+key)
            self.host(value.address, size, address, key)
        physics_hosts = {}
        for slot in range(4):
            key, address = f'camera/controller/{slot}/', CONTROLLER_BASE+slot*CONTROLLER_STRIDE
            native = self.wide(key+'address', True)
            require(native == self.get(key+'active', 4).address, 'camera controller root is not its actual active field')
            for name, (offset, size) in CAMERA_FIELDS.items():
                self.whole(key+name, address+offset, size)
            for name, offset in [('world-to-camera', 0x4c), ('camera-to-world', 0x50)]:
                target, owner_at, owner_size = self.matrix_target(self.number(key+name+'-token'))
                self.pointer(key+name, address+offset, target, 64 if target else 0, owner_at, owner_size)
            vehicle = self.number(key+'vehicle-slot')
            require(vehicle < 6, 'camera actual vehicle index')
            physical_host = self.wide(key+'vehicle-physics-address', True)
            require(physical_host and (vehicle not in physics_hosts or physics_hosts[vehicle] == physical_host), 'camera inconsistent vehicle physics identity')
            require(all(other == vehicle or host != physical_host for other, host in physics_hosts.items()), 'camera distinct vehicle slots alias one physics object')
            physics_hosts[vehicle] = physical_host
            vehicle_at = 0x49a1f8+vehicle*0x7724
            prefix = self.owner(vehicle_at, 32, True)
            require(all(self.base.coverage[prefix.id]), 'camera actual vehicle prefix requires race comparison first')
            self.pointer(key+'vehicle', address+0xac, vehicle_at, 4, vehicle_at, 32)
            for name, offset in [('current-record', 0x1cc), ('pending-record', 0x1d8)]:
                present = self.present(key+name+'/present')
                host = self.wide(key+name+'/target-address', True)
                target = 0
                if present:
                    index = self.number(key+name+'/index')
                    require(index < 32 and host == bank.address+index*64, 'camera authored record identity')
                    target = BANK_BASE+index*64
                else:
                    require(host == 0, 'absent camera record has a native target')
                self.pointer(key+name, address+offset, target, 64 if target else 0, BANK_BASE if target else None, BANK_SIZE if target else None)
            target = 0
            if self.present(key+'spline/present'):
                d = self.raw_descriptor(key+'spline/borrowed-descriptor')
                borrowed = self.get(key+'spline/storage')
                require(borrowed.address == storage.address and borrowed.data == storage.data and
                        self.wide(key+'spline/point-storage-end') == plan.point_offset+plan.point_size, 'camera foreign spline backing view')
                matches = [i for i, (_, canonical) in enumerate(self.descriptors) if canonical['id'] == d['id']]
                require(matches and self.present(key+'spline/canonical-found'), 'camera borrowed spline lacks canonical descriptor')
                index = self.wide(key+'spline/canonical-index', True)
                require(index == matches[0] and d == self.descriptors[index][1] and
                        self.wide(key+'spline/canonical-address', True) == self.descriptors[index][0], 'camera canonical spline index/content/host identity')
                target = plan.guest_base+plan.descriptor_offset+index*28
            self.pointer(key+'spline', address+0x1a8, target, 28 if target else 0, plan.guest_base if target else None, plan.pmd_size if target else None)
            for name, size in [('projection', 64), ('camera-to-world-cache', 64), ('world-to-camera-cache', 64), ('inverse-depth-scale', 4), ('depth-offset', 4)]:
                value = self.get(key+'native-only/'+name, size)
                self.native_only.append({'observation': key+'native-only/'+name, 'address': value.address, 'bytes': value.data.hex(), 'source_storage': None})
            for offset, size in [(0x58, 16), (0x114, 4), (0x158, 64)]:
                self.gap(key+f'unrepresented-{offset:x}', address+offset, size, '4025E9..4025FB full74C copy; no native field')
        selected = self.number('camera/current-controller-index')
        require(selected < 4 and self.wide('camera/current-controller-address', True) == self.wide(f'camera/controller/{selected}/address', True),
                'camera selected controller native identity')
        selected_at = CONTROLLER_BASE+selected*CONTROLLER_STRIDE
        self.pointer('camera/current-controller', 0x4722d0, selected_at, 4, selected_at, 4)
        cursor_present = self.present('camera/arena-cursor/present')
        cursor_host = self.wide('camera/arena-cursor/target-address', True)
        cursor = 0
        if cursor_present:
            offset = self.number('camera/arena-cursor/byte-offset')
            require(offset <= ARENA_SIZE and offset % 64 == 0 and cursor_host == self.get('camera/matrix-arena', ARENA_SIZE).address+offset,
                    'camera arena cursor native extent/alignment')
            cursor = ARENA_BASE+offset
            self.alias('camera/arena-cursor-target', cursor, 0, ARENA_BASE, ARENA_SIZE, offset == ARENA_SIZE)
        else:
            require(cursor_host == 0, 'absent camera arena cursor has native target')
        self.owner(0x6227cc, 4, True)
        self.provenance(0x6227cc, pack(cursor), 3, 'camera/arena-cursor')
        self.base.compare(0x6227cc, pack(cursor), 'camera/arena-cursor')
        self.compared += 4
        for name, (address, size) in GLOBAL_FIELDS.items():
            self.whole('camera/'+name, address, size)
        for name, address, size, writer in [
            ('surface-word', 0x576b88, 4, '423044/423056'),
            ('configured-display', 0x576bcc, 12, '42D4C9/42D4D1/42D4D7;44E7A0;44EA60'),
            ('viewport-neighbor-bec', 0x576bec, 24, 'no literal reference; indirect closure unproved'),
            ('viewport-neighbor-c34', 0x576c34, 4, 'no literal reference; indirect closure unproved'),
        ]:
            self.gap(name, address, size, writer)
        require(self.used == set(self.obs), 'unconsumed camera observations '+str(sorted(set(self.obs)-self.used)))
        expected_aliases = {name for name in self.base.aliases if name.startswith('camera/')}
        require(expected_aliases <= self.base.checked_aliases, 'unchecked camera alias '+str(sorted(expected_aliases-self.base.checked_aliases)))
        require(all(all(self.base.coverage[a.id]) for a in self.base.snapshot.allocations if a.name.startswith('camera/')),
                'unchecked camera physical allocation bytes')
        return {'passed': True, 'status': 'OFFLINE_CAMERA_READBACK_NOT_NORMAL_QUALIFICATION',
                'camera_native_observations': len(self.used), 'camera_fixed_source_bytes_compared': self.compared,
                'spline_patch_bytes_in_full_pmd': sum(len(p.data) for p in plan.patches),
                'spline_domain': 'loaded nonempty Session only; pre-load/reset/independent root writes unsupported',
                'explicit_source_gaps': self.gaps, 'native_only_observations': self.native_only,
                'vehicle_physics_host_diagnostics': physics_hosts,
                'vehicle_host_limit': 'stable slot maps source prefix; raw physics host consistency does not establish a whole VehicleState layout',
                'complete_normal_parent_codec': False, 'full_normal_parent_calls': 0,
                'source_executions': 0, 'native_executions': 0, 'gpu_executions': 0}
