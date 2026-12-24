"""Look through default.xbe while porting.
  python tools/xdis.py dis 0x3AD2C0 [bytes]    disassemble a function (stops at padding after ret)
  python tools/xdis.py calls 0x3AD2C0          every direct call or jmp to an address
  python tools/xdis.py refs 0x47CD4C           every place a dword value occurs
  python tools/xdis.py str text                find an ASCII string and what refers to it
"""
import struct, sys, pathlib, capstone
D = (pathlib.Path(__file__).resolve().parent.parent / "assets" / "default.xbe").read_bytes()
u = lambda o: struct.unpack_from("<I", D, o)[0]
B = u(0x104)
S = []
for i in range(u(0x11C)):
    f, va, vs, ra, rs, nm = struct.unpack_from("<6I", D, u(0x120) - B + i * 0x38)
    n = D[nm - B:D.index(b"\0", nm - B)].decode()
    S.append((n, va, rs, ra))
CODE = {".text", "D3DX", "XGRPH", "BINK", "DSOUND", "XNET", "XONLINE", "XACTENG", "D3D", "WMADEC", "XPP"}
def sec(va): return next((s for s in S if s[1] <= va < s[1] + s[2]), None)
def off(va):
    s = sec(va); return None if not s else va - s[1] + s[3]
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
def dis(va, n=0):
    o = off(va); out = []
    for i in md.disasm(D[o:o + (n or 0x1200)], va):
        out.append(f"{i.address:08X}  {i.mnemonic} {i.op_str}")
        if not n and i.mnemonic.startswith("ret") and D[off(i.address) + i.size] in (0xCC, 0x90): break
    return out
def calls(t):
    r = []
    for n, va, rs, ra in S:
        if n not in CODE: continue
        for op in (0xE8, 0xE9):
            p = D.find(bytes([op]), ra, ra + rs)
            while p >= 0:
                a = p - ra + va
                if p + 5 <= len(D) and (a + 5 + struct.unpack_from("<i", D, p + 1)[0]) & 0xFFFFFFFF == t:
                    r.append((n, a, "call" if op == 0xE8 else "jmp"))
                p = D.find(bytes([op]), p + 1, ra + rs)
    return r
def refs(v):
    r = []; k = struct.pack("<I", v)
    for n, va, rs, ra in S:
        p = D.find(k, ra, ra + rs)
        while p >= 0: r.append((n, p - ra + va)); p = D.find(k, p + 1, ra + rs)
    return r
if __name__ == "__main__":
    c, a = sys.argv[1], sys.argv[2]
    if c == "dis": print("\n".join(dis(int(a, 16), int(sys.argv[3], 0) if len(sys.argv) > 3 else 0)))
    elif c == "calls":
        for n, x, k in calls(int(a, 16)): print(f"{k} {x:08X} {n}")
    elif c == "refs":
        for n, x in refs(int(a, 16)): print(f"{x:08X} {n}")
    elif c == "str":
        for n, va, rs, ra in S:
            p = D.find(a.encode(), ra, ra + rs)
            while p >= 0:
                x = p - ra + va; e = D.index(b"\0", p)
                print(f"{x:08X} {n} {D[p:e][:100]!r} refs", [f"{r[1]:08X}" for r in refs(x)][:8])
                p = D.find(a.encode(), p + 1, ra + rs)
