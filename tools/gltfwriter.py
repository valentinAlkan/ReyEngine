"""A small glTF 2.0 writer, with nothing but the standard library: nodes, skins, skinned meshes, materials and
animations, out to .gltf (buffers inline, as a data: URI) or .glb. For test fixtures and placeholder models."""
import base64
import json
import struct

FLOAT, UNSIGNED_BYTE, UNSIGNED_SHORT, UNSIGNED_INT = 5126, 5121, 5123, 5125
_FORMATS = {FLOAT: "f", UNSIGNED_BYTE: "B", UNSIGNED_SHORT: "H", UNSIGNED_INT: "I"}
_TYPES = {1: "SCALAR", 2: "VEC2", 3: "VEC3", 4: "VEC4", 16: "MAT4"}


class Gltf:
    def __init__(self):
        self.doc = {"asset": {"version": "2.0", "generator": "reyengine gltfwriter"},
                    "scene": 0, "scenes": [{"nodes": []}], "nodes": [], "buffers": [], "bufferViews": [],
                    "accessors": []}
        self.blob = bytearray()

    def _list(self, key):
        return self.doc.setdefault(key, [])

    def accessor(self, rows, component=FLOAT, minmax=False, normalized=False, vertex=True):
        """rows: a list of tuples (or of numbers), all the same width. Vertex attributes' rows are padded to 4 bytes;
        others (indices) are packed."""
        rows = [r if isinstance(r, (tuple, list)) else (r,) for r in rows]
        width = len(rows[0])
        while len(self.blob) % 4:
            self.blob.append(0)
        offset = len(self.blob)
        fmt = "<" + _FORMATS[component] * width
        for r in rows:
            self.blob += struct.pack(fmt, *r)
        # rows of bytes or shorts padded out to 4 bytes each, as glTF requires of vertex attributes
        size = struct.calcsize(fmt)
        stride = None
        if vertex and size % 4:
            stride = (size + 3) // 4 * 4
            packed = bytearray()
            for r in rows:
                packed += struct.pack(fmt, *r) + b"\0" * (stride - size)
            self.blob[offset:] = packed
        view = {"buffer": 0, "byteOffset": offset, "byteLength": len(self.blob) - offset}
        if stride:
            view["byteStride"] = stride
        self._list("bufferViews").append(view)
        acc = {"bufferView": len(self.doc["bufferViews"]) - 1, "componentType": component, "count": len(rows),
               "type": _TYPES[width]}
        if normalized:
            acc["normalized"] = True
        if minmax:
            acc["min"] = [min(r[i] for r in rows) for i in range(width)]
            acc["max"] = [max(r[i] for r in rows) for i in range(width)]
        self.doc["accessors"].append(acc)
        return len(self.doc["accessors"]) - 1

    def node(self, name, parent=None, translation=None, rotation=None, scale=None, matrix=None, **extra):
        n = {"name": name}
        if translation is not None: n["translation"] = list(translation)
        if rotation is not None: n["rotation"] = list(rotation)
        if scale is not None: n["scale"] = list(scale)
        if matrix is not None: n["matrix"] = list(matrix)
        n.update(extra)
        self.doc["nodes"].append(n)
        index = len(self.doc["nodes"]) - 1
        if parent is None:
            self.doc["scenes"][0]["nodes"].append(index)
        else:
            self.doc["nodes"][parent].setdefault("children", []).append(index)
        return index

    def material(self, name, color):
        self._list("materials").append({"name": name, "pbrMetallicRoughness": {"baseColorFactor": list(color),
                                                                                "metallicFactor": 0, "roughnessFactor": 1}})
        return len(self.doc["materials"]) - 1

    def skin(self, name, joints, inverse_binds=None):
        s = {"name": name, "joints": list(joints)}
        if inverse_binds is not None:
            s["inverseBindMatrices"] = self.accessor([tuple(m) for m in inverse_binds])
        self._list("skins").append(s)
        return len(self.doc["skins"]) - 1

    def mesh(self, name, primitives):
        """primitives: dicts with positions, and any of normals, texcoords, joints, weights, indices, material"""
        out = []
        for p in primitives:
            attributes = {"POSITION": self.accessor(p["positions"], minmax=True)}
            if "normals" in p: attributes["NORMAL"] = self.accessor(p["normals"])
            if "texcoords" in p: attributes["TEXCOORD_0"] = self.accessor(p["texcoords"])
            if "joints" in p: attributes["JOINTS_0"] = self.accessor(p["joints"], p.get("joint_component", UNSIGNED_BYTE))
            if "weights" in p:
                wc = p.get("weight_component", FLOAT)
                attributes["WEIGHTS_0"] = self.accessor(p["weights"], wc, normalized=wc != FLOAT)
            prim = {"attributes": attributes, "mode": 4}
            if "indices" in p:
                prim["indices"] = self.accessor(p["indices"], p.get("index_component", UNSIGNED_SHORT), vertex=False)
            if "material" in p:
                prim["material"] = p["material"]
            out.append(prim)
        self._list("meshes").append({"name": name, "primitives": out})
        return len(self.doc["meshes"]) - 1

    def animation(self, name, channels):
        """channels: (node, path, times, values, interpolation) with path translation, rotation or scale"""
        samplers, chans = [], []
        for node, path, times, values, interpolation in channels:
            samplers.append({"input": self.accessor(times, minmax=True), "output": self.accessor(values),
                             "interpolation": interpolation})
            chans.append({"sampler": len(samplers) - 1, "target": {"node": node, "path": path}})
        self._list("animations").append({"name": name, "samplers": samplers, "channels": chans})

    def _finish(self, uri):
        while len(self.blob) % 4:
            self.blob.append(0)
        buffer = {"byteLength": len(self.blob)}
        if uri:
            buffer["uri"] = "data:application/octet-stream;base64," + base64.b64encode(bytes(self.blob)).decode()
        self.doc["buffers"] = [buffer]
        return json.dumps(self.doc, indent=1 if uri else None, separators=None if uri else (",", ":"))

    def write_gltf(self, path):
        with open(path, "w", newline="\n") as f:
            f.write(self._finish(True) + "\n")

    def write_glb(self, path):
        text = self._finish(False).encode()
        text += b" " * (-len(text) % 4)
        body = struct.pack("<II", len(text), 0x4E4F534A) + text + struct.pack("<II", len(self.blob), 0x004E4942) + bytes(self.blob)
        with open(path, "wb") as f:
            f.write(struct.pack("<III", 0x46546C67, 2, 12 + len(body)) + body)


def quat_axis_angle(axis, radians):
    import math
    s = math.sin(radians / 2)
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(radians / 2))


def translation_matrix(x, y, z):
    return (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, z, 1)
