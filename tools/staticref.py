import os, sys
PATH = os.environ.get('MORTUUS_DUMP', r'D:\deepseek\other\mortuus_mod\out\dump_main.txt')
TARGET = os.environ.get('TARGET_TYPE', 'DungeonWaves')
cur = None
hits = []
for line in open(PATH, encoding='utf-8', errors='ignore'):
    line = line.rstrip('\n')
    if line.startswith('C\t'):
        p = line.split('\t')
        cur = (p[1], p[2])
    elif line.startswith('F\t'):
        p = line.split('\t')
        if len(p) >= 4 and TARGET in p[3] and '[static]' in line:
            hits.append((cur[1], p[1], p[2], p[3]))
print('static fields of type', TARGET, len(hits))
for h in hits:
    print('  %-45s off=%s name=%s type=%s' % h)
