import sys, importlib.util

spec = importlib.util.spec_from_file_location('ad', r'D:\deepseek\other\mortuus_mod\tools\analyze_dump.py')
ad = importlib.util.module_from_spec(spec)
sys.argv = ['x']
spec.loader.exec_module(ad)

args = [a for a in sys.argv[1:]]
if not args:
    args = ['bni', 'bvz']
for cls in args:
    c = ad.classes.get(cls)
    if not c:
        print('missing', cls)
        continue
    print('===', cls, 'size=0x%X' % c['size'], 'parent=', c['parent'], 'fields=%d' % len(c['fields']))
    for f in c['fields']:
        if not f['static'] and (f['name'][0].isupper() or '<' in f['name']):
            print('  +0x%03X %-34s %s' % (f['off'], f['name'], f['type']))
    print('  --- statics named:')
    for f in c['fields']:
        if f['static'] and f['name'][0].isupper():
            print('  S      %-34s %s' % (f['name'], f['type']))
    print('  --- methods named:')
    for m in c['methods']:
        if not (m['name'][0].islower() and len(m['name']) <= 4):
            print('  M %10s %-30s (%s) -> %s [%s]' % (m['rva'], m['name'], m['params'], m['ret'], m['kind']))
