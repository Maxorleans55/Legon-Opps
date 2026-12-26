"""MakeHuman (MPFB2) body data as numpy: base mesh, morph targets, fitted pieces and weights."""
import gzip, json, os, struct
import numpy as np
MP = os.environ.get("MPFB_DATA", "/home/claude/gh/mpfb2/src/mpfb/data")
HF = os.environ.get("HF_DATA", "/home/claude/gh/humanforge/assets/human")
MAN = json.load(open(HF + "/manifest.json"))

def base_obj():
    p = MP + "/3dobjs/base.obj"
    op = gzip.open if not os.path.exists(p) else open
    if not os.path.exists(p): p += ".gz"
    return np.array([[float(a) for a in l.split()[1:4]] for l in op(p, "rt") if l.startswith("v ")])

def target(v, name, w=1.0):
    for l in gzip.open(MP + "/targets/" + name + ".target.gz", "rt"):
        q = l.split()
        if len(q) == 4 and q[0][0] != "#":
            v[int(q[0])] += w * np.array([float(q[1]), float(q[2]), float(q[3])])

CT = {5120: "i1", 5121: "u1", 5122: "<i2", 5123: "<u2", 5125: "<u4", 5126: "<f4"}
N = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}
def glb(name):
    d = gzip.open(HF + "/" + name).read()
    n = struct.unpack("<I", d[12:16])[0]
    j, b = json.loads(d[20:20 + n]), d[20 + n + 8:]
    out = {"json": j}
    p = j["meshes"][0]["primitives"][0]
    for k, i in list(p["attributes"].items()) + [("INDEX", p["indices"])]:
        a = j["accessors"][i]; bv = j["bufferViews"][a["bufferView"]]
        t = np.dtype(CT[a["componentType"]]); c = N[a["type"]]
        off = bv.get("byteOffset", 0) + a.get("byteOffset", 0); st = bv.get("byteStride", t.itemsize * c)
        r = np.stack([np.frombuffer(b, t, c, off + s * st) for s in range(a["count"])]).astype(float)
        if a.get("normalized"): r /= np.iinfo(t).max
        out[k] = r
    return out
def proxy(v, kind, pid):
    """A fitted piece on body v: positions, uv, triangles, joints, weights"""
    m = next(p for p in MAN["proxies"] if p["kind"] == kind and p["id"] == pid)
    g = glb(m["file"])
    s = np.array([abs(v[a][i] - v[b][i]) / d for i, (a, b, d) in enumerate(m["scale"])])
    r = g["_REFS"].astype(int)
    P = sum(v[r[:, i]] * g["_REFW"][:, i:i + 1] for i in range(3)) + g["_OFFS"] * s
    return dict(P=P, UV=g["TEXCOORD_0"], T=g["INDEX"].astype(int).reshape(-1, 3), J=g["_JOINTS"].astype(int), W=g["_WEIGHTS"], man=m, json=g["json"])
def to_blender(p): return np.stack([p[:, 0], -p[:, 2], p[:, 1]], 1)
