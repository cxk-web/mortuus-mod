import sys, re, collections, json

import os
PATH = os.environ.get('MORTUUS_DUMP', r'D:\deepseek\other\mortuus_mod\out\dump.txt')

classes = {}   # name -> dict
order = []
cur = None
image = None
for line in open(PATH, 'r', encoding='utf-8', errors='replace'):
    line = line.rstrip('\n')
    if not line:
        continue
    p = line.split('\t')
    if p[0] == '#IMAGE':
        image = p[1]
        continue
    if p[0] == 'C':
        _, img, full, parent, size, token, flags = p[:7]
        cur = {'image': img, 'full': full, 'parent': parent, 'size': int(size),
               'token': token, 'flags': flags, 'fields': [], 'methods': []}
        classes[full] = cur
        order.append(full)
    elif p[0] == 'F' and cur is not None:
        off, name, ty, flags = p[1], p[2], p[3], p[4]
        static = len(p) > 5 and p[5] == 'static'
        cur['fields'].append({'off': int(off), 'name': name, 'type': ty, 'flags': flags, 'static': static})
    elif p[0] == 'M' and cur is not None:
        rva, name, pc, params, ret, flags, kind = p[1:8]
        cur['methods'].append({'rva': rva, 'name': name, 'pc': int(pc), 'params': params,
                               'ret': ret, 'flags': flags, 'kind': kind})

def cmd_ns():
    ns = collections.Counter()
    for f in classes:
        n = f.rsplit('.', 1)[0] if '.' in f else '(global)'
        ns[n] += 1
    for k, v in ns.most_common(60):
        print(f"{v:5d}  {k}")
    print('total classes', len(classes))

def cmd_find(kw):
    kws = [k.lower() for k in kw]
    hits = [f for f in order if any(k in f.lower() for k in kws)]
    for h in hits:
        c = classes[h]
        print(f"{h:60s} size=0x{c['size']:X} fields={len(c['fields'])} methods={len(c['methods'])} ext={c['parent']}")
    print(len(hits), 'hits')

def cmd_show(name):
    c = classes.get(name)
    if not c:
        cand = [f for f in order if name.lower() in f.lower()]
        print('not found; candidates:', cand[:20])
        return
    print(f"=== {name}  image={c['image']} size=0x{c['size']:X} parent={c['parent']} flags={c['flags']}")
    for f in c['fields']:
        print(f"  F +0x{f['off']:<5X} {f['name']:32s} {f['type']}{'  [static]' if f['static'] else ''}")
    for m in c['methods']:
        print(f"  M {m['rva']:>12s} {m['name']:34s} ({m['params']}) -> {m['ret']}  [{m['kind']}]")

def cmd_parent(ty):
    hits = [f for f in order if ty.lower() in classes[f]['parent'].lower()]
    for h in hits:
        c = classes[h]
        print(f"{h:60s} size=0x{c['size']:X} fields={len(c['fields'])} methods={len(c['methods'])}")
    print(len(hits), 'hits')

def cmd_fieldtype(ty, minf='0'):
    minf = int(minf)
    hits = []
    for f in order:
        c = classes[f]
        if len(c['fields']) < minf:
            continue
        if any(ty.lower() in x['type'].lower() for x in c['fields']):
            hits.append(f)
    for h in hits:
        c = classes[h]
        cnt = sum(1 for x in c['fields'] if ty.lower() in x['type'].lower())
        print(f"{h:60s} size=0x{c['size']:X} fields={len(c['fields'])} methods={len(c['methods'])}  matches={cnt}  ext={c['parent']}")
    print(len(hits), 'hits')

def cmd_nsc(ns):
    hits = [f for f in order if f.rsplit('.', 1)[0] == ns]
    for h in hits:
        c = classes[h]
        print(f"{h:60s} size=0x{c['size']:X} fields={len(c['fields'])} methods={len(c['methods'])} ext={c['parent']}")
    print(len(hits), 'hits')

def cmd_named(pat):
    hits = [f for f in order if re.search(pat, f)]
    for h in hits:
        c = classes[h]
        print(f"{h:60s} size=0x{c['size']:X} fields={len(c['fields'])} methods={len(c['methods'])} ext={c['parent']}")
    print(len(hits), 'hits')

if __name__ == '__main__':
    a = sys.argv[1:]
    if not a or a[0] == 'ns':
        cmd_ns()
    elif a[0] == 'find':
        cmd_find(a[1:])
    elif a[0] == 'show':
        for n in a[1:]:
            cmd_show(n)
    elif a[0] == 'parent':
        cmd_parent(a[1])
    elif a[0] == 'fieldtype':
        cmd_fieldtype(a[1], a[2] if len(a) > 2 else '0')
    elif a[0] == 'nsc':
        cmd_nsc(a[1])
    elif a[0] == 'named':
        cmd_named(a[1])
