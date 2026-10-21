#!/usr/bin/env python3
"""Generate src/game/acttext.c (the English texts action.c shows) from the fheroes2 sources.

  python3 -I tools/gen_acttext/gen.py [FHEROES2_SRC_DIR] > src/game/acttext.c

Tables: object names (MP2::StringObject) by object type 0..255, artifact names, discovery
texts and descriptions (resource/artifact_info.cpp, ArtifactData::getDescription) by artifact id, spell names (spell/spell.cpp) and levels
(Spell::Level) by spell id. fheroes2 is GPL-2.0-or-later, as is this project."""
import os, re, sys

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.normpath(os.path.join(here, '..', '..'))
src = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, 'ref', 'fheroes2', 'src', 'fheroes2')

def read(p):
    with open(os.path.join(src, p), encoding='utf-8') as f:
        return f.read()

def tokens(text):
    return re.findall(r'R"\((?:.|\n)*?\)"|"(?:[^"\\]|\\.)*"|[A-Za-z_][A-Za-z_0-9:]*|\S', text)

def lit(toks):
    out = ''
    for t in toks:
        if t.startswith('R"('):
            out += t[3:-2]
        elif t.startswith('"'):
            out += bytes(t[1:-1], 'utf-8').decode('unicode_escape')
    return out

def cstr(s):
    if s is None:
        return 'NULL'
    s = s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n')
    return '"' + s + '"'

# --- object types: names from objinfo.h, strings from MP2::StringObject ---
objh = open(os.path.join(root, 'src', 'game', 'objinfo.h'), encoding='utf-8').read()
values = {}
for name, val in re.findall(r'\bOBJ_([A-Z_0-9]+)\s*=\s*(\d+)', objh):
    values[name] = int(val)
mp2 = read('maps/mp2.cpp')
body = mp2[mp2.index('const char * MP2::StringObject'):]
body = body[:body.index('\n}\n')]
names = {}
pending = []
for m in re.finditer(r'case\s+(OBJ_[A-Z_0-9]+)\s*:|return\s+(?:_n?\(\s*)?((?:"(?:[^"\\]|\\.)*"\s*)+)[,);]', body):
    if m.group(1):
        pending.append(m.group(1)[4:])
    else:
        s = lit(tokens(m.group(2)))
        for p in pending:
            names[p] = s
        pending = []
objnames = [None] * 256
for n, v in values.items():
    if v < 128 and n in names:
        objnames[v] = names[n]
for v in range(128, 256):
    objnames[v] = objnames[v - 128]  # StringObject strips OBJ_ACTION_OBJECT_TYPE

# --- artifacts ---
ai = read('resource/artifact_info.cpp')
ai = ai[ai.index('artifactData\n'):]
toks = tokens(ai)
i = toks.index('{') + 1
arts = []
while toks[i] != '}':
    if toks[i] == '{':
        d, i, fields = 1, i + 1, [[]]
        while True:
            t = toks[i]
            if t == '{':
                d += 1
            elif t == '}':
                d -= 1
                if d == 0:
                    break
            if d == 1 and t == ',':
                fields.append([])
            else:
                fields[-1].append(t)
            i += 1
        arts.append((lit(fields[0]), None if 'nullptr' in fields[2] else lit(fields[2])))
    i += 1

# --- artifact descriptions: getDescription with the first bonus (or curse) value ---
arth = read('resource/artifact.h')
aenum = arth[arth.index('UNKNOWN = 0'):arth.index('ARTIFACT_COUNT')]
art_ids = {n: k for k, n in enumerate(re.findall(r'\b([A-Z][A-Z0-9_]*)\b', aenum))}
art_bonus, art_curse = {}, {}
for kind, store in (('bonuses', art_bonus), ('curses', art_curse)):
    for m in re.finditer(r'artifactData\[\s*Artifact::(\w+)\s*\]\.' + kind + r'\.emplace_back\(\s*fheroes2::Artifact\w+Type::(\w+)\s*(?:,\s*([^)\s]+)\s*)?\)', ai):
        store.setdefault(art_ids[m.group(1)], []).append((m.group(2), m.group(3)))
art_desc_raw = []
i = toks.index('{') + 1
while toks[i] != '}':
    if toks[i] == '{':
        d, i, fields = 1, i + 1, [[]]
        while True:
            t = toks[i]
            if t == '{':
                d += 1
            elif t == '}':
                d -= 1
                if d == 0:
                    break
            if d == 1 and t == ',':
                fields.append([])
            else:
                fields[-1].append(t)
            i += 1
        art_desc_raw.append(lit(fields[1]))
    i += 1

# --- spells ---
sp = read('spell/spell.cpp')
tab = sp[sp.index('const std::array<SpellStats, Spell::SPELL_COUNT> spells'):]
tab = tab[:tab.index('} };')]
spell_names = [re.sub(r'^spell\|', '', bytes(n, 'utf-8').decode('unicode_escape'))
               for n in re.findall(r'\{\s*gettext_noop\(\s*"((?:[^"\\]|\\.)*)"\s*\)', tab)]
sph = read('spell/spell.h')
enum = sph[sph.index('NONE = 0'):sph.index('RANDOM,')]
spell_ids = [e for e in re.findall(r'\b([A-Z][A-Z0-9_]*)\b', enum)]
lv = sp[sp.index('int Spell::Level() const'):]
lv = lv[:lv.index('return 0;')]
levels = {}
cur = []
for m in re.finditer(r'case\s+([A-Z0-9_]+)\s*:|return\s+(\d)\s*;', lv):
    if m.group(1):
        cur.append(m.group(1))
    else:
        for c in cur:
            levels[c] = int(m.group(2))
        cur = []

def art_value(v):
    if v and v.startswith('GameStatic::getCastleWallRangedPenalty'):
        return '50'  # GameStatic::getCastleWallRangedPenalty()
    return v if v and re.match(r'^-?\d+$', v) else None

def art_description(n):
    d = art_desc_raw[n].replace('%{name}', arts[n][0])
    b, c = art_bonus.get(n, []), art_curse.get(n, [])
    sp = [v for t, v in b if t == 'ADD_SPELL']
    if sp:
        v = sp[0].replace('Spell::', '')
        if v != 'NONE' and v in spell_ids:
            d = d.replace('%{spell}', spell_names[spell_ids.index(v) - 1])
    elif b and art_value(b[0][1]) is not None:
        d = d.replace('%{count}', art_value(b[0][1]))
    elif c and art_value(c[0][1]) is not None:
        d = d.replace('%{count}', art_value(c[0][1]))
    return d

out = []
w = out.append
w('/* Generated by tools/gen_acttext/gen.py from the fheroes2 sources (GPL-2.0-or-later): the English')
w(' * texts of MP2::StringObject (maps/mp2.cpp), the artifact names, discovery texts and descriptions')
w(' * (resource/artifact_info.cpp) and the spell names and levels (spell/spell.cpp). Do not edit. */')
w('#include "acttext.h"')
w('')
w('#include <stddef.h>')
w('')
w('const char *const acttext_object[256] = {')
for v in range(256):
    w('    %s, /* %d */' % (cstr(objnames[v]), v))
w('};')
w('')
w('const char *const acttext_artifact[ACTTEXT_ARTIFACTS] = {')
for n, (a, _) in enumerate(arts):
    w('    %s, /* %d */' % (cstr(a), n))
w('};')
w('')
w('const char *const acttext_artifact_found[ACTTEXT_ARTIFACTS] = {')
for n, (_, d) in enumerate(arts):
    w('    %s, /* %d */' % (cstr(d), n))
w('};')
w('')
w('const char *const acttext_artifact_desc[ACTTEXT_ARTIFACTS] = {')
for n in range(len(arts)):
    w('    %s, /* %d */' % (cstr(art_description(n)), n))
w('};')
w('')
w('const char *const acttext_spell[ACTTEXT_SPELLS] = {')
w('    "", /* 0 NONE */')
for n, s in enumerate(spell_names[:65]):
    w('    %s, /* %d %s */' % (cstr(s), n + 1, spell_ids[n + 1]))
w('};')
w('')
w('const unsigned char acttext_spell_level[ACTTEXT_SPELLS] = {')
w('    0,')
row = []
for sid in spell_ids[1:66]:
    row.append(str(levels.get(sid, 0)))
for k in range(0, len(row), 20):
    w('    ' + ', '.join(row[k:k + 20]) + ',')
w('};')
if len(arts) != 104 or len(spell_ids) < 66 or len(spell_names) < 65:
    sys.exit('unexpected table sizes: %d artifacts, %d spell ids, %d spell names' % (len(arts), len(spell_ids), len(spell_names)))
print('\n'.join(out))
