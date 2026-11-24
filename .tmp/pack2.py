import struct, os
stub = open(r'build\stub.exe','rb').read()
dll  = open(r'build\MortuusMod.dll','rb').read()
out = stub + b'MORTUUSMOD_PAYLOAD_v1' + struct.pack('<Q', len(dll)) + dll
open(r'dist\MortuusMod.exe','wb').write(out)
print('packed', len(out))
