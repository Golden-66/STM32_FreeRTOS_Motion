from pathlib import Path
import struct
import sys

elf = Path(sys.argv[1]).read_bytes()
assert elf[:7] == b"\x7fELF\x01\x01\x01", "expected little-endian ELF32"
phoff = struct.unpack_from("<I", elf, 28)[0]
phentsize, phnum = struct.unpack_from("<HH", elf, 42)
flash_base, flash_end = 0x08000000, 0x08080000
chunks = []
for index in range(phnum):
    offset = phoff + index * phentsize
    p_type, p_offset, _, p_paddr, p_filesz, *_ = struct.unpack_from("<8I", elf, offset)
    if p_type == 1 and p_filesz:
        assert flash_base <= p_paddr < p_paddr + p_filesz <= flash_end
        assert p_offset + p_filesz <= len(elf)
        chunks.append((p_paddr - flash_base, elf[p_offset:p_offset + p_filesz]))

chunks.sort()
assert chunks[0][0] == 0
image = bytearray()
for offset, data in chunks:
    assert offset >= len(image), "overlapping flash loads"
    image.extend(b"\xFF" * (offset - len(image)))
    image.extend(data)
Path(sys.argv[2]).write_bytes(image)
