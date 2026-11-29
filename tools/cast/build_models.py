"""Build the four Unity resources from Microsoft Rocketbox with Blender 4.3 and Pillow."""
import argparse
from pathlib import Path
import sys

import bpy
from io_scene_fbx import parse_fbx
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import unity_meta

CAST = {"Patrol":"Police_Male_06", "Security":"Security_Female_01", "Officer":"Police_Male_07", "Investigator":"Business_Female_01"}
CLIPS = ("Idle", "Walk", "Run")

def objects_from_fbx(path, animation=True):
    existing = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=str(path.resolve()), use_anim=animation, anim_offset=0, use_image_search=False)
    return [o for o in bpy.context.scene.objects if o not in existing]

def select(obj):
    bpy.ops.object.select_all(action='DESELECT')
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj

def material_files(mesh, source, out):
    ids = {}
    for mat in mesh.data.materials:
        name = mat.name
        path = source/'Textures'/(name+'_color.tga')
        alpha = 'opacity' in name
        with Image.open(path) as src:
            image = src.convert('RGBA' if alpha else 'RGB')
            limit = 1024 if name.endswith(('_head','_body')) else 512
            image.thumbnail((limit,limit),Image.Resampling.LANCZOS)
            image.save(out/(name+'.png'),optimize=True)
        mat.use_nodes = True
        nodes = mat.node_tree.nodes
        nodes.clear()
        surface = nodes.new('ShaderNodeBsdfPrincipled')
        surface.inputs['Roughness'].default_value = .78
        diffuse = nodes.new('ShaderNodeTexImage')
        diffuse.image = bpy.data.images.load(str((out/(name+'.png')).resolve()))
        output = nodes.new('ShaderNodeOutputMaterial')
        mat.node_tree.links.new(diffuse.outputs['Color'],surface.inputs['Base Color'])
        mat.node_tree.links.new(surface.outputs[0],output.inputs['Surface'])
        if alpha: mat.node_tree.links.new(diffuse.outputs['Alpha'],surface.inputs['Alpha'])
        ids[name] = unity_meta.material(out, name, alpha)
    return ids

def sample_motion(path):
    scene = bpy.context.scene
    objects = objects_from_fbx(path)
    rig = next(o for o in objects if o.type == 'ARMATURE')
    src_action = rig.animation_data.action
    first,last = map(round,src_action.frame_range)
    samples = []
    for frame in range(first,last+1):
        scene.frame_set(frame)
        bones = {b.name:(rig.matrix_world @ b.matrix).to_quaternion().normalized() for b in rig.pose.bones}
        root = rig.matrix_world @ rig.pose.bones['Bip01 Pelvis'].head
        samples.append((root.copy(),bones))
    for o in objects: bpy.data.objects.remove(o,do_unlink=True)
    for a in list(bpy.data.actions):
        if not a.users: bpy.data.actions.remove(a)
    return samples

def retarget(rig,label,samples):
    # The animation FBX bind pose is its first frame. Transfer posed joint axes, preserving
    # the destination bone lengths and rest offsets. Remove the clip's horizontal travel.
    rig.animation_data_create()
    action = bpy.data.actions.new(label)
    rig.animation_data.action = action
    origin, end = samples[0][0], samples[-1][0]
    arm_inv = rig.matrix_world.to_quaternion().inverted()
    pelvis = rig.data.bones['Bip01 Pelvis']
    local_root = (rig.matrix_world @ pelvis.matrix_local).to_3x3().inverted()
    rest_rel = {}
    for b in rig.data.bones:
        rel = b.parent.matrix_local.inverted() @ b.matrix_local if b.parent else b.matrix_local
        rest_rel[b.name] = rel.to_quaternion().normalized().inverted()
    previous = {}
    for i,(root,posed) in enumerate(samples):
        t=i/max(1,len(samples)-1)
        delta = root-origin
        delta.x -= (end.x-origin.x)*t
        delta.y -= (end.y-origin.y)*t
        for bone in rig.pose.bones:
            if bone.name not in posed: continue
            q = arm_inv @ posed[bone.name]
            if bone.parent and bone.parent.name in posed: q=(arm_inv @ posed[bone.parent.name]).inverted() @ q
            q = (rest_rel[bone.name] @ q).normalized()
            if bone.name in previous: q.make_compatible(previous[bone.name])
            previous[bone.name]=q.copy()
            bone.rotation_mode = 'QUATERNION'
            bone.rotation_quaternion=q
            bone.keyframe_insert(data_path='rotation_quaternion',frame=i,group=bone.name)
            if bone.name=='Bip01 Pelvis':
                bone.location=local_root @ delta
                bone.keyframe_insert(data_path='location',frame=i,group=bone.name)
    for curve in action.fcurves:
        for key in curve.keyframe_points: key.interpolation='LINEAR'
    action.use_fake_user=True
    rig.animation_data.action=None
    return len(samples)-1

def export(masters, motions, castdir, label, filename):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    source=masters/filename
    out=castdir/label
    out.mkdir(parents=True,exist_ok=True)
    for parent in [castdir.parent.parent,castdir.parent,castdir,out]: unity_meta.folder(parent)
    objects=objects_from_fbx(source/'Export'/(filename+'.fbx'),animation=False)
    rig=next(o for o in objects if o.type=='ARMATURE')
    mesh=next(o for o in objects if o.type=='MESH')
    for o in objects:
        if o not in [mesh,rig]: bpy.data.objects.remove(o,do_unlink=True)
    select(mesh)
    source_faces=len(mesh.data.polygons)
    modifier=mesh.modifiers.new('Mobile silhouette','DECIMATE')
    modifier.ratio=min(1,5600/source_faces)
    bpy.ops.object.modifier_move_to_index(modifier=modifier.name,index=0)
    bpy.ops.object.modifier_apply(modifier=modifier.name)
    bpy.ops.object.vertex_group_limit_total(group_select_mode='ALL',limit=4)
    bpy.ops.object.vertex_group_normalize_all(group_select_mode='ALL',lock_active=False)
    materials=material_files(mesh,source,out)
    clip_ranges={}
    for clip in CLIPS:
        sex='f' if 'Female' in filename else 'm'
        group='static' if clip=='Idle' else 'xy'
        motion={'Idle':'idle_breathe_01','Walk':'walk_neutral_01','Run':'run_neutral_01'}[clip]
        sampled=sample_motion(motions/f'all_animations_max_motextr_{group}'/f'{sex}_{motion}.max.fbx')
        clip_ranges[clip]=retarget(rig,clip,sampled)
    for action in list(bpy.data.actions):
        if action.name not in CLIPS: bpy.data.actions.remove(action)
    rig.animation_data.action=bpy.data.actions['Idle']
    bpy.context.scene.frame_set(0)
    select(rig)
    mesh.select_set(True)
    path=out/(label+'.fbx')
    bpy.ops.export_scene.fbx(filepath=str(path.resolve()),use_selection=True,
        object_types={'MESH','ARMATURE'},global_scale=1.0,apply_unit_scale=True,
        use_space_transform=True,axis_forward='-Z',axis_up='Y',
        add_leaf_bones=False,armature_nodetype='NULL',use_mesh_modifiers=False,
        bake_anim=True,bake_anim_use_all_bones=False,bake_anim_use_nla_strips=False,
        bake_anim_use_all_actions=True,bake_anim_step=1,bake_anim_simplify_factor=.15,
        path_mode='RELATIVE',embed_textures=False)
    root,_=parse_fbx.parse(str(path))
    objs=next(e for e in root.elems if e.id==b'Objects')
    takes=[e.props[1].split(b'\0',1)[0].decode() for e in objs.elems if e.id==b'AnimationStack']
    timings=[(clip,next(t for t in takes if t==clip or t.endswith('|'+clip)),clip_ranges[clip]) for clip in CLIPS]
    assert len(takes)==3,(label,takes)
    unity_meta.model(out,materials,timings)
    print('EXPORTED',label,'faces',len(mesh.data.polygons),'bones',len(rig.data.bones),'clips',timings,'materials',list(materials),flush=True)

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('masters',type=Path)
    parser.add_argument('motions',type=Path)
    parser.add_argument('castdir',type=Path)
    parser.add_argument('--only',choices=CAST)
    a=parser.parse_args()
    for role,original in CAST.items():
        if not a.only or role==a.only: export(a.masters,a.motions,a.castdir,role,original)
