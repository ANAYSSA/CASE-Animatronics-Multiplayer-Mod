"""Verify station hand equipment, its executable bindings, and the clone whitelist in a supplied build."""
import argparse
import math
from pathlib import Path
import struct

import UnityPy
from UnityPy.helpers.MeshHelper import MeshHandler

import check_station_members as members
from check_station_story import bundle

BINDINGS = {
    "PlayerItemBase": "LeftItemWielded RightItemWielded",
    "PlayerItemTablet": "FlashLight get_ZoomIn/0",
    "Shaders.FlashLightParams": "SourceLight SetFlashLight/0 UnsetFlashLight/0",
    "PlayerFlashlight": "Spot GlowMesh IsActive/0",
    "UnityEngine.Light": "get_cookie/0 get_intensity/0 set_intensity/1 get_spotAngle/0 get_range/0",
    "UnityEngine.Transform": "Find/1 TransformPoint/1 get_parent/0 get_position/0 get_rotation/0 set_rotation/1 get_forward/0 get_lossyScale/0 get_childCount/0",
    "UnityEngine.GameObject": "GetComponentsInternal/6 get_activeSelf/0 get_activeInHierarchy/0 set_layer/1",
    "UnityEngine.Camera": "get_main/0 get_pixelRect/0 WorldToScreenPoint/1",
    "UnityEngine.Screen": "get_width/0 get_height/0",
    "UnityEngine.Object": "DestroyImmediate/1 Instantiate/3",
    "UnityEngine.Behaviour": "get_isActiveAndEnabled/0 set_enabled/1",
    "UnityEngine.Renderer": "get_enabled/0 set_enabled/1 get_bounds/0 get_sharedMaterial/0 get_sharedMaterials/0",
    "UnityEngine.Physics": "Raycast/6",
    "UnityEngine.BoxCollider": "get_size/0",
    "UnityEngine.RaycastHit": "m_Point m_Normal m_FaceID m_Distance m_UV m_Collider get_collider/0",
    "UnityEngine.MeshFilter": "set_sharedMesh/1",
    "UnityEngine.Mesh": "get_colors32/0 get_vertexCount/0 set_bounds/1 MarkDynamic/0 set_vertices/1 set_triangles/1 set_uv/1 set_colors32/1",
    "UnityEngine.Material": "get_renderQueue/0 get_shader/0 get_mainTexture/0 set_mainTexture/1",
    "UnityEngine.Shader": "get_isSupported/0 Find/1",
}


def verify(path):
    original = members.REQUIRED
    try:
        members.REQUIRED = BINDINGS
        matched = members.check(members.metadata(path))
    finally:
        members.REQUIRED = original
    env = UnityPy.load(bundle(path))
    level = next(a for a in env.assets if a.name == "level2")
    shaders = {o.read().m_ParsedForm.m_Name for a in env.assets for o in a.objects.values() if o.type.name == "Shader"}
    assert {"Mobile/Particles/Additive",".DRL/Diffuse-Baked"} <= shaders
    # Source station floors, walls and doors each carry the matching renderer and collider on the same object.
    expected = {"room_hall","Floor_013","Main_door_01"}
    for o in level.objects.values():
        if o.type.name not in ("MeshCollider","BoxCollider"):
            continue
        col = o.read()
        if col.m_IsTrigger:
            continue
        obj = col.m_GameObject.read()
        if obj.m_Name not in expected:
            continue
        renderer = next(p.component.read() for p in obj.m_Component if p.component.type.name == "MeshRenderer")
        assert all(m.read().m_Shader.read().m_ParsedForm.m_Name == ".DRL/Diffuse-Baked" for m in renderer.m_Materials)
        expected.remove(obj.m_Name)
    assert not expected, expected
    xforms = {o.path_id: o.read() for o in level.objects.values() if o.type.name == "Transform"}
    def name(t):
        return t.m_GameObject.read().m_Name
    def child(t, part):
        matches = [xforms[node.path_id] for node in t.m_Children if name(xforms[node.path_id]) == part]
        assert len(matches) == 1, (name(t), part)
        return matches[0]
    def parts(t):
        result = {}
        for entry in t.m_GameObject.read().m_Component:
            obj = entry.component.deref()
            key = obj.type.name
            if key == "MonoBehaviour":
                key = obj.read(check_read=False).m_Script.read().m_ClassName
            assert key not in result, key
            result[key] = obj
        return result
    def mesh(t, material, *, local_extents=None, texture=None, luminance=None):
        p = parts(t)
        assert set(p) == {"Transform", "MeshFilter", "MeshRenderer"}
        geometry = p["MeshFilter"].read().m_Mesh.read()
        if local_extents:
            bbox = geometry.m_LocalAABB
            assert all(abs(getattr(bbox.m_Center,a)) < 1e-6 for a in "xyz")
            assert all(math.isclose(getattr(bbox.m_Extent,a),v,abs_tol=1e-6) for a,v in zip("xyz",local_extents))
        mats = [m.read() for m in p["MeshRenderer"].read().m_Materials]
        assert [m.m_Name for m in mats] == [material]
        values = mats[0].m_SavedProperties
        color = dict(values.m_Colors)["_Color"]
        if luminance is not None:
            assert all(math.isclose(getattr(color,c),luminance,abs_tol=.001) for c in "rgb")
        if texture is not None:
            tex = dict(values.m_TexEnvs)["_MainTex"].m_Texture
            assert tex.read().m_Name == texture if texture else not tex.path_id

    computer = next(t for t in xforms.values() if name(t) == "FPSPlayer(PC)" and not t.m_Father.path_id)
    for n in ("FirstPersonCamera", "FirstPersonItemCamera", "ItemsRoot", "Computer"):
        computer = child(computer, n)
    assert any(c.component.deref().read(check_read=False).m_Script.read().m_ClassName == "PlayerItemTablet"
               for c in computer.m_GameObject.read().m_Component if c.component.type.name == "MonoBehaviour")
    for side, word in (("l","left"), ("r","right")):
        hand = child(child(computer, "Player_Hands_"+word), "group2")
        for bone in ("upperarm", "lowerarm1", "lowerarm2", "lowerarm3", "hand"):
            hand = child(hand, f"{bone}_{side}")
        for knuckle in ("index1","middle1","pinky1"):
            child(hand, f"{knuckle}_{side}")
        if side == "l":
            tablet = child(hand,"tablet")
            mesh(tablet,"blinn1",local_extents=(.00250908,.001566407,.000143457),texture="",luminance=0)
            screens = {"display":"DisplayTexture","display_low_battary":"DisplayLowBattery",
                       "display_disable":"Screen","display_no_signal":"DisplayNoSignal"}
            assert len(tablet.m_Children) == len(screens)
            for item,material in screens.items():
                t = child(tablet,item)
                assert not t.m_Children
                mesh(t,material,texture="nosignal 1" if item=="display_no_signal" else None)
        else:
            mobile = child(hand,"pCylinder1")
            high = child(hand,"SurvivalGear_Flashlight_001")
            assert mobile.m_GameObject.read().m_IsActive and not high.m_GameObject.read().m_IsActive
            mesh(mobile,"lambert2",texture="",luminance=0)
            mesh(high,"Flashlight",local_extents=(.024537,.088355,.024383),texture="Atlas_Props_2",luminance=1)
            t = child(child(hand,"mem_Flashlight_Prefab"),"Spotlight")
            # Prove which end is the lens using the authored vertices, and compare
            # its axis with the actual spotlight across all ancestor transforms.
            body = parts(high)["MeshFilter"].read().m_Mesh.read()
            geometry = MeshHandler(body)
            geometry.process()
            vertices = geometry.m_Vertices
            lo = min(v[1] for v in vertices)
            hi = max(v[1] for v in vertices)
            front = max(math.hypot(x,z) for x,y,z in vertices if y < lo+.0005)
            base = max(math.hypot(x,z) for x,y,z in vertices if y > hi-.0005)
            assert front > 1.4 * base
            def direction(transform, axis):
                v = axis
                def cross(a,b):
                    return (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])
                while True:
                    rot, scale = transform.m_LocalRotation, transform.m_LocalScale
                    q = (rot.x, rot.y, rot.z)
                    v = tuple(a*b for a,b in zip(v,(scale.x,scale.y,scale.z)))
                    twice = tuple(2*a for a in cross(q,v))
                    v = tuple(a+rot.w*b+c for a,b,c in zip(v,twice,cross(q,twice)))
                    if not transform.m_Father.path_id:
                        return tuple(a/math.hypot(*v) for a in v)
                    transform = xforms[transform.m_Father.path_id]
            assert sum(a*b for a,b in zip(direction(high,(0,-1,0)),direction(t,(0,0,1)))) > .98
            assert not t.m_Children
            p = parts(t)
            assert set(p) == {"Transform","Light","PlayerFlashlight","FlashLightParams","AudioSource"}
            s = p["Light"].read()
            assert not s.m_Enabled
            assert s.m_Type == 0 and s.m_Intensity == 1 and s.m_Range == 30 and s.m_SpotAngle == 75
            cookie = s.m_Cookie.read()
            assert cookie.m_Name == "FlashlightCookie" and s.m_CullingMask.m_Bits == 0xfffffccf
            image = cookie.image
            assert image.getpixel((0,0))[-1] == 0 and image.getpixel((image.width//2,image.height//2))[-1] > 200
            raw = p["PlayerFlashlight"].get_raw_data()
            assert struct.unpack_from("<iq",raw,32) == (0,p["Light"].path_id)
            assert struct.unpack_from("<iq",raw,44) == (0,0)  # no authored glow renderer on either mobile rig
    return matched


if __name__ == "__main__":
    arg = argparse.ArgumentParser(description=__doc__)
    arg.add_argument("packages", nargs="+", type=Path)
    for package in arg.parse_args().packages:
        print(f"{package.name}: {verify(package)} equipment bindings, two calibrated grips, original light and geometry verified")
