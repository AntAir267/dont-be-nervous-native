# Compares assetcheck's tex/font lines with the reference's "texhash" lines (tests/texcompare.sh).
import sys

FMT = {'color': ('Color', 'ColorBgraEXT'), 'dxt1': ('Dxt1',), 'dxt3': ('Dxt3',), 'dxt5': ('Dxt5',)}

c = {}
for line in open(sys.argv[1]):
    w = line.split()
    if not w or w[0] not in ('tex', 'font'):
        continue
    asset = w[1].split('Content/', 1)[1][:-4]
    fields = dict(x.split('=', 1) for x in w if '=' in x)
    if w[0] == 'tex':
        size, fmt = w[2], w[3]
    else:
        size, fmt = fields['tex'], w[-3]
    c[asset] = (w[0], size, fmt, fields.get('levels'), fields.get('hash'))

r = {}
for line in open(sys.argv[2]):
    if line.startswith('texhash '):
        w = line.split()
        r[w[2]] = (w[1], w[3], w[4], w[5].split('=')[1], w[6].split('=')[1])

same = skipped = bad = 0
for a in sorted(set(c) | set(r)):
    if a not in c or a not in r:
        print('only in', 'C' if a in c else 'reference', a)
        bad += 1
        continue
    ck, cs, cf, cl, ch = c[a]
    rk, rs, rf, rl, rh = r[a]
    shape = cs == rs and rf in FMT.get(cf, ()) and cl == rl
    if rh == 'skip':
        skipped += 1
        if not shape:
            bad += 1
            print('DIFF', a, c[a], r[a])
        continue
    if shape and ch == rh:
        same += 1
    else:
        bad += 1
        print('DIFF', a, c[a], r[a])
print(f'textures: {same} byte-identical, {skipped} DXT (shape only), {bad} different')
sys.exit(1 if bad else 0)
