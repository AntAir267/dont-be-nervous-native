# Compares two lockstep dumps and draw logs; prints the first differing frame with the fields or
# draw lines that differ. Usage: lockdiff.py REF_DUMP C_DUMP REF_DRAWS C_DRAWS
import sys

def frames(path):
    out = {}
    for line in open(path, encoding='utf-8'):
        line = line.rstrip('\n')
        head, _, rest = line.partition(' ')
        if rest.startswith('events: '):
            out.setdefault(int(head), {})['events'] = rest[8:]
        else:
            out.setdefault(int(head), {})['state'] = rest
    return out

def draws(path):
    out, cur = {}, None
    for line in open(path, encoding='utf-8'):
        line = line.rstrip('\n')
        if line.startswith('F '):
            cur = int(line[2:]); out[cur] = []
        elif cur is not None:
            out[cur].append(line)
    return out

def fields(state):
    # Split "k=v k=v" where values may contain quoted spaces.
    out, i, key = {}, 0, None
    toks, buf, q = [], '', False
    for ch in state:
        if ch == '"': q = not q
        if ch == ' ' and not q: toks.append(buf); buf = ''
        else: buf += ch
    toks.append(buf)
    for t in toks:
        k, _, v = t.partition('=')
        out[k] = v
    return out

r, c = frames(sys.argv[1]), frames(sys.argv[2])
rd, cd = draws(sys.argv[3]), draws(sys.argv[4])
n = min(len(r), len(c))
print(f'frames: reference {len(r)}, C {len(c)}')
bad = 0
for f in range(n):
    a, b = r.get(f, {}), c.get(f, {})
    msgs = []
    if a.get('state') != b.get('state'):
        fa, fb = fields(a.get('state', '')), fields(b.get('state', ''))
        for k in fa:
            if fa.get(k) != fb.get(k): msgs.append(f'  state {k}: ref {fa.get(k)} | C {fb.get(k)}')
        for k in fb:
            if k not in fa: msgs.append(f'  state {k}: only in C')
    if a.get('events') != b.get('events'):
        msgs.append(f'  events: ref {a.get("events")} | C {b.get("events")}')
    da, db = rd.get(f, []), cd.get(f, [])
    if da != db:
        for i in range(max(len(da), len(db))):
            x = da[i] if i < len(da) else '(none)'
            y = db[i] if i < len(db) else '(none)'
            if x != y:
                msgs.append(f'  draw {i}: ref {x}\n          C   {y}')
                break
        if len(da) != len(db): msgs.append(f'  draw count: ref {len(da)} | C {len(db)}')
    if msgs:
        bad += 1
        if bad <= 3:
            print(f'frame {f} differs:'); print('\n'.join(msgs[:12]))
# The reference exits at the frame limit before drawing its last frame, so it may hold one fewer.
counts_ok = len(r) == len(c) or len(r) == len(c) - 1
print(f'LOCKSTEP OK: all {n} frames match' if not bad and counts_ok else f'LOCKSTEP FAIL: {bad} frames differ')
