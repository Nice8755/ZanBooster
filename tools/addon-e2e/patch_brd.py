# Test only: ReShade skips the "Microsoft Basic Render Driver" (the only GPU on CI runners).
# Change the device id it compares against (0x8C) so ReShade attaches to the CI device.
import sys
p = sys.argv[1]
b = bytearray(open(p, 'rb').read())
n = 0
i = b.find(b'\x14\x14\x00\x00')
while i >= 0:
    ctx = bytes(b[max(0, i - 8):i + 24])
    j = b.find(b'\x8c\x00\x00\x00', i + 4, i + 40)
    if j >= 0:
        print('site', hex(i), ctx.hex(' '))
        b[j] = 0x8d
        n += 1
    i = b.find(b'\x14\x14\x00\x00', i + 4)
open(p, 'wb').write(b)
print('patched', n)
