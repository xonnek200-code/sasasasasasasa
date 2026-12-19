#!/usr/bin/env python3
"""Emit the headers that devkitPPC's bin2o would generate:  mkbin.py data/foo.bin host/gen"""
import sys, os
src, outdir = sys.argv[1], sys.argv[2]
name = os.path.basename(src).replace(".", "_")
d = open(src, "rb").read()
with open(f"{outdir}/{name}.h", "w") as f:
    f.write(f"#pragma once\n#include <stdint.h>\nstatic const unsigned char {name}[] __attribute__((aligned(32))) = {{\n")
    for i in range(0, len(d), 32):
        f.write(",".join(str(b) for b in d[i:i + 32]) + ",\n")
    f.write(f"}};\nstatic const uint32_t {name}_size = {len(d)};\n")
