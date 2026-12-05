"""
The spells the server's C++ scripts cast - for the level cap (docs/LEVELS.md).

A boss's abilities are mostly cast from its C++ script (boss_sindragosa: Frost Breath, Icy Grip ...), not from the
creature's own spell list or its SmartAI, so the server can't see them in its data. This reads the scripts' source:
every creature script name in a .cpp file (CreatureScript("name"), RegisterCreatureAI(name) ...) gets the SPELL_x = id
constants of that file, and those of the headers in its folder (an instance's shared spells). The worldserver reads
the list at startup: a spell only creatures above the cap use is scaled in its data, and its tooltip with it.

The same goes for the procs the game picks in code (a trinket's buff chosen by the wearer's power, Shadowmourne's
Chaos Bane after ten Soul Fragments):
- a spell script (RegisterSpellScript(name), SpellScriptLoader("name") ...) gets the spells its own classes name -
  SPELL_x constants, or ids cast outright - listed under its name (the server finds which spells the script is bound
  to: spell_script_names);
- the proc handlers of Unit.cpp: each `case <spell>:` gets the spells it casts (triggered_spell_id = id,
  CastSpell(..., id, ...)).
The server follows those from the spells of items and enchants above the cap, as it follows the triggers in the data.

Run by tools\\deploy.ps1; by hand:  python tools\\levels\\script_spells.py
Writes repack\\server\\nikocraft_script_spells.txt (script name, spell) and nikocraft_proc_spells.txt (spell, spell it
casts).
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SOURCE = os.path.join(ROOT, 'sylcore', 'SylCore-WoTLK', 'src', 'server')
SCRIPTS = os.path.join(SOURCE, 'scripts')
UNIT = os.path.join(SOURCE, 'game', 'Entities', 'Unit', 'Unit.cpp')
OUT = os.path.join(ROOT, 'repack', 'server', 'nikocraft_script_spells.txt')
PROCS_OUT = os.path.join(ROOT, 'repack', 'server', 'nikocraft_proc_spells.txt')

NAMES = [
    re.compile(r'CreatureScript\s*\(\s*"(\w+)"'),
    re.compile(r'RegisterCreatureAI\w*\s*\(\s*(\w+)'),
]
SPELL = re.compile(r'\bSPELL_\w+\s*=\s*(\d{2,6})\b')
CONSTANT = re.compile(r'\b(SPELL_\w+)\s*=\s*(\d{2,6})\b')
USED = re.compile(r'\b(SPELL_\w+)\b')
# an id cast outright: CastSpell(target, 12345, ...), CastCustomSpell(12345, ...), AddAura(12345, ...)
CAST_ID = re.compile(r'\b(?:CastSpell|CastCustomSpell|AddAura)\s*\(\s*(?:[^,()]*(?:\([^()]*\))?[^,()]*,\s*)?(\d{3,6})\b')
# triggered_spell_id = 12345; trigger_spell_id = ...; a list to pick from: RandomSpells.push_back(12345)
TRIGGERED = re.compile(r'\btrigger(?:ed)?_spell_id\s*=\s*(\d{3,6})\s*;|\bpush_back\s*\(\s*(\d{4,6})\s*\)')
FUNCTION = re.compile(r'^\w[\w\s*&:<>]*\bUnit::\w+\s*\(')
CLASS = re.compile(r'\b(?:class|struct)\s+(\w+)\s*(?:final\s*)?:\s*public\s+(SpellScript|AuraScript|SpellScriptLoader)\b')
REGISTER = [
    (re.compile(r'RegisterSpellScriptWithArgs\s*\(\s*(\w+)\s*,\s*"(\w+)"'), lambda m: (m.group(2), [m.group(1)])),
    (re.compile(r'RegisterSpellAndAuraScriptPairWithArgs\s*\(\s*(\w+)\s*,\s*(\w+)\s*,\s*"(\w+)"'),
     lambda m: (m.group(3), [m.group(1), m.group(2)])),
    (re.compile(r'RegisterSpellScript\s*\(\s*(\w+)\s*\)'), lambda m: (m.group(1), [m.group(1)])),
    (re.compile(r'RegisterSpellAndAuraScriptPair\s*\(\s*(\w+)\s*,\s*(\w+)\s*\)'), lambda m: (m.group(1), [m.group(1), m.group(2)])),
]
LOADER_NAME = re.compile(r'SpellScriptLoader\s*\(\s*"(\w+)"\s*\)')


def read(path):
    with open(path, encoding='utf8', errors='replace') as f:
        return f.read()


def strip_comments(text):
    """The source without comments (string contents kept): ids in comments aren't casts."""
    return re.sub(r'//[^\n]*|/\*.*?\*/', lambda m: '\n' * m.group(0).count('\n'), text, flags=re.S)


def body(text, start):
    """The text of the braces block that opens at or after `start`."""
    open_at = text.find('{', start)
    if open_at < 0:
        return ''
    depth = 0
    for i in range(open_at, len(text)):
        c = text[i]
        if c == '{':
            depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0:
                return text[open_at:i + 1]
    return text[open_at:]


def spell_scripts(text, constants):
    """A file's spell scripts: script name -> the spells its classes name or cast."""
    classes = {}
    for m in CLASS.finditer(text):
        block = body(text, m.end())
        ids = {constants[name] for name in USED.findall(block) if name in constants}
        ids |= {int(i) for i in CAST_ID.findall(block)}
        classes[m.group(1)] = (m.group(2), block, ids)
    scripts = {}
    for pattern, unpack in REGISTER:
        for m in pattern.finditer(text):
            name, members = unpack(m)
            for member in members:
                if member in classes:
                    scripts.setdefault(name, set()).update(classes[member][2])
    # the old way: a loader class with its script classes inside, named in its constructor
    for cls, (kind, block, ids) in classes.items():
        if kind == 'SpellScriptLoader':
            loader = LOADER_NAME.search(block)
            if loader:
                scripts.setdefault(loader.group(1), set()).update(ids)
    return scripts


def unit_procs():
    """Unit.cpp's proc handlers: (spell, spell it casts) - the casts under each run of `case <spell>:` labels."""
    if not os.path.isfile(UNIT):
        return set()
    pairs = set()
    group, open_group = [], False
    for line in strip_comments(read(UNIT)).split('\n'):
        if FUNCTION.match(line):
            group, open_group = [], False   # a new function: nothing carries over
        labels = [int(x) for x in re.findall(r'\bcase\s+(\d{3,6})\s*:', line)]
        if labels:
            if not open_group:
                group = []
            group.extend(labels)
            open_group = True
            rest = re.sub(r'\bcase\s+\d+\s*:', '', line).strip()
            if not rest or rest == '{':
                continue
            line = rest
        elif line.strip() and line.strip() not in ('{', '}'):
            open_group = False
        casts = {int(x) for m in TRIGGERED.findall(line) for x in m if x} | {int(x) for x in CAST_ID.findall(line)}
        pairs |= {(spell, cast) for spell in group for cast in casts if cast != spell}
    return pairs


def main():
    if not os.path.isdir(SCRIPTS):
        print('No scripts at %s - skipped' % SCRIPTS)
        return 0
    pairs = set()
    spell_pairs = set()
    for folder, _, files in os.walk(SCRIPTS):
        header_spells = set()
        header_constants = {}
        for name in files:
            if name.endswith('.h'):
                text = strip_comments(read(os.path.join(folder, name)))
                header_spells |= {int(s) for s in SPELL.findall(text)}
                header_constants.update({k: int(v) for k, v in CONSTANT.findall(text)})
        for name in files:
            if not name.endswith('.cpp'):
                continue
            text = strip_comments(read(os.path.join(folder, name)))
            scripts = {m for pattern in NAMES for m in pattern.findall(text)}
            if scripts:
                spells = {int(s) for s in SPELL.findall(text)} | header_spells
                pairs |= {(script, spell) for script in scripts for spell in spells if spell > 0}
            constants = dict(header_constants)
            constants.update({k: int(v) for k, v in CONSTANT.findall(text)})
            for script, ids in spell_scripts(text, constants).items():
                spell_pairs |= {(script, spell) for spell in ids if spell > 0}
    procs = unit_procs()
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf8', newline='\n') as f:
        f.write('# The spells the C++ creature and spell scripts cast (tools/levels/script_spells.py): script name, spell\n')
        for script, spell in sorted(pairs | spell_pairs):
            f.write('%s\t%d\n' % (script, spell))
    with open(PROCS_OUT, 'w', encoding='utf8', newline='\n') as f:
        f.write('# The spells Unit.cpp\'s proc handlers cast (tools/levels/script_spells.py): spell, spell it casts\n')
        for spell, cast in sorted(procs):
            f.write('%d\t%d\n' % (spell, cast))
    print('Script spells: %d (script, spell) pairs from %d creature scripts, %d from %d spell scripts -> %s' % (
        len(pairs), len({s for s, _ in pairs}), len(spell_pairs), len({s for s, _ in spell_pairs}), OUT))
    print('Proc spells: %d (spell, cast) pairs from Unit.cpp -> %s' % (len(procs), PROCS_OUT))
    return 0


if __name__ == '__main__':
    sys.exit(main())
