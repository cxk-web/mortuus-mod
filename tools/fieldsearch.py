import sys, os, importlib.util

spec = importlib.util.spec_from_file_location('ad', r'D:\deepseek\other\mortuus_mod\tools\analyze_dump.py')
ad = importlib.util.module_from_spec(spec)
sys.argv = ['x']
spec.loader.exec_module(ad)

pats = [p.lower() for p in _args] if False else []
raw = os.environ.get('SEARCH', '')
pats = [p.strip().lower() for p in raw.split(',') if p.strip()]
for name in ad.order:
    c = ad.classes[name]
    hits = [f for f in c['fields'] if any(p in f['name'].lower() for p in pats)]
    if hits:
        print('=== %s  (image=%s size=0x%X parent=%s)' % (name, c['image'], c['size'], c['parent']))
        for f in hits:
            print('    +0x%03X %-30s %-40s%s' % (f['off'], f['name'], f['type'], ' [static]' if f['static'] else ''))
