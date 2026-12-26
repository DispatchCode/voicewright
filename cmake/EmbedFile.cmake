# SPDX-License-Identifier: GPL-2.0-only
# Turns a binary file into a C source defining <SYMBOL>[] and <SYMBOL>_size.
file(READ ${INPUT} hex HEX)
string(LENGTH "${hex}" hex_length)
math(EXPR size "${hex_length} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
file(WRITE ${OUTPUT}
    "const unsigned char ${SYMBOL}[] = {${bytes}};\nconst int ${SYMBOL}_size = ${size};\n")
