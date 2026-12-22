# Writes the scriptdump format from the ILSpy output (work/decomp), to check scriptdump against.
# Usage: python3 -I tools/decomp_script.py work/decomp/Dont_Be_Nervous_Talking_To_Girls/Game1.cs
import re, sys
src = open(sys.argv[1], encoding='utf-8').read()
body = src[src.index('private void Init_Clips()'):src.index('private void Splash_Nav()')]
NAME = '((Gamer)Gamer.SignedInGamers[(PlayerIndex)Primary_Pad]).Gamertag'
clips, maxc = {}, {}
for m in re.finditer(r'Girl\[(\d+)\]\.Clip\[(\d+)\]\.(\w+) = (.*?);\n', body, re.S):
    g, c, f, v = int(m[1]), int(m[2]), m[3], m[4].strip()
    if f.startswith('Response'):
        val = str(int(v))
    else:
        val = ''
        for tok in re.finditer(r'"((?:[^"\\]|\\.)*)"|' + re.escape(NAME) + r'|\s*\+\s*|\s+', v):
            if tok[0].startswith('"'):
                val += re.sub(r'\\(.)', lambda e: {'n': '\n', 't': '\t'}.get(e[1], e[1]), tok[1])
            elif tok[0] == NAME:
                val += '{NAME}'
        if v != 'null' and not val and v != '""':
            raise SystemExit('unparsed: ' + v)
    clips.setdefault((g, c), {})[f] = val
    maxc[g] = max(maxc.get(g, 0), c + 1)
order = ['Talk', 'Option_A', 'Option_B', 'Response_A', 'Response_B', 'Minigame_Question',
         'Minigame_Answer_A', 'Minigame_Answer_B', 'Minigame_Answer_X', 'Minigame_Answer_Y']
for g in range(8):
    for c in range(maxc.get(g, 0)):
        d = clips.get((g, c), {})
        for f in order:
            if f.startswith('Response'):
                print(f'{g} {c} {f}={d.get(f, "0")}')
            elif f in d:
                print(f'{g} {c} {f}={d[f]}')
for g in range(8):
    print(f'count {g} {maxc.get(g, 0)}')
titles = src[src.index('private string[] Titles'):]
titles = titles[titles.index('{') + 1:titles.index('};')]
for i, s in enumerate(re.findall(r'"((?:[^"\\]|\\.)*)"', titles)):
    print(f'title {i} {s}')
