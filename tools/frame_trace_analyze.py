#!/usr/bin/env python3
"""NEW HOST (R34) frame trace / stutter log analysis (diagnostics tool, not game code).

Reads what src/host_frame_trace.cpp writes:
  - the full trace (SGN_TRACE=<file>, CSV rows, see the '#' header of the file), and/or
  - reports/stutter-log.txt and reports/fps-log.txt (the always-on detector).

Prints, separately for race, menu (menus, pause, other scenes) and loading:
  - DISPLAYED frames (DXGI vblanks): average displayed FPS, frame-time percentiles,
    1% / 0.1% low FPS, repeated vblanks and refreshes lost beyond the content rate;
  - stutters by type and their causes ranked by frequency and by total lost refreshes;
  - secondary tick context (passes, tick rate, late ticks, catch-ups, long passes, resyncs, cuts);
  - the worst seconds;
  - for the worst stutters (trace only) the events of the 0.5 s before each one.

Usage:
  python tools/frame_trace_analyze.py <trace.csv> [--top 10] [--context-ms 500]
  python tools/frame_trace_analyze.py <reports dir or stutter-log.txt / fps-log.txt>
"""
import argparse
import csv
import math
import os
import re
import sys
from collections import defaultdict

GROUPS = ('race', 'menu', 'loading')


def group_of(scene):
    if scene == 'race':
        return 'race'
    if scene == 'loading':
        return 'loading'
    return 'menu'


def fnum(text, default=0.0):
    try:
        return float(text)
    except (TypeError, ValueError):
        return default


def percentile(values, p):
    if not values:
        return 0.0
    ordered = sorted(values)
    rank = max(1, math.ceil(p * len(ordered)))
    return ordered[min(len(ordered), rank) - 1]


def low_fps(values, divisor):
    """Average rate over the slowest 1/divisor of the frames (profiler definition)."""
    if not values:
        return 0.0
    ordered = sorted(values, reverse=True)
    k = max(1, len(ordered) // divisor)
    slow = sum(ordered[:k])
    return 1000.0 * k / slow if slow > 0 else 0.0


def ranked(tallies):
    return sorted(tallies.items(), key=lambda kv: (-kv[1][1], -kv[1][0], kv[0]))


# ---------------------------------------------------------------------------
# Full trace
# ---------------------------------------------------------------------------
class Trace:
    def __init__(self, path):
        self.path = path
        self.rows = []  # (t, kind, fields)
        self.frames = []  # F rows
        self.stutters = []  # (row, context)
        self.seconds = []
        self.passes = []
        self.anomalies = []
        self.presents = {}
        self.header = []
        with open(path, newline='', encoding='utf-8', errors='replace') as handle:
            last_x = None
            for line in handle:
                if line.startswith('#'):
                    self.header.append(line.rstrip('\n'))
                    continue
                fields = next(csv.reader([line.rstrip('\r\n')]))
                if not fields:
                    continue
                kind = fields[0]
                t = fnum(fields[1]) if len(fields) > 1 else 0.0
                self.rows.append((t, kind, fields))
                if kind == 'F':
                    self.frames.append(fields)
                elif kind == 'X':
                    last_x = [fields, '']
                    self.stutters.append(last_x)
                elif kind == 'XC' and last_x is not None:
                    last_x[1] = fields[2] if len(fields) > 2 else ''
                elif kind == 'SEC':
                    self.seconds.append(fields)
                elif kind == 'PE':
                    self.passes.append(fields)
                elif kind == 'A':
                    self.anomalies.append(fields)
                elif kind == 'P':
                    self.presents[fields[4]] = fields
        self.rows.sort(key=lambda r: r[0])

    def report(self, top, context_ms):
        out = []
        duration = (self.rows[-1][0] - self.rows[0][0]) / 1000.0 if self.rows else 0.0
        out.append('trace %s: %.1f s, %d rows' % (self.path, duration, len(self.rows)))
        periods = [fnum(r[2][3]) for r in self.rows if r[1] == 'C' and len(r[2]) > 3 and r[2][2] == 'refresh_period_ms']
        refresh = self.refresh_ms()
        if refresh:
            out.append('display refresh period %.4f ms (%.2f Hz, from DXGI SyncQPCTime)%s' %
                       (refresh, 1000.0 / refresh, '; mode changes: %d' % len(periods) if periods else ''))
        timings = defaultdict(int)
        for f in self.frames:
            timings[f[11] if len(f) > 11 else 'dxgi'] += 1
        if timings.get('cpu'):
            out.append('NOTE: %d frames timed from Present calls (DXGI frame statistics unavailable then)' %
                       timings['cpu'])
        out.append('')
        out.extend(self.displayed())
        out.extend(self.stutter_tables())
        out.extend(self.tick_context())
        out.extend(self.worst_seconds())
        out.extend(self.worst_stutters(top, context_ms))
        return '\n'.join(out)

    def refresh_ms(self):
        samples = []
        previous = None
        for t, kind, f in self.rows:
            if kind != 'D' or len(f) < 7 or not f[6].endswith('00000000'):
                continue
            src, sync = int(fnum(f[4])), fnum(f[5])
            if previous and src > previous[0] and sync > previous[1]:
                samples.append((sync - previous[1]) / (src - previous[0]))
            previous = (src, sync)
        return percentile(samples, 0.5) if samples else 0.0

    def displayed(self):
        out = ['== DISPLAYED frames (what the monitor showed; DXGI vblanks) ==']
        per = defaultdict(list)
        repeats = defaultdict(float)
        lost = defaultdict(float)
        for f in self.frames:
            if len(f) < 9:
                continue
            g = group_of(f[2])
            ms = fnum(f[6])
            refreshes = fnum(f[5])
            expected = fnum(f[7])
            per[g].append(ms)
            if f[11:12] != ['cpu'] and refreshes >= 1:
                repeats[g] += max(0.0, round(refreshes) - 1)
                period = ms / refreshes if refreshes > 0 else 0
                if period > 0:
                    lost[g] += max(0.0, round(refreshes - max(1.0, round(expected / period))))
        out.append('%-8s %8s %8s %8s %8s %8s %8s %9s %8s %9s %10s %6s' %
                   ('group', 'frames', 'avg_fps', 'p50_ms', 'p90_ms', 'p99_ms', 'p99.9', 'max_ms', '1%low',
                    '0.1%low', 'repeated', 'lost'))
        for g in GROUPS:
            v = per.get(g)
            if not v:
                continue
            total = sum(v)
            out.append('%-8s %8d %8.1f %8.2f %8.2f %8.2f %8.2f %9.2f %8.1f %9.1f %10d %6d' %
                       (g, len(v), 1000.0 * len(v) / total if total else 0, percentile(v, 0.5),
                        percentile(v, 0.9), percentile(v, 0.99), percentile(v, 0.999), max(v), low_fps(v, 100),
                        low_fps(v, 1000), repeats[g], lost[g]))
        out.append('(repeated = vblanks that showed the same frame again; lost = those beyond the content rate, '
                   'e.g. a 60 Hz menu frame on 4 refreshes at 240 Hz repeats 3 and loses 0)')
        out.append('')
        return out

    def stutter_tables(self):
        out = ['== STUTTERS (autonomous detector) ==']
        by_type = {g: defaultdict(lambda: [0, 0.0]) for g in GROUPS}
        by_cause = {g: defaultdict(lambda: [0, 0.0]) for g in GROUPS}
        for x, _ in self.stutters:
            if len(x) < 9:
                continue
            g = group_of(x[2])
            lost = fnum(x[4])
            by_type[g][x[3]][0] += 1
            by_type[g][x[3]][1] += lost
            by_cause[g][x[8]][0] += 1
            by_cause[g][x[8]][1] += lost
        for g in GROUPS:
            if not by_type[g]:
                continue
            total = sum(c for c, _ in by_type[g].values())
            out.append('%s: %d stutters' % (g, total))
            out.append('  by type:  ' + ', '.join('%s %dx (%.0f lost refreshes)' % (k, c, l)
                                                   for k, (c, l) in ranked(by_type[g])))
            out.append('  causes ranked by lost refreshes, then frequency:')
            for k, (c, l) in ranked(by_cause[g]):
                out.append('    %-26s %5dx  %7.0f lost refreshes  %s' % (k, c, l, CAUSE_HELP.get(k, '')))
            freq = sorted(by_cause[g].items(), key=lambda kv: (-kv[1][0], kv[0]))
            out.append('  causes ranked by frequency: ' + ', '.join('%s %d' % (k, c) for k, (c, _) in freq))
        if not self.stutters:
            out.append('no stutter detected')
        out.append('')
        return out

    def tick_context(self):
        out = ['== secondary context: source ticks and passes ==']
        per = defaultdict(lambda: defaultdict(float))
        for p in self.passes:
            if len(p) < 8:
                continue
            g = group_of(p[2])
            per[g]['passes'] += 1
            per[g]['ticks'] += fnum(p[4])
            per[g]['max_pass'] = max(per[g]['max_pass'], fnum(p[3]))
            per[g]['resync'] += fnum(p[5])
        kinds = defaultdict(lambda: defaultdict(int))
        for a in self.anomalies:
            t = fnum(a[1])
            kinds[self.group_at(t)][a[2]] += 1
        cuts = defaultdict(int)
        for x, _ in self.stutters:
            if len(x) > 3 and x[3] == 'cut':
                cuts[group_of(x[2])] += 1
        for g in GROUPS:
            if g not in per:
                continue
            d = per[g]
            k = kinds[g]
            out.append('%s: %d passes, %d ticks, longest pass %.2f ms; late ticks (>1 ms) %d, catch-up passes %d, '
                       'long passes %d, resyncs %d, tick-rate drops %d, camera cuts %d' %
                       (g, d['passes'], d['ticks'], d['max_pass'], k['late_tick'], k['catch_up'], k['long_pass'],
                        k['resync'], k['tick_rate'], cuts[g]))
        out.append('')
        return out

    def group_at(self, t):
        scene = 'menu'
        for row_t, kind, f in self.rows:
            if row_t > t:
                break
            if kind in ('PB', 'PE') and len(f) > 2:
                scene = f[2]
        return group_of(scene)

    def worst_seconds(self):
        out = ['== worst displayed seconds (by 1% low) ==']
        rows = [s for s in self.seconds if len(s) > 9]
        for g in GROUPS:
            mine = [s for s in rows if group_of(s[2]) == g and fnum(s[3]) > 0]
            if not mine:
                continue
            mine.sort(key=lambda s: fnum(s[4]))
            out.append(g + ':')
            for s in mine[:5]:
                out.append('  t=%9.1f ms  fps %4.0f  1%% low %6.1f  0.1%% low %6.1f  max %6.2f ms  repeated %s lost %s '
                           'stutters %s' % (fnum(s[1]), fnum(s[3]), fnum(s[4]), fnum(s[5]), fnum(s[7]), s[8], s[9],
                                            s[10]))
        out.append('')
        return out

    def worst_stutters(self, top, context_ms, rows_shown=60):
        out = ['== worst %d stutters with the events of the %.0f ms before each ==' % (top, context_ms)]
        items = [(x, c) for x, c in self.stutters if len(x) > 9]
        items.sort(key=lambda xc: (-fnum(xc[0][4]), -fnum(xc[0][5])))
        times = [r[0] for r in self.rows]
        import bisect
        for x, context in items[:top]:
            t = fnum(x[1])
            out.append('')
            out.append('STUTTER t=%.3f ms %s %s lost %s refreshes (ms %s, expected %s, frames %s) cause %s' %
                       (t, x[2], x[3], x[4], x[5], x[6], x[7], x[8]))
            out.append('  ' + x[9])
            if context:
                out.append('  context: ' + context)
            lo = bisect.bisect_left(times, t - context_ms)
            hi = bisect.bisect_right(times, t + 1.0)
            lines = []
            for row_t, kind, f in self.rows[lo:hi]:
                line = describe_row(kind, f)
                if line:
                    lines.append('    %+9.3f  %s' % (row_t - t, line))
            if len(lines) > rows_shown:
                out.append('    ... %d earlier rows of the window omitted (see the trace)' % (len(lines) - rows_shown))
                lines = lines[-rows_shown:]
            out.extend(lines)
        if not items:
            out.append('none')
        return out


def describe_row(kind, f):
    try:
        if kind == 'PB':
            return 'pass begin  scene %s due %s late %s ms presenter %s' % (f[2], f[3] or '-', f[4] or '-', f[6])
        if kind == 'PE':
            return 'pass end    %s ms, ticks %s%s%s' % (f[3], f[4], ' RESYNC' if f[5] == '1' else '',
                                                         ' loading' if len(f) > 7 and f[7] == '1' else '')
        if kind == 'S':
            if fnum(f[4]) >= 0.2 or f[3] == '0':
                return 'scope       %s%s %.3f ms' % ('  ' * int(fnum(f[3])), f[2], fnum(f[4]))
            return None
        if kind == 'SS':
            return 'scopes sum  %s x%s %.3f ms' % (f[2], f[3], fnum(f[4])) if fnum(f[4]) >= 0.2 else None
        if kind == 'V':
            if f[2].startswith(('interp.', 'swap.', 'pacing.')):
                return 'value       %s' % f[2]
            return None
        if kind == 'I':
            return 'pose        alpha %.3f ticks %s/%s state %.3f pose delay %.3f ms%s' % (
                fnum(f[5]), f[6], f[7], fnum(f[4]), fnum(f[8]), ' IN-PASS' if f[9] == '1' else '')
        if kind == 'K':
            if f[13] == '1' or f[14] == '1':
                return 'camera      CUT%s (pair distance %s, turn %s deg)' % (
                    ' (view changed)' if f[14] == '1' else '', f[11], f[12])
            return None
        if kind == 'P':
            return 'Present     %s #%s call %.3f ms status %s%s' % (f[3], f[4], fnum(f[5]), f[6],
                                                                 ' in-pass' if f[9] == '1' else '')
        if kind == 'F':
            return 'DISPLAYED   #%s %s refreshes %.2f ms (expected %.2f) latency %.2f ms path %s' % (
                f[4], f[5], fnum(f[6]), fnum(f[7]), fnum(f[8]), f[9])
        if kind == 'A':
            return 'anomaly     %s %s %s' % (f[2], f[3], f[4] if len(f) > 4 else '')
        if kind == 'L':
            return 'loading frame'
        if kind == 'X':
            return '** STUTTER %s %s (%s)' % (f[3], f[8], f[4])
    except IndexError:
        return None
    return None


CAUSE_HELP = {
    'long_pass': 'a source 60 Hz pass ran longer than the frame period (see its top scopes)',
    'catch_up': 'a pass ran 2+ ticks (it started a tick late) and blocked the presents',
    'resync': 'the 612D00 clock resynchronised (the game fell >0.5 s behind)',
    'scene_transition': 'scene change (loading resources inside the pass)',
    'loading': 'loading screen (445940)',
    'present_blocked': 'the IDXGISwapChain::Present call itself blocked',
    'display_late': 'Presents on time, the frame reached the screen late (GPU, compositor, queue)',
    'pacing_wait': 'the pacing waited (tick / display slot / frame latency / limiter)',
    'texture_upload': 'texture swap / upload work (swap.*, gpu.upload*)',
    'interp_build': 'presenter CPU build / GPU re-projection base',
    'renderer_cpu': 'renderer CPU work (gpu.* scopes)',
    'stage': 'another traced stage',
    'untraced': 'time outside every traced scope (OS scheduling, messages, driver)',
    'source_sleep': "the source's own Sleep (458DE9 after a memory-card operation, e.g. the startup profile load; original)",
    'window_inactive': 'the game window was inactive or minimized: the source paused (legitimate, as the original)',
    'interp_started': 'interpolation started (source frames before)',
    'interp_stopped': 'interpolation stopped: back to source 60 Hz frames',
    'pose_time_mismatch': 'pose sampled for another refresh than the one it was shown on',
    'waiting_for_tick_frame': 'presenter at alpha 1: next canonical frame not ready',
    'interp_restart': 'interpolation restarted without a pair (pose snapped)',
    'shown_as_B': 'frame N shown without interpolation (cut / rejected build)',
    'pair_spans_ticks': 'the interpolated pair spans 2+ ticks (catch-up)',
    'pair_skipped': 'a canonical frame was never paired',
    'cpu_fallback': 'GPU re-projection unavailable, CPU build',
    'source_motion': 'the source camera itself jumped / accelerated (interpolation followed it)',
    'presenter_pose': 'the shown pose left the source path (presenter / pacing)',
    'camera_cut': 'camera cut by the presenter rule (distance / turn)',
    'camera_view_change': 'camera view / controller changed',
    'tick_rate': 'simulation below its nominal tick rate over 1 s',
    'unknown': 'no Present record',
}


# ---------------------------------------------------------------------------
# Detector logs (no trace)
# ---------------------------------------------------------------------------
STUTTER_KEYS = re.compile(r'\| type=(\S+) lost=(\S+) ms=(\S+) scene=(\S+) cause=(\S+)\s*$')
FPS_LINE = re.compile(r'^(\S+) (\S+)\s+displayed\s+(\S+) fps\s+1% low\s+(\S+)\s+0\.1% low\s+(\S+)\s+frame p99\s+(\S+) ms '
                      r'max\s+(\S+) ms\s+repeated vblanks\s+(\d+) \(beyond content rate\s+(\d+)\)\s+stutters\s+(\d+)')


def report_logs(stutter_path, fps_path):
    out = []
    if stutter_path and os.path.exists(stutter_path):
        by_type = {g: defaultdict(lambda: [0, 0.0]) for g in GROUPS}
        by_cause = {g: defaultdict(lambda: [0, 0.0]) for g in GROUPS}
        sessions = 0
        worst = []
        with open(stutter_path, encoding='utf-8', errors='replace') as handle:
            for line in handle:
                if line.startswith('=== session') and 'stutter detector' in line:
                    sessions += 1
                m = STUTTER_KEYS.search(line)
                if not m:
                    continue
                kind, lost, ms, scene, cause = m.group(1), fnum(m.group(2)), fnum(m.group(3)), m.group(4), m.group(5)
                g = group_of(scene)
                by_type[g][kind][0] += 1
                by_type[g][kind][1] += lost
                by_cause[g][cause][0] += 1
                by_cause[g][cause][1] += lost
                worst.append((lost, ms, line.split(' | ctx:')[0].strip()))
        out.append('stutter log %s: %d session(s)' % (stutter_path, sessions))
        for g in GROUPS:
            if not by_type[g]:
                continue
            total = sum(c for c, _ in by_type[g].values())
            out.append('%s: %d stutters; by type: %s' % (g, total, ', '.join(
                '%s %dx/%.0f lost' % (k, c, l) for k, (c, l) in ranked(by_type[g]))))
            for k, (c, l) in ranked(by_cause[g]):
                out.append('    %-26s %5dx  %7.0f lost refreshes  %s' % (k, c, l, CAUSE_HELP.get(k, '')))
        worst.sort(key=lambda w: (-w[0], -w[1]))
        if worst:
            out.append('worst stutters:')
            for lost, ms, text in worst[:10]:
                out.append('  ' + text)
        out.append('')
    if fps_path and os.path.exists(fps_path):
        per = defaultdict(list)
        with open(fps_path, encoding='utf-8', errors='replace') as handle:
            for line in handle:
                m = FPS_LINE.match(line)
                if m and '(partial)' not in line:
                    per[group_of(m.group(2))].append((m.group(1), fnum(m.group(3)), fnum(m.group(4)),
                                                      fnum(m.group(5)), fnum(m.group(7)), int(m.group(9)),
                                                      int(m.group(10))))
        out.append('fps log %s (full seconds only):' % fps_path)
        for g in GROUPS:
            rows = per.get(g)
            if not rows:
                continue
            fps = [r[1] for r in rows]
            out.append('%s: %d s, displayed fps avg %.1f min %.1f; 1%% low worst %.1f median %.1f; 0.1%% low worst %.1f; '
                       'lost refreshes %d; stutters %d' %
                       (g, len(rows), sum(fps) / len(fps), min(fps), min(r[2] for r in rows),
                        percentile([r[2] for r in rows], 0.5), min(r[3] for r in rows), sum(r[5] for r in rows),
                        sum(r[6] for r in rows)))
            for r in sorted(rows, key=lambda r: r[2])[:5]:
                out.append('  %s fps %.1f 1%% low %.1f 0.1%% low %.1f max %.2f ms lost %d stutters %d' %
                           (r[0], r[1], r[2], r[3], r[4], r[5], r[6]))
        out.append('')
    return '\n'.join(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('inputs', nargs='+', help='trace CSV, reports directory, stutter-log.txt or fps-log.txt')
    parser.add_argument('--top', type=int, default=10, help='worst stutters shown with their context')
    parser.add_argument('--context-ms', type=float, default=500.0, help='context before each stutter')
    args = parser.parse_args()
    for path in args.inputs:
        if os.path.isdir(path):
            print(report_logs(os.path.join(path, 'stutter-log.txt'), os.path.join(path, 'fps-log.txt')))
            continue
        name = os.path.basename(path).lower()
        if name.startswith('stutter-log'):
            print(report_logs(path, None))
            continue
        if name.startswith('fps-log'):
            print(report_logs(None, path))
            continue
        with open(path, encoding='utf-8', errors='replace') as handle:
            first = handle.readline()
        if not first.startswith('# StuntGP NEW frame trace'):
            print('%s: not a frame trace (expected the SGN_TRACE CSV header)' % path, file=sys.stderr)
            continue
        print(Trace(path).report(args.top, args.context_ms))


if __name__ == '__main__':
    main()
