"""Bake the four packaged FBX characters into portable in-place vertex clips for the two shipped Unity players."""
import argparse
import math
from pathlib import Path
import struct
from array import array
import sys
import bpy
from PIL import Image

from mobile_poses import DURATIONS, Poses
from mobile_sockets import socket_frame, vertex_masks

ROLES = ("Patrol", "Security", "Officer", "Investigator")
CAST = Path(__file__).resolve().parents[2] / "Packages/com.casecoop.lan/Runtime/Resources/CaseCoop/Cast"


def cook(role, output):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    folder = CAST / role
    bpy.ops.import_scene.fbx(filepath=str(folder / (role + ".fbx")), use_image_search=False, anim_offset=0)
    scene = bpy.context.scene
    rig = next(o for o in scene.objects if o.type == 'ARMATURE')
    obj = next(o for o in scene.objects if o.type == 'MESH')
    mesh = obj.data
    mesh.calc_loop_triangles()
    tex = mesh.uv_layers.active.data
    slots = len(mesh.materials)
    assert 1 <= slots <= 4 and sys.byteorder == "little"
    atlas = Image.new("RGBA", (1024, 1024))
    for i, material in enumerate(mesh.materials):
        tile = Image.open(folder / (material.name + ".png")).convert("RGBA").resize((512,512), Image.Resampling.LANCZOS)
        atlas.paste(tile, ((i%2)*512,(i//2)*512))
    atlas.save(output / (role + ".png"), optimize=True)
    uvs = array('f')
    indices = array('i')
    vertex_map = {}
    source = []
    for tri in mesh.loop_triangles:
        for k in reversed(tri.loops):
            v = mesh.loops[k].vertex_index
            u, y = tex[k].uv
            mat = tri.material_index
            key = v,round(u,6),round(y,6),mat
            if key not in vertex_map:
                vertex_map[key] = len(source)
                source.append(v)
                uvs.extend(((mat%2 + min(.999,max(.001,u))) / 2,
                            (1-mat//2 + min(.999,max(.001,y))) / 2))
            indices.append(vertex_map[key])
    path = output / (role + ".ccm")
    with path.open('wb') as f:
        f.write(struct.pack('<4sII',b'CCM3',len(source),len(indices)))
        uvs.tofile(f); indices.tofile(f)
        poses = None
        sockets = bytearray()
        for name in ('Idle', 'Walk', 'Run', *DURATIONS):
            authored = name in DURATIONS
            if authored:
                if poses is None:
                    poses = Poses(rig)
                duration = DURATIONS[name]
            else:
                action = next(a for a in bpy.data.actions if a.name.endswith('|'+name))
                rig.animation_data.action = action
                start, end = action.frame_range
                duration = (end-start) / (scene.render.fps / scene.render.fps_base)
            count = max(2, math.ceil(duration*12))
            f.write(struct.pack('<If',count,duration))
            for frame in range(count):
                if authored:
                    interval = count if name == 'Crouch' else count-1
                    poses.sample(name, frame / interval)
                else:
                    at = start + (end-start)*frame/count
                    scene.frame_set(math.floor(at), subframe=at%1)
                current=obj.evaluated_get(bpy.context.evaluated_depsgraph_get())
                dyn=current.to_mesh()
                world=current.matrix_world
                normal_matrix=world.to_3x3().inverted().transposed()
                floor = min((world @ v.co).z for v in dyn.vertices) if authored else 0
                sockets.extend(socket_frame(rig, floor))
                baked=array('h'); normals=array('b')
                for idx in source:
                    vert=dyn.vertices[idx]
                    x,y,z=world @ vert.co
                    nx,ny,nz=(normal_matrix @ vert.normal).normalized()
                    baked.extend((round(-1000*x),round(1000*(z-floor)),round(-1000*y)))
                    normals.extend((round(-127*nx),round(127*nz),round(-127*ny)))
                current.to_mesh_clear()
                baked.tofile(f); normals.tofile(f)
        # iOS build 13 strips ImageConversion.LoadImage. Supply an ordinary pixel atlas
        # alongside the compressed image for the verified Texture2D.SetPixels overload.
        side = 512
        pixels = atlas.resize((side, side), Image.Resampling.LANCZOS).transpose(Image.Transpose.FLIP_TOP_BOTTOM)
        f.write(struct.pack('<4sI', b'RGBA', side))
        f.write(pixels.tobytes())
        f.write(b'RIG1')
        f.write(vertex_masks(obj, source))
        f.write(sockets)
    print(role,len(source),"vertices",len(indices)//3,"triangles",path.stat().st_size,"bytes",flush=True)


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__); parser.add_argument('out',type=Path)
    out=parser.parse_args().out;out.mkdir(exist_ok=True,parents=True)
    for role in ROLES: cook(role,out)
