"""Compose independent owner readers, with one final full-image check.

This offline tool cannot qualify a normal-parent execution. The current
producer captures a partial pre-call Session. Missing source owners and raw
observations remain explicit failures of completeness, even when every byte
present in that partial wire agrees. No repair or expected-byte mask is used.
"""
import argparse
import json
from pathlib import Path

from evidence import ROOT, require, sha
from normal_session_owner_codec import parse,read_wire
from normal_session_native_readback import Compare, observations
from normal_session_frame_readback import FrameCompare
from normal_session_race_readback import RaceCompare
from normal_session_camera_readback import CameraCompare
from normal_session_vehicle_visual_readback import VisualCompare
from normal_session_vehicle_physics_readback import PhysicsCompare
from normal_session_vehicle_audio_readback import VehicleAudioCompare
from normal_session_vehicle_parameters_readback import VehicleParametersCompare, UNREPRESENTED


GROUP_FILES = {
    'models': 'native-observations', 'frame': 'native-frame',
    'race': 'native-race', 'camera': 'native-camera', 'visual': 'native-visual',
    'physics': 'native-physics', 'vehicle-audio': 'native-vehicle-audio',
    'vehicle-parameters': 'native-vehicle-parameters',
    'ui': 'native-ui',
}

# These domains are not certified by the current set of readers. Keep them
# explicit until their actual owners, full raw observations and source use
# have been implemented and received; allocated bytes alone cannot close one.
OUTSTANDING_DOMAINS = (
    'remaining per-car contact/AI owners and required parameter producers',
    'lighting, particle and animation globals',
    'complete UI/font/submission storage including font scratch',
    'complete original 4425D0 source read/write frontier',
)


def merge_native_hosts(base, hosts):
    """Publish a reader's byte-preserving native views without hiding aliases.

    Native records with different source strides must be published as member
    spans, never as one linear range across the containing compact structure.
    """
    current = list(base.hosts)
    for host, end, source, name in hosts:
        require(type(host) is int and type(end) is int and type(source) is int and
                0 < host < end <= 2**64 and 0 < source <= 2**32-(end-host),
                'scene native owner extent '+name)
        value = (host, end, source, name)
        if value in current:
            continue
        for other, other_end, guest, label in current:
            if host < other_end and other < end:
                require(source-host == guest-other,
                        'scene conflicting native owners '+name+' / '+label)
        current.append(value)
    base.hosts = current


def crosscheck_camera_physics(camera_result, physics_result):
    """Bind Camera's observed VehicleState* to the separate raw physics bank."""
    physical = physics_result['physics_vehicle_addresses']
    camera = camera_result['vehicle_physics_host_diagnostics']
    require(len(physical) == 6 and all(type(p) is int and 0 < p < 2**64 for p in physical)
            and len(set(physical)) == 6, 'scene physical vehicle identity bank')
    require(camera, 'scene missing Camera vehicle identities')
    for slot, address in camera.items():
        require(type(slot) is int and 0 <= slot < 6 and address == physical[slot],
                'camera points to a different actual physics owner at slot '+str(slot))
    return {'matched_camera_vehicle_slots': sorted(camera),
            'independently_observed_physics_slots': len(physical)}


class SceneCompare:
    def __init__(self, snapshot, groups, root, *, ui_screen_mode='nullable'):
        require(set(groups) == set(GROUP_FILES), 'scene observation groups missing or unexpected')
        self.base = Compare(snapshot, dict(groups['models']), root)
        self.groups = {key: dict(value) for key, value in groups.items()}
        self.ui_screen_mode = ui_screen_mode
        self.executed = False

    def execute(self):
        from normal_session_ui_readback import UiCompare
        require(not self.executed, 'scene decoder is single use')
        self.executed = True
        base, groups = self.base, self.groups
        camera = CameraCompare(base, groups['camera'])
        result = {'models': base.execute(finish=False, camera=camera)}
        result['frame'] = FrameCompare(base, groups['frame']).execute(finish=False)
        race = RaceCompare(base, groups['race'])
        result['race'] = race.execute()
        merge_native_hosts(base, race.hosts)
        result['visual'] = VisualCompare(base, groups['visual']).execute()
        result['physics'] = PhysicsCompare(base, groups['physics']).execute()
        result['vehicle-audio'] = VehicleAudioCompare(base, groups['vehicle-audio']).execute()
        result['vehicle-parameters'] = VehicleParametersCompare(base, groups['vehicle-parameters']).execute()
        result['camera'] = camera.execute()
        result['camera-physics-identity'] = crosscheck_camera_physics(result['camera'], result['physics'])
        merge_native_hosts(base, camera.hosts)
        ui = UiCompare(base, groups['ui'], screen_mode=self.ui_screen_mode)
        result['ui'] = ui.execute()
        unresolved_ui = result['ui']['unresolved_observations']
        unresolved_keys = [value['observation'] for value in unresolved_ui]
        require(len(unresolved_keys) == len(set(unresolved_keys)) and
                not set(unresolved_keys) & ui.used and
                ui.used | set(unresolved_keys) == set(groups['ui']),
                'scene UI observations were ignored, duplicated or misclassified')
        final = base.finalize()
        gaps = {
            'race': result['race']['explicit_unmapped_observations'],
            'camera': result['camera']['explicit_source_gaps'],
            'ui': unresolved_ui,
            'vehicle-parameters': [{'slot': slot, 'address': 0x49a1f8+slot*0x7724+offset, 'bytes': size}
                                   for slot in range(6) for offset, size in UNREPRESENTED],
            'outstanding_domains': list(OUTSTANDING_DOMAINS),
        }
        return {'passed': False, 'status': 'INCOMPLETE_SCENE_CODEC',
                'represented_image_passed': True, 'represented_image': final,
                'components': result, 'unresolved_source_state': gaps,
                'comparison_masks': False, 'complete_normal_parent_codec': False,
                'normal_parent_calls': 0, 'retained_normal_parent_calls': 0,
                'source_executions': 0, 'native_executions': 0, 'gpu_executions': 0}


def read_capture(capture, *, ui_screen_mode='nullable'):
    groups, pins = {}, {}
    for key, prefix in GROUP_FILES.items():
        before = capture/(prefix+'-before.bin')
        after = capture/(prefix+'-after.bin')
        raw_before, raw_after = before.read_bytes(), after.read_bytes()
        require(raw_before == raw_after, 'pre-call export mutated actual '+key+' observations')
        groups[key] = observations(raw_before)
        pins[before.name], pins[after.name] = sha(raw_before), sha(raw_after)
    wire = read_wire(capture/'native-owners.bin')
    require(wire[:8] in (b'SGNOWN02', b'SGNOWN03'), 'scene requires explicit wire version2/3')
    snapshots = parse(wire)
    require(len(snapshots) == 1, 'this producer is a pre-call capture, not a normal call pair')
    result = SceneCompare(snapshots[0], groups, ROOT, ui_screen_mode=ui_screen_mode).execute()
    result.update({'scope': 'OFFLINE_PARTIAL_PRECALL_SCENE_READBACK',
                   'wire_sha256': sha(wire), 'observation_pins': pins})
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('capture', type=Path)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--ui-screen-mode', choices=('nullable', 'legacy-fixed-base'), default='nullable',
                        help='legacy-fixed-base is only for retained captures with neither nullable metadata field')
    args = parser.parse_args()
    require(not args.out.exists(), 'fresh scene readback output')
    try:
        result = read_capture(args.capture, ui_screen_mode=args.ui_screen_mode)
    except Exception as error:
        result = {'passed': False, 'status': 'SCENE_READBACK_REJECTED',
                  'error': str(error), 'complete_normal_parent_codec': False,
                  'normal_parent_calls': 0, 'source_executions': 0, 'native_executions': 0}
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, indent=2)+'\n', encoding='utf-8')
    print(json.dumps(result))
    # Never report successful full-scene qualification while source gaps remain.
    raise SystemExit(0 if result['passed'] else 1)


if __name__ == '__main__':
    main()
