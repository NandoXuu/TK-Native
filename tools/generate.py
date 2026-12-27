# Turns a block recording into C files under build/gen.
# The output is derived from your game disc: never share it.
import os
import struct
import sys

PARTS = 16

data = open(sys.argv[1], "rb").read()
blocks = []
offset = 0
while offset + 8 <= len(data):
    address, count = struct.unpack_from("<II", data, offset)
    offset += 8
    if offset + 4 * count > len(data):
        break
    blocks.append((address, struct.unpack_from("<%dI" % count, data, offset)))
    offset += 4 * count

os.makedirs("build/gen", exist_ok=True)
for part in range(PARTS):
    with open("build/gen/part%02d.c" % part, "w") as out:
        out.write('#include "exec.h"\n')
        for index in range(part, len(blocks), PARTS):
            address, words = blocks[index]
            out.write("const uint32_t w%d[] = {%s};\n" % (index, ",".join("0x%08Xu" % w for w in words)))
            out.write("void b%d(Cpu *c)\n{\n" % index)
            for position, word in enumerate(words):
                out.write("STEP(0x%08Xu, 0x%08Xu);\n" % (address + 4 * position, word))
            out.write("}\n")

with open("build/gen/table.c", "w") as out:
    out.write('#include "block.h"\n')
    for index in range(len(blocks)):
        out.write("extern const uint32_t w%d[];\nvoid b%d(Cpu *);\n" % (index, index))
    out.write("const Block generated_blocks[] = {\n")
    for index, (address, words) in enumerate(blocks):
        out.write("{0x%08Xu, %du, w%d, b%d},\n" % (address, len(words), index, index))
    out.write("};\nconst uint32_t generated_block_count = %du;\n" % len(blocks))

print(len(blocks), "blocks,", sum(len(w) for _, w in blocks), "instructions")
