"""Check the STM32F401RE ELF and its flash image."""
from pathlib import Path
import struct
import sys

elf = Path(sys.argv[1]).read_bytes()
image = Path(sys.argv[2]).read_bytes()
assert elf[:7] == b"\x7fELF\x01\x01\x01", "expected 32-bit little-endian ELF"
assert struct.unpack_from("<HH", elf, 16) == (2, 40), "expected ARM executable"
start = struct.unpack_from("<I", elf, 32)[0]
size, count, names_index = struct.unpack_from("<HHH", elf, 46)
sections = [struct.unpack_from("<10I", elf, start + index * size) for index in range(count)]


def payload(section):
    return elf[section[4]:section[4] + section[5]]


def name(data, offset):
    return data[offset:data.index(0, offset)].decode("ascii")


names = payload(sections[names_index])
named = {name(names, sec[0]): sec for sec in sections}
symbol_section = named[".symtab"]
strings = payload(sections[symbol_section[6]])
symbols = {name(strings, index): addr for index, addr, _, _, _, section in
           struct.iter_unpack("<IIIBBH", payload(symbol_section)) if index and section}
assert struct.unpack_from("<I", elf, 24)[0] == symbols["Reset_Handler"], "incorrect ELF entry point"
vectors = named[".vectors"]
assert vectors[3] == 0x08000000
vector_data = payload(vectors)
assert image.startswith(vector_data)
assert struct.unpack_from("<I", vector_data)[0] == 0x20018000
handlers = {1: "Reset_Handler", 11: "vPortSVCHandler", 14: "xPortPendSVHandler", 15: "xPortSysTickHandler",
            27: "DMA1_Stream0_IRQHandler", 39: "EXTI9_5_IRQHandler"}
for index, handler in handlers.items():
    value = struct.unpack_from("<I", vector_data, index * 4)[0]
    assert value & 1 and 0x08000000 <= (value & ~1) < 0x08080000
    assert (value & ~1) == (symbols[handler] & ~1), handler
assert symbols["_bss_end"] <= 0x20017800
assert len(image) <= 512 * 1024
print(f"PASS: ARM image, {len(image)} flash bytes, {symbols['_bss_end'] - 0x20000000} static RAM bytes, six vector bindings.")
