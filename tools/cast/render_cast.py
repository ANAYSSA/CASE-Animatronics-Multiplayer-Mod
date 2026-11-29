"""Render the packaged FBX resources with their packaged textures."""
from pathlib import Path
import math,sys
import bpy
from mathutils import Vector
from PIL import Image,ImageDraw,ImageFont

roles=[('Patrol','Оперативник'),('Security','Сотрудница охраны'),('Officer','Инспектор'),('Investigator','Следователь')]
root=Path(sys.argv[1]).resolve()
dest=Path(sys.argv[2]).resolve()
bpy.ops.wm.read_factory_settings(use_empty=True)
scene=bpy.context.scene
scene.render.engine='CYCLES'
scene.cycles.device='CPU'
scene.cycles.samples=24
scene.cycles.use_denoising=True
scene.view_settings.view_transform='AgX'
scene.view_settings.look='AgX - Medium High Contrast'
scene.view_settings.exposure=-.45
scene.render.film_transparent=False
scene.world=bpy.data.worlds.new("Stage ambience")
scene.world.use_nodes=True
scene.world.node_tree.nodes['Background'].inputs[0].default_value=(.32,.37,.43,1)
scene.world.node_tree.nodes['Background'].inputs[1].default_value=.5
centers=[-1.74,-.58,.58,1.74]
for i,(role,label) in enumerate(roles):
 path=root/role/(role+'.fbx')
 old=set(bpy.data.objects); oldactions=set(bpy.data.actions)
 bpy.ops.import_scene.fbx(filepath=str(path),use_image_search=False,anim_offset=0)
 new=set(bpy.data.objects)-old
 arm=next(o for o in new if o.type=='ARMATURE'); mesh=next(o for o in new if o.type=='MESH')
 idle=next(a for a in set(bpy.data.actions)-oldactions if a.name.endswith('|Idle') or '|Idle.' in a.name)
 arm.animation_data.action=idle
 # The exported animation includes constant object channels. Place the entire rig through its own parent.
 anchor=bpy.data.objects.new(role+' stage marker',None);scene.collection.objects.link(anchor)
 arm.parent=anchor;anchor.location.x=centers[i];anchor.rotation_euler.z=math.radians([-6,5,-5,6][i])
 for mat in mesh.data.materials:
  name=mat.name.split('.')[0]
  tex=bpy.data.images.load(str(root/role/(name+'.png')))
  mat.use_nodes=True; nodes=mat.node_tree.nodes;nodes.clear()
  bs=nodes.new('ShaderNodeBsdfPrincipled');bs.inputs['Roughness'].default_value=.8
  image=nodes.new('ShaderNodeTexImage');image.image=tex
  out=nodes.new('ShaderNodeOutputMaterial')
  mat.node_tree.links.new(image.outputs['Color'],bs.inputs['Base Color'])
  mat.node_tree.links.new(bs.outputs[0],out.inputs['Surface'])
  if 'opacity' in name:mat.node_tree.links.new(image.outputs['Alpha'],bs.inputs['Alpha'])
scene.frame_set(16)
bpy.ops.mesh.primitive_plane_add(size=200,location=(0,0,-.012))
floor=bpy.context.object
m=bpy.data.materials.new('Slate');m.diffuse_color=(.035,.048,.065,1);m.use_nodes=True
m.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value=m.diffuse_color
m.node_tree.nodes['Principled BSDF'].inputs['Roughness'].default_value=.93
floor.data.materials.append(m)
def point(o,v):o.rotation_euler=(Vector(v)-o.location).to_track_quat('-Z','Y').to_euler()
def area(name,location,energy,color,size,target):
 l=bpy.data.lights.new(name,'AREA');l.energy=energy;l.shape='DISK';l.size=size;l.color=color
 o=bpy.data.objects.new(name,l);scene.collection.objects.link(o);o.location=location;point(o,target)
area('Warm softbox',(-2.6,-3,4.3),720,(1,.89,.77),3.0,(0,0,.9))
area('Face fill',(2.8,-3.4,2.5),540,(.77,.86,1),3.2,(0,0,1))
area('Shoulder light',(0,1.2,3),800,(.67,.81,1),2.8,(0,0,.9))
cam=bpy.data.cameras.new('Cast camera');obj=bpy.data.objects.new('Cast camera',cam);scene.collection.objects.link(obj)
obj.location=(0,-7.6,1.80);point(obj,(0,0,.94));cam.type='ORTHO';cam.ortho_scale=4.64;scene.camera=obj
scene.render.resolution_x=1600;scene.render.resolution_y=790;scene.render.resolution_percentage=100
dest.parent.mkdir(parents=True,exist_ok=True)
temp=dest.with_name('.cast-render.png');scene.render.filepath=str(temp);bpy.ops.render.render(write_still=True)
im=Image.open(temp).convert('RGB');temp.unlink()
canvas=Image.new('RGB',(1600,870),(20,26,32));canvas.paste(im,(0,0))
draw=ImageDraw.Draw(canvas)
try:
    font=ImageFont.truetype('Arial.ttf',27)
except OSError:
    font=ImageFont.truetype('DejaVuSans.ttf',27)
for x,(_,name) in zip((200,600,1000,1400),roles):draw.text((x,829),name,font=font,anchor='mm',fill=(234,235,233))
canvas.save(dest,optimize=True)
