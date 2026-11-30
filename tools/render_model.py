#!/usr/bin/env python3
"""Bake the static, posed GLB meshes into the software renderer's camera view.

Requires Pillow. Run from the project root after changing the model or camera.
The GLB node transforms and relative placement are preserved, with a shared
rotation around the vertical axis.
"""
import io, json, math, struct
from pathlib import Path
from PIL import Image, ImageDraw

raw = Path('assets/models/poses.glb').read_bytes()
json_len = struct.unpack_from('<I', raw, 12)[0]
gltf = json.loads(raw[20:20 + json_len])
chunk = 20 + json_len
binary = raw[chunk + 8:chunk + 8 + struct.unpack_from('<I', raw, chunk)[0]]

def accessor(index):
    a = gltf['accessors'][index]; v = gltf['bufferViews'][a['bufferView']]
    kind = {5126:'f', 5125:'I', 5123:'H', 5121:'B'}[a['componentType']]
    count = {'SCALAR':1, 'VEC2':2, 'VEC3':3}[a['type']]
    fmt = '<' + kind * count; size = struct.calcsize(fmt)
    stride = v.get('byteStride', size)
    start = v.get('byteOffset', 0) + a.get('byteOffset', 0)
    return [struct.unpack_from(fmt, binary, start + i * stride) for i in range(a['count'])]

def unit(v):
    d = math.sqrt(sum(x*x for x in v)); return tuple(x/d for x in v)
def dot(a,b): return sum(x*y for x,y in zip(a,b))
def cross(a,b): return (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])
def sub(a,b): return tuple(x-y for x,y in zip(a,b))
yaw, pitch = map(math.radians, (0, 28))
target = (0, .9, 0)
pos = (17.5*math.cos(pitch)*math.sin(yaw), .9+17.5*math.sin(pitch), 17.5*math.cos(pitch)*math.cos(yaw))
fwd = unit(sub(target,pos)); right = unit(cross(fwd,(0,1,0))); up = cross(right,fwd)
def project(p):
    v = sub(p,pos); depth = dot(v,fwd)
    return (480+1089*dot(v,right)/depth,270-1089*dot(v,up)/depth,depth)

textures = []
for image in gltf.get('images', []):
    view = gltf['bufferViews'][image['bufferView']]; start = view.get('byteOffset',0)
    textures.append(Image.open(io.BytesIO(binary[start:start+view['byteLength']])).convert('RGB'))
def multiply(a, b):
    return [[sum(a[r][k]*b[k][c] for k in range(4)) for c in range(4)] for r in range(4)]
def node_matrix(node):
    if 'matrix' in node:
        m = node['matrix']
        return [[m[c*4+r] for c in range(4)] for r in range(4)]
    x,y,z,w = node.get('rotation', [0,0,0,1])
    sx,sy,sz = node.get('scale', [1,1,1]); tx,ty,tz = node.get('translation', [0,0,0])
    return [[(1-2*(y*y+z*z))*sx, 2*(x*y-z*w)*sy, 2*(x*z+y*w)*sz, tx],
            [2*(x*y+z*w)*sx, (1-2*(x*x+z*z))*sy, 2*(y*z-x*w)*sz, ty],
            [2*(x*z-y*w)*sx, 2*(y*z+x*w)*sy, (1-2*(x*x+y*y))*sz, tz],
            [0,0,0,1]]
identity = [[float(i == j) for j in range(4)] for i in range(4)]
instances = []
def visit(index, parent):
    node = gltf['nodes'][index]; matrix = multiply(parent, node_matrix(node))
    if 'mesh' in node: instances.append((node['mesh'], matrix))
    for child in node.get('children', []): visit(child, matrix)
# Turn the pair together in the ground plane toward approximately ten o'clock.
angle = math.radians(-120)
scene_rotation = [[math.cos(angle), 0, math.sin(angle), 0], [0, 1, 0, 0],
                  [-math.sin(angle), 0, math.cos(angle), 0], [0, 0, 0, 1]]
for index in gltf['scenes'][gltf.get('scene', 0)]['nodes']: visit(index, scene_rotation)
triangles = []
for mi, matrix in instances:
    mesh = gltf['meshes'][mi]
    for prim in mesh['primitives']:
        verts = accessor(prim['attributes']['POSITION']); uv = accessor(prim['attributes']['TEXCOORD_0'])
        indices = accessor(prim['indices']); material = gltf['materials'][prim['material']]
        pbr = material.get('pbrMetallicRoughness', {}); texinfo = pbr.get('baseColorTexture')
        texture = textures[gltf['textures'][texinfo['index']]['source']] if texinfo else None
        factor = pbr.get('baseColorFactor',[1,1,1,1])
        # Apply the full glTF scene hierarchy, retaining the original pose and placement.
        coords = [project(tuple(sum(matrix[r][c] * (v[c] if c < 3 else 1.0)
                                    for c in range(4)) for r in range(3))) for v in verts]
        for k in range(0, len(indices), 3):
            ix = [indices[k+n][0] for n in range(3)]; points = [coords[i] for i in ix]
            if texture:
                u = sum(uv[i][0] for i in ix)/3 % 1; v = sum(uv[i][1] for i in ix)/3 % 1
                color = texture.getpixel((min(texture.width-1,int(u*texture.width)), min(texture.height-1,int(v*texture.height))))
            else: color = (210,200,190)
            color = tuple(int(c*factor[n]) for n,c in enumerate(color)) + (255,)
            triangles.append((sum(p[2] for p in points)/3, [(p[0],p[1]) for p in points], color))
image = Image.new('RGBA', (960,540)); draw = ImageDraw.Draw(image)
for _, pts, col in sorted(triangles, key=lambda t: -t[0]): draw.polygon(pts, fill=col)
Path('assets/models/poses-layer.rgba').write_bytes(image.tobytes())
