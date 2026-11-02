"""Independent UI owner comparison, with mandatory unresolved font reporting.

UiCompare(base, observations(raw)).execute() compares only represented UI
owners. It does not finalize shared coverage or qualify a normal-parent call.
The orchestrator must reject final qualification while unresolved_observations
is nonempty, and check used keys plus unresolved keys against the input keys.
No exporter, C++ field map, source execution, memory filling or mask is used.
"""
from evidence import require
from normal_session_native_readback import pack, u32, u64


# Independently authored source layout. 72140000 is the private codec's
# relocated heap allocation, not an original fixed-address retail global.
SCREEN_BASE, SCREEN_BYTES = 0x72140000, 256 * 272
MATERIAL_BASE, MATERIAL_BYTES = 0x6227d4, 255 * 28
SCALARS = {
    'material-cache': 0x61c5e4,
    'loading-tile-base': 0x61b628,
    'loading-fade': 0x61b630,
    'second-pause': 0x612958,
    'frame-pause': 0x61294c,
    'hud-block': 0x61299c,
}
# Domain is part of the observation contract: source getters/metadata have no
# native address; direct spans/refs require their full-width native identity.
MAPPED_OBSERVATIONS = {
    'descriptor': (140, 'native'),
    **{name: (4, 'native') for name in SCALARS},
    'star-phases': (40, 'native'),
    'screen-records': (SCREEN_BYTES, 'native'),
    'screen-count': (4, 'native'),
    'screen-base-null': (4, 'metadata'),
    'screen-base-native-address': (8, 'metadata'),
    'physical-material-words': (MATERIAL_BYTES, 'source_words'),
    'physical-material-active': (4, 'metadata'),
    'physical-material-count': (4, 'metadata'),
}
UNRESOLVED_OBSERVATIONS = {
    'font-words': (2 * 0x1ba0, 'source_words',
                   'Complete font records are observed but have no exporter in this codec; raw scratch identities cannot be relocated without actual scratch owners.'),
    'font-scratch-count': (8, 'metadata',
                           'An allocation count does not expose scratch addresses or bytes; the required scratch accessor/owner capture is missing.'),
    'font-index': (160, 'native', 'Actual font index is observed but no corresponding source owner is exported here.'),
    'glyph-map': (256, 'native', 'Actual glyph map is observed but no corresponding source owner is exported here.'),
    'font-current': (4, 'native', 'Actual font selection is observed but no corresponding source owner is exported here.'),
    'font-count': (4, 'native', 'Actual font count is observed but no corresponding source owner is exported here.'),
    'font-digit-advance': (4, 'native', 'Actual digit advance bits are observed but no corresponding source owner is exported here.'),
}


class UiCompare:
    def __init__(self, base, obs, *, screen_mode='nullable'):
        require(screen_mode in ('nullable', 'legacy-fixed-base'), 'unknown UI screen mode')
        self.screen_mode = screen_mode
        self.mapping = dict(MAPPED_OBSERVATIONS)
        if screen_mode == 'legacy-fixed-base':
            # Explicit old evidence contract. New or partial metadata is NOT
            # accepted here, and missing fields never select this mode.
            del self.mapping['screen-base-null']
            del self.mapping['screen-base-native-address']
        self.base, self.obs = base, dict(obs)
        self.used = set()
        self.hosts = []
        self.compared = 0
        self.executed = False

    def observation(self, key, size, domain):
        require(key in self.obs, 'missing UI observation ' + key)
        value = self.obs[key]
        require(isinstance(value.data, bytes) and len(value.data) == size, 'UI observation width ' + key)
        require(type(value.address) is int and 0 <= value.address < 2**64, 'UI native identity width ' + key)
        require(domain in ('native', 'source_words', 'metadata'), 'unknown UI observation domain')
        require(value.address > 0 if domain == 'native' else value.address == 0, 'UI observation domain ' + key)
        if domain == 'native':
            require(value.address + size <= 2**64, 'UI native observation extent ' + key)
        return value

    def mapped(self, key):
        size, domain = self.mapping[key]
        value = self.observation(key, size, domain)
        self.used.add(key)
        return value

    def owner(self, name, address, size, origin):
        matches = [a for a in self.base.snapshot.allocations if a.name == name]
        require(len(matches) == 1, 'missing/duplicate UI owner ' + name)
        owner = matches[0]
        require((owner.address, len(owner.data)) == (address, size), 'UI exact owner address/extent ' + name)
        require(len(owner.claims) == 1, 'UI owner contains overlays ' + name)
        claim = owner.claims[0]
        require((claim.offset, claim.length, claim.origin, claim.name) == (0, size, origin, name),
                'UI exact source origin claim ' + name)
        return owner

    def compare(self, name, address, data, origin=2):
        self.owner(name, address, len(data), origin)
        self.base.compare(address, data, name)
        self.compared += len(data)

    def host(self, begin, size, source, key):
        for old, end, guest, name in list(self.base.hosts) + self.hosts:
            if begin < end and old < begin + size:
                require(source - begin == guest - old, 'UI native/source alias conflict ' + key + ' ' + name)
        self.hosts.append((begin, begin + size, source, 'ui/' + key))

    def live(self, key, address):
        value = self.mapped(key)
        require(self.mapping[key][1] == 'native', 'UI live field lacks native observation')
        self.compare('ui-' + key, address, value.data)
        self.host(value.address, len(value.data), address, key)

    def alias(self, name, address, owner_address, owner_length, one_past=False):
        require(name in self.base.aliases, 'missing UI alias ' + name)
        self.base.alias(name, address, 0, owner_address=owner_address,
                        owner_length=owner_length, one_past=one_past)

    def screen(self):
        records = self.mapped('screen-records')
        count_value = self.mapped('screen-count')
        # These are independent real native owners, even when publication is NULL.
        require(records.address + len(records.data) <= count_value.address or
                count_value.address + 4 <= records.address, 'UI screen/count native owners overlap')
        if self.screen_mode == 'nullable':
            null_word = u32(self.mapped('screen-base-null').data)
            native_base = u64(self.mapped('screen-base-native-address').data)
            require(null_word in (0, 1), 'UI screen NULL flag domain')
            is_null = bool(null_word)
            require(native_base == (0 if is_null else records.address),
                    'UI screen publication does not name the actual retained owner')
        else:
            require('screen-base-null' not in self.obs and 'screen-base-native-address' not in self.obs,
                    'legacy UI screen mode rejects nullable metadata')
            is_null = False
        expected = {'ui-screen-records', 'ui-screen-root', 'ui-screen-count'}
        require({a.name for a in self.base.snapshot.allocations if a.name.startswith('ui-screen-')} == expected,
                'UI screen owner set')
        expected_aliases = set() if is_null else {'ui-screen-root-target'}
        require({a.name for a in self.base.snapshot.aliases if a.name.startswith('ui-screen-')} == expected_aliases,
                'UI screen NULL/live alias set')
        self.live('screen-records', SCREEN_BASE)
        self.live('screen-count', 0x61c604)
        self.compare('ui-screen-root', 0x61c5f0, pack(0 if is_null else SCREEN_BASE), 3)
        if not is_null:
            self.alias('ui-screen-root-target', SCREEN_BASE, SCREEN_BASE, SCREEN_BYTES)
        return {'ui_screen_null': is_null, 'ui_screen_count': u32(count_value.data),
                'ui_screen_mode': self.screen_mode}

    def execute_screen(self):
        """Bounded raw screen capture using the same actual codec comparison.

        Accepts only its explicit owner/observation subset, not fabricated UI
        or font values. Call base.finalize() to verify complete subset coverage.
        """
        require(not self.executed, 'UI screen comparison already executed')
        self.executed = True
        expected = {key for key in self.mapping if key.startswith('screen-')}
        require(set(self.obs) == expected, 'UI screen observation set')
        result = self.screen()
        require(self.used == expected and self.compared == SCREEN_BYTES + 8, 'UI screen complete raw comparison')
        self.base.hosts.extend(self.hosts)
        return dict(result, scope='raw_screen_owners_only', complete_normal_parent_codec=False,
                    normal_parent_qualification_ready=False, source_executions=0, native_executions=0)

    def execute(self):
        require(not self.executed, 'UI comparison already executed; use a fresh reader after failure')
        self.executed = True
        expected_keys = set(self.mapping) | set(UNRESOLVED_OBSERVATIONS)
        require(set(self.obs) == expected_keys, 'UI missing or unexpected observations ' + str(sorted(set(self.obs) ^ expected_keys)))
        # Reject collapsed supposedly distinct direct refs, including unresolved
        # font observations. No source address is assigned to those font spans.
        native = []
        for key, (size, domain) in self.mapping.items():
            value = self.observation(key, size, domain)
            if domain == 'native':
                native.append((value.address, value.address + size, key))
        unresolved = []
        for key, (size, domain, reason) in UNRESOLVED_OBSERVATIONS.items():
            value = self.observation(key, size, domain)
            if domain == 'native':
                native.append((value.address, value.address + size, key))
            unresolved.append({'observation': key, 'reason': reason, 'domain': domain,
                               'byte_count': size, 'native_address': value.address,
                               'raw_bytes_hex': value.data.hex(), 'source_bytes_compared': 0})
        native.sort()
        require(all(a[1] <= b[0] for a, b in zip(native, native[1:])), 'UI distinct raw native owners overlap')

        active = u32(self.mapped('physical-material-active').data)
        count = u32(self.mapped('physical-material-count').data)
        require(active in (0, 1) and count <= 255 and (active or count == 0), 'UI actual material active/count domain')
        screen_result = self.screen() #raw DWORD retention is not draw admission
        expected_owners = {'ui-descriptor', 'ui-screen-records', 'ui-screen-root', 'ui-screen-count',
                           'ui-physical-material-words', 'ui-physical-material-cursor'}
        expected_owners.update('ui-' + key for key in SCALARS)
        expected_owners.update('ui-star-phase-' + str(i) for i in range(10))
        require({a.name for a in self.base.snapshot.allocations if a.name.startswith('ui-')} == expected_owners,
                'UI missing/extra source owners')
        expected_aliases = set() if screen_result['ui_screen_null'] else {'ui-screen-root-target'}
        if active:
            expected_aliases.add('ui-physical-material-cursor-target')
        require({a.name for a in self.base.snapshot.aliases if a.name.startswith('ui-')} == expected_aliases,
                'UI missing/extra aliases or null cursor target')

        self.live('descriptor', 0x576c38)
        for key, address in SCALARS.items():
            self.live(key, address)
        phases = self.mapped('star-phases')
        for i in range(10):
            address = 0x485258 + i * 12
            self.compare('ui-star-phase-' + str(i), address, phases.data[i * 4:i * 4 + 4])
            self.host(phases.address + i * 4, 4, address, 'star-phase-' + str(i))
        materials = self.mapped('physical-material-words')
        # Retain every raw word from all 255 slots, including inactive slots and
        # texture API identity tokens. Getter output has no native owner span.
        self.compare('ui-physical-material-words', MATERIAL_BASE, materials.data)
        cursor = MATERIAL_BASE + count * 28 if active else 0
        self.compare('ui-physical-material-cursor', 0x6243b8, pack(cursor), 3)
        if active:
            # At capacity the target numerically equals the cursor global. Its
            # physical owner is still the material table, with one_past=True.
            self.alias('ui-physical-material-cursor-target', cursor, MATERIAL_BASE, MATERIAL_BYTES, count == 255)
        require(self.used == set(self.mapping), 'UI represented observations not fully compared')
        require(self.used.isdisjoint({x['observation'] for x in unresolved}) and
                self.used | {x['observation'] for x in unresolved} == set(self.obs), 'UI observation accounting')
        require(self.compared == 76988, 'UI represented byte count')
        self.base.hosts.extend(self.hosts)
        return {
            'passed': True,
            'scope': 'represented_ui_owners_only',
            'ui_observations_consumed': len(self.used),
            'ui_source_bytes_compared': self.compared,
            'ui_native_alias_spans': len(self.hosts),
            'ui_physical_material_words_compared': 255 * 7,
            'ui_material_count': count,
            'ui_material_active': bool(active),
            'ui_screen_records_compared': 256,
            **screen_result,
            'ui_aliases_checked': len(expected_aliases),
            'unresolved_observations': unresolved,
            'blocking_gaps': ['Font source-owner export and actual scratch addresses/bytes are not represented by this codec.'],
            'normal_parent_qualification_ready': False,
            'complete_normal_parent_codec': False,
            'comparison_masks': False,
            'normal_parent_calls': 0,
            'source_executions': 0,
            'native_executions': 0,
        }
