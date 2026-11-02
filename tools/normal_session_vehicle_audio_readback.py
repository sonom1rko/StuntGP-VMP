"""Independent, output-only comparison of actual Session vehicle audio owners.

Compose VehicleAudioCompare(base, observations(raw)).execute() with a fresh
normal_session_native_readback.Compare for each matching capture snapshot.
The raw observations must come from the same Session at the same boundary.
This reader never imports an exporter, runs a game function, creates source
memory, or infers full normal4425D0 coverage from these 528 owned bytes.
"""
from evidence import require
from normal_session_native_readback import u32, u64


# Independently listed (source offset, byte size, native member offset).
# Native offsets describe the pinned VehicleAudioState ABI, not a retail record.
VEHICLE_AUDIO_FIELDS = {
    'horn_handle': (0x2338, 4, 0),
    'fields_233c': (0x233c, 16, 4),
    'effect_hold': (0x234c, 4, 20),
    'field_2350': (0x2350, 4, 24),
    'effect_pending': (0x2354, 4, 28),
    'field_2358': (0x2358, 4, 32),
    'effect_strength': (0x235c, 4, 36),
    'impact_handle': (0x2370, 4, 40),
    'previous_wheel_touched': (0x2374, 4, 44),
    'grip_handle': (0x237c, 4, 48),
    'scrape_handle': (0x2380, 4, 52),
    'rolling_handle': (0x2384, 4, 56),
    'boost_handle': (0x2388, 4, 60),
    'idle_handle': (0x238c, 4, 64),
    'rev_handle': (0x2390, 4, 68),
    'motion_handle': (0x239c, 4, 72),
    'field_7718': (0x7718, 4, 76),
    'field_771c': (0x771c, 4, 80),
    'field_7720': (0x7720, 4, 84),
}


class VehicleAudioCompare:
    def __init__(self, base, observations):
        self.base, self.obs = base, observations
        self.used = set()
        self.hosts = []

    def get(self, key, size):
        require(key in self.obs, 'missing vehicle audio observation ' + key)
        value = self.obs[key]
        require(len(value.data) == size, 'vehicle audio observation width ' + key)
        self.used.add(key)
        return value

    def metadata(self, key, size):
        value = self.get(key, size)
        require(value.address == 0, 'vehicle audio metadata is not a live owner ' + key)
        return u64(value.data) if size == 8 else u32(value.data)

    def execute(self):
        bank = self.metadata('bank/address', 8)
        count = self.metadata('bank/count', 4)
        stride = self.metadata('bank/native-stride', 4)
        require(count == 6 and stride == 88, 'actual vehicle audio bank shape')
        require(0 < bank <= 2**64 - count * stride, 'actual vehicle audio bank address extent')
        snapshot = self.base.snapshot
        owners = {a.name: a for a in snapshot.allocations}
        expected_names = {
            f'vehicle-audio/vehicle/{slot}/{member}'
            for slot in range(6) for member in VEHICLE_AUDIO_FIELDS
        }
        require({name for name in owners if name.startswith('vehicle-audio/')} == expected_names,
                'extra or missing vehicle audio source owners')
        expected_aliases = {name + '/actualNative' for name in expected_names}
        require({a.name for a in snapshot.aliases if a.name.startswith('vehicle-audio/')} == expected_aliases,
                'extra or missing vehicle audio actualNative aliases')
        checked = 0
        for slot in range(6):
            for member, (offset, size, native_offset) in VEHICLE_AUDIO_FIELDS.items():
                key = f'vehicle/{slot}/{member}'
                name = 'vehicle-audio/' + key
                value = self.get(key, size)
                host = bank + slot * stride + native_offset
                require(value.address == host, 'vehicle audio field is not its actual bank member ' + key)
                guest = 0x49a1f8 + slot * 0x7724 + offset
                owner = owners[name]
                require((owner.address, len(owner.data)) == (guest, size),
                        'vehicle audio owner must be exactly one complete member ' + key)
                require(len(owner.claims) == 1, 'vehicle audio member has overlays ' + key)
                claim = owner.claims[0]
                require((claim.offset, claim.length, claim.origin, claim.name) == (0, size, 2, name),
                        'vehicle audio must retain raw live bits without relocation ' + key)
                for begin, end, source, other in list(self.base.hosts) + self.hosts:
                    if host < end and begin < host + size:
                        require(guest - host == source - begin,
                                'vehicle audio native span has conflicting source alias ' + key + ' ' + other)
                # No float conversion and no interpretation/clamping of handles.
                self.base.compare(guest, value.data, name)
                self.base.alias(name + '/actualNative', guest, size,
                                owner_address=guest, owner_length=size, one_past=False)
                self.hosts.append((host, host + size, guest, name))
                checked += size
        require(self.used == set(self.obs), 'unconsumed vehicle audio observations ' + str(sorted(set(self.obs) - self.used)))
        require(checked == 528 and len(self.hosts) == 114, 'incomplete vehicle audio field comparison')
        # Publish independently observed member spans for subsequent readers;
        # the compact native bank has no single linear source-record alias.
        self.base.hosts.extend(self.hosts)
        return {
            'passed': True,
            'vehicle_audio_native_observations': len(self.used),
            'vehicle_audio_source_bytes_compared': checked,
            'vehicle_audio_actual_native_alias_spans': len(self.hosts),
            'vehicle_audio_physical_slots': count,
            'comparison_masks': False,
            'handle_relocations': 0,
            'complete_normal_parent_codec': False,
            'full_normal_parent_calls': 0,
            'source_executions': 0,
            'native_executions': 0,
        }
