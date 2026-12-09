"""Makes the glTF fixtures gltfImportTest reads (run it again after changing it: python3 make_fixtures.py).

skinned.gltf and skinned.glb hold the same: an armature at (1, 0, 0) with hip, arm and hand under it (the skin lists
them out of order: hand, hip, arm); arm's rest is a matrix; a mesh of four vertices bound to them, with byte weights
that don't sum to one; and animations: wave (arm turns a quarter about z, linear; hand jumps, stepped), bounce (hip,
a cubic spline) and one moving a node that isn't a bone (skipped)."""
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "tools"))
from gltfwriter import Gltf, UNSIGNED_BYTE, quat_axis_angle, translation_matrix

g = Gltf()
armature = g.node("Armature", translation=(1, 0, 0))
hip = g.node("hip", armature, translation=(0, 1, 0))
arm = g.node("arm", hip, matrix=translation_matrix(0, 0.5, 0))
hand = g.node("hand", arm, translation=(0, 0.5, 0))
skin = g.skin("body", [hand, hip, arm], [translation_matrix(-1, -2, 0), translation_matrix(-1, -1, 0), translation_matrix(-1, -1.5, 0)])
red = g.material("red", (1, 0, 0, 1))
mesh = g.mesh("body", [{
    "positions": [(1, 1, 0), (1, 1.5, 0), (1, 2, 0), (1.2, 2, 0)],
    "normals": [(0, 0, 1)] * 4,
    "texcoords": [(0, 0), (0, 0.5), (0, 1), (1, 1)],
    "joints": [(1, 0, 0, 0), (2, 1, 0, 0), (0, 0, 0, 0), (0, 2, 0, 0)],
    "weights": [(255, 0, 0, 0), (100, 100, 0, 0), (200, 0, 0, 0), (51, 204, 0, 0)],
    "weight_component": UNSIGNED_BYTE,
    "indices": [0, 1, 2, 0, 2, 3],
    "material": red,
}])
body = g.node("Body", mesh=mesh, skin=skin)
g.animation("wave", [
    (arm, "rotation", [0, 1], [(0, 0, 0, 1), quat_axis_angle((0, 0, 1), math.pi / 2)], "LINEAR"),
    (hand, "translation", [0, 0.5, 1], [(0, 0.5, 0), (0, 0.7, 0), (0, 0.9, 0)], "STEP"),
])
g.animation("bounce", [
    (hip, "translation", [0, 2], [(9, 9, 9), (0, 1, 0), (9, 9, 9), (9, 9, 9), (0, 2, 0), (9, 9, 9)], "CUBICSPLINE"),
])
g.animation("slide", [(body, "translation", [0, 1], [(0, 0, 0), (5, 0, 0)], "LINEAR")])

here = os.path.dirname(os.path.abspath(__file__))
g.write_gltf(os.path.join(here, "skinned.gltf"))
g.write_glb(os.path.join(here, "skinned.glb"))
