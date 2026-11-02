"""Private owner protocol resource policies; no recovered game behavior."""
from dataclasses import dataclass
from evidence import require


MIB = 1024 * 1024


@dataclass(frozen=True)
class WirePolicy:
    version: int
    snapshots: int = 1024
    allocations_per_snapshot: int = 4096
    allocation_bytes: int = 64 * MIB
    payload_bytes: int = 256 * MIB
    claims_per_owner: int = 65536
    aliases_per_snapshot: int = 262144
    label_bytes: int = 512
    allocations_per_file: int | None = None
    claims_per_file: int | None = None
    aliases_per_file: int | None = None
    metadata_bytes: int | None = None
    wire_bytes: int | None = None


LEGACY1, LEGACY2 = WirePolicy(1), WirePolicy(2)
VERSION3 = WirePolicy(3, allocations_per_snapshot=16384,
                      allocations_per_file=65536, claims_per_file=1048576,
                      aliases_per_file=262144, metadata_bytes=64*MIB,
                      wire_bytes=320*MIB)
MAGICS = {b'SGNOWN01': LEGACY1, b'SGNOWN02': LEGACY2, b'SGNOWN03': VERSION3}


def policy_for(version):
    require(type(version) is int and version in (1, 2, 3), 'owner format version')
    return (LEGACY1, LEGACY2, VERSION3)[version-1]


class FileBudget:
    """All format3 counters span every snapshot; failed charges are atomic."""
    def __init__(self, policy):
        self.policy = policy
        self.allocations = self.claims = self.aliases = self.payload = self.metadata = 0

    def charge(self, field, amount):
        limits = {'allocations': self.policy.allocations_per_file,
                  'claims': self.policy.claims_per_file,
                  'aliases': self.policy.aliases_per_file,
                  'payload': self.policy.payload_bytes,
                  'metadata': self.policy.metadata_bytes}
        require(field in limits and type(amount) is int and amount >= 0, 'invalid owner budget charge')
        current, limit = getattr(self, field), limits[field]
        require(limit is None or amount <= limit-current, 'owner file '+field+' limit')
        if field in ('payload', 'metadata') and self.policy.wire_bytes is not None:
            require(amount <= self.policy.wire_bytes-self.payload-self.metadata, 'owner file wire-byte limit')
        setattr(self, field, current+amount)
