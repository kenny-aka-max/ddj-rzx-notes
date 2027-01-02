#!/usr/bin/env python3
"""Check the DDJ-RZX control map on a real unit, using ordinary MIDI only.

  press     asks for each named control and says MATCH or DIFFERENT
  discover  press anything; the tool says what the table calls it (Ctrl+C ends)
  light     sends each button message to the unit and asks which light came on

Results are saved after every step and a rerun continues where it stopped.
Close rekordbox first, so that the MIDI port is free.
"""
import argparse, csv, os, re, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
MAP = os.path.normpath(os.path.join(HERE, '..', 'data', 'control-map.csv'))
GROUPS = ('left', 'mixer', 'right', 'screens')
FIELDS = ['mode', 'step', 'prompt', 'expected', 'received', 'result']


def expected(text):
    """'ch1|ch3 NOTE 0x0B' -> {(1,'NOTE',11), (3,'NOTE',11)}"""
    m = re.match(r'(\S+) (NOTE|CC) 0x([0-9A-F]+)', text)
    return {(int(c[2:]), m[2], int(m[3], 16)) for c in m[1].split('|')} if m else set()


def show(key):
    return 'ch%d %s 0x%02X' % key


def load_map(path=MAP):
    with open(path, encoding='utf-8', newline='') as f:
        return list(csv.DictReader(f))


def names_for(key, rows):
    out = []
    for r in rows:
        for column, suffix in (('message', ''), ('shift_message', ' (with SHIFT)')):
            if key in expected(r[column]):
                out.append((r['name'] or 'unnamed %s %s' % (r['kind'], r['index'])) + suffix)
    return out or ['not in the table']


def to_key(msg):
    """Presses and knob moves only: note-off and SysEx are ignored."""
    if msg.type == 'note_on' and msg.velocity:
        return (msg.channel + 1, 'NOTE', msg.note)
    if msg.type == 'control_change':
        return (msg.channel + 1, 'CC', msg.control)
    return None


def collect(port, timeout, settle=0.3):
    for _ in port.iter_pending():
        pass
    seen, first, end = [], None, time.time() + timeout
    while time.time() < end and (first is None or time.time() - first < settle):
        for msg in port.iter_pending():
            k = to_key(msg)
            if k and k not in seen:
                seen.append(k)
                first = first or time.time()
        time.sleep(0.005)
    return seen


def load_results(path):
    if not os.path.exists(path):
        return {}
    with open(path, encoding='utf-8', newline='') as f:
        return {(r['mode'], r['step']): r for r in csv.DictReader(f)}


def save(path, results):
    with open(path + '.tmp', 'w', encoding='utf-8', newline='') as f:
        w = csv.DictWriter(f, fieldnames=FIELDS)
        w.writeheader()
        w.writerows(results.values())
    os.replace(path + '.tmp', path)


def press(port, rows, out, group=None, timeout=10.0, ask=input, say=print):
    results = load_results(out)
    steps = [r for r in rows if r['name'] and (not group or r['group'] == group)]
    steps.sort(key=lambda r: (GROUPS.index(r['group']), r['kind'], int(r['index'], 0)))
    for n, r in enumerate(steps, 1):
        step = '%s:%s' % (r['kind'], r['index'])
        if ('press', step) in results:
            continue
        want = expected(r['message'])
        while True:
            say('\n%d/%d  Press or move: %s   [expect %s]' % (n, len(steps), r['name'], r['message']))
            got = collect(port, timeout)
            # A 14-bit control sends a second CC 0x20 above the first: not a difference.
            extra = [k for k in got if k not in want and not (k[1] == 'CC' and (k[0], 'CC', k[2] - 0x20) in want)]
            result = 'NOTHING' if not got else 'MATCH' if not extra and want & set(got) else 'DIFFERENT'
            say('  ' + result)
            for k in extra:
                say('  received %s = %s' % (show(k), ', '.join(names_for(k, rows))))
            a = ask('  Enter=next  r=redo  s=skip  q=quit: ').strip().lower()
            if a != 'r':
                break
        if a == 'q':
            return
        if a != 's':
            results[('press', step)] = {'mode': 'press', 'step': step, 'prompt': r['name'], 'expected': r['message'],
                                        'received': '; '.join(map(show, got)), 'result': result}
            save(out, results)


def light(port, rows, out, make, group=None, ask=input, say=print):
    results = load_results(out)
    seen = set()
    for r in rows:
        if r['kind'] != 'button' or (group and r['group'] != group):
            continue
        key = min(expected(r['message']))
        if key in seen or ('light', show(key)) in results:
            continue
        seen.add(key)
        while True:
            port.send(make(key, 127))
            a = ask('\nSent %s (%s). What lit up? (text, Enter=nothing, r=again, q=quit): '
                    % (show(key), r['name'] or 'unnamed')).strip()
            port.send(make(key, 0))
            if a.lower() != 'r':
                break
        if a.lower() == 'q':
            return
        results[('light', show(key))] = {'mode': 'light', 'step': show(key), 'prompt': r['name'],
                                         'expected': '', 'received': a, 'result': 'lit' if a else 'nothing'}
        save(out, results)


def self_test():
    class Msg:
        def __init__(self, type, channel, n, v=127):
            self.type, self.channel, self.note, self.control, self.velocity = type, channel, n, n, v

    class Port:
        def __init__(self, batches):
            self.batches, self.calls, self.sent = list(batches), 0, []

        def iter_pending(self):
            self.calls += 1
            # first call of a step drains old input, the second delivers the press
            if self.calls == 2 and self.batches:
                return self.batches.pop(0)
            return []

        def send(self, m):
            self.sent.append(m)

    rows = [{'name': 'A', 'group': 'left', 'kind': 'button', 'index': '0x49', 'message': 'ch1|ch3 NOTE 0x0B', 'shift_message': ''},
            {'name': 'B', 'group': 'mixer', 'kind': 'analog', 'index': '23', 'message': 'ch1 CC 0x13', 'shift_message': ''}]
    assert expected('ch1|ch3 NOTE 0x0B') == {(1, 'NOTE', 11), (3, 'NOTE', 11)}
    assert to_key(Msg('note_on', 0, 11, 0)) is None
    with tempfile.TemporaryDirectory() as d:
        out, quiet = os.path.join(d, 'r.csv'), lambda *a: None
        answers = iter(['r', '', ''])
        port = Port([[Msg('note_on', 0, 12)]])
        port2 = [[Msg('note_on', 2, 11)], [Msg('control_change', 0, 0x13), Msg('control_change', 0, 0x33)]]

        def ask(_):
            a = next(answers)
            port.calls, port.batches = 0, port.batches or [port2.pop(0)] if port2 else []
            return a

        press(port, rows, out, timeout=0.5, ask=ask, say=quiet)
        res = load_results(out)
        assert res[('press', 'button:0x49')]['result'] == 'MATCH', res   # redo replaced the wrong press
        assert res[('press', 'analog:23')]['result'] == 'MATCH', res
        press(port, rows, out, ask=None, say=quiet)                      # resume asks nothing
        lp = Port([])
        light(lp, rows, out, lambda k, v: (k, v), ask=lambda _: 'play', say=quiet)
        assert lp.sent == [((1, 'NOTE', 11), 127), ((1, 'NOTE', 11), 0)]
    print('SELF-TEST OK')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--mode', choices=('press', 'discover', 'light'), default='press')
    ap.add_argument('--group', choices=GROUPS)
    ap.add_argument('--port', default='RZX', help='part of the MIDI port name')
    ap.add_argument('--out', default='rzx_map_capture.csv')
    ap.add_argument('--self-test', action='store_true')
    args = ap.parse_args()
    if args.self_test:
        return self_test()
    import mido
    rows = load_map()

    def find(names):
        for n in names:
            if args.port.lower() in n.lower():
                return n
        sys.exit('No MIDI port containing %r. Ports: %s' % (args.port, names))

    if args.mode == 'light':
        def make(k, v):
            if k[1] == 'NOTE':
                return mido.Message('note_on', channel=k[0] - 1, note=k[2], velocity=v)
            return mido.Message('control_change', channel=k[0] - 1, control=k[2], value=v)
        with mido.open_output(find(mido.get_output_names())) as port:
            light(port, rows, args.out, make, args.group)
        return
    with mido.open_input(find(mido.get_input_names())) as port:
        if args.mode == 'press':
            press(port, rows, args.out, args.group)
            return
        print('Press anything. Ctrl+C to stop.')
        try:
            while True:
                for k in collect(port, 3600):
                    print('%s = %s' % (show(k), ', '.join(names_for(k, rows))))
        except KeyboardInterrupt:
            pass


if __name__ == '__main__':
    main()
