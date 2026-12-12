import struct, os, subprocess, sys
stub = open(r'build\stub.exe','rb').read()
dll  = open(r'build\MortuusMod.dll','rb').read()
out = stub + b'MORTUUSMOD_PAYLOAD_v1' + struct.pack('<Q', len(dll)) + dll
open(r'dist\MortuusMod.exe','wb').write(out)
print('packed', len(out))

# Auto-sync unified ModHub bundle when available
if os.environ.get('MODHUB_SKIP_SYNC') != '1':
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    hub_build = os.path.normpath(os.path.join(root, '..', '整合', 'tools', 'build.py'))
    if os.path.isfile(hub_build):
        print('[pack] Syncing ModHub bundle...')
        r = subprocess.run([sys.executable, hub_build, '--use-existing-dlls', '--auto-snapshot'], check=False)
        if r.returncode != 0:
            print(f'[pack][warn] ModHub sync returned rc={r.returncode}', file=sys.stderr)

