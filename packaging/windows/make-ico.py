# L'icona di Windows (sol-daw.ico) dalle PNG di SolIcon: un file .ico con dentro le PNG (16-256 punti)
# python3 packaging/windows/make-ico.py assets/icon
import struct, sys, pathlib

folder = pathlib.Path(sys.argv[1])
sizes = [16, 24, 32, 48, 64, 128, 256]
images = [(folder / f"sol-daw-{s}.png").read_bytes() for s in sizes]
header = struct.pack("<HHH", 0, 1, len(images))
offset = 6 + 16 * len(images)
entries = b""

for size, data in zip(sizes, images):
    side = 0 if size >= 256 else size  # 0 vuol dire 256
    entries += struct.pack("<BBBBHHII", side, side, 0, 0, 1, 32, len(data), offset)
    offset += len(data)

(folder / "sol-daw.ico").write_bytes(header + entries + b"".join(images))
