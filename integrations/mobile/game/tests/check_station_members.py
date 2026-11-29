"""Check the fixed station adapter bindings in a supplied XAPK/IPA's managed metadata."""
import argparse
import io
from pathlib import Path
import struct
import zipfile

# type -> methods with arity and fields. IL2CPP release stripping can remove public Unity APIs.
REQUIRED = {
    "UnityEngine.Transform": "get_position/0 set_position/1 get_rotation/0 set_rotation/1 get_parent/0 get_childCount/0 GetChild/1 IsChildOf/1",
    "UnityEngine.Object": "get_name/0 FindObjectsOfType/2 op_Implicit/1",
    "UnityEngine.GameObject": "get_activeSelf/0 get_activeInHierarchy/0 SetActive/1 GetComponentInChildren/2",
    "UnityEngine.Behaviour": "get_isActiveAndEnabled/0 get_enabled/0 set_enabled/1",
    "UnityEngine.MonoBehaviour": "IsInvoking/1",
    "UnityEngine.Random": "Range/2",
    "UnityEngine.Physics": "RaycastAll/5",
    "UnityEngine.Collider": "ClosestPoint/1 get_isTrigger/0 get_enabled/0 set_enabled/1",
    "UnityEngine.RaycastHit": "get_transform/0",
    "UnityEngine.Rigidbody": "get_isKinematic/0 set_isKinematic/1",
    "UnityEngine.Animator": "GetCurrentAnimatorStateInfo/1 Play/3",
    "UnityEngine.AnimatorStateInfo": "m_FullPath get_normalizedTime/0",
    "System.Array": "GetValue/1",
    "InputHandler": "get_Instance/0 get_ActionClick/0",
    "PlayerHandler": "State CurrentWardrobe get_PlayerKeyHander/0 get_HasBattery/0 set_HasBattery/1 get_HasLockpicks/0 set_HasLockpicks/1 Respawn/2",
    "PlayerKeyHangler": "PlayerKeyTypes HaveKey/1 AddKey/1 DeleteKey/1",
    "PlayerKeys": "KeyID",
    "PlayerItemBase": "ItemWielded",
    "PlayerItemTablet": "WieldFlashlight/0 WieldTablet/0",
    "LineStory": "GetIndex/0 CurrentStoryPoint Story",
    "StoryPoint": "IsCheckpoint PlayerSpawnCheckpoint SkipMission/1",
    "StoryTrigger": "OnTriggerEnter/1 OnTriggerExit/1 _onceEnter _onceExit",
    "InteractionManager": "m_CurrentCrosshairInteractable m_CurrentInteractable",
    "Interactible_Door": "_currentState TryInteract/1 CanInteract/0 ForceClose/0 ForceOpen/1 get_LockMode/0 set_LockMode/1 get_IsOn/0 set_IsOn/1 get_DoorClosed/0 set_DoorClosed/1",
    "Interactible_Wardrobe": "ColliderInside CancelWardrobe/0 StopWardrobeEffects/0",
    "Interactible_Pickup": "CanInteract/0",
    "Interactable": "InteractDistance",
    "PickupItem": "PickupType",
    "PickupKeyCard": "CardID Pickup/2",
    "AIBehaviour": "MoveTo/1",
    "Animatronic": "get_StateEx/0 get_CanSee/0 get_CanHear/0 _currentAttempt _tempWardrobe NearestPlaceSearch/0 _eyes _isJumpProcess KillDistance SearchDistance",
    "FOV2DEyes": "get_IsSawPlayer/0 IsPlayerVisibleInCamera/3 fovAngle",
    "Owl": "CanSeePlayer KillDistance _owlSawPlayer",
    **{key: "Pickup/2" for key in ("PickupTablet","PickupFlashlight","PickupBattery","PickupBook","PickupLockpicks")},
}


def metadata(path):
    with zipfile.ZipFile(path) as archive:
        if path.suffix.lower() == ".ipa":
            return archive.read(next(n for n in archive.namelist() if n.endswith("/Managed/Metadata/global-metadata.dat")))
        for name in archive.namelist():
            if name.endswith(".apk"):
                with zipfile.ZipFile(io.BytesIO(archive.read(name))) as apk:
                    target = "assets/bin/Data/Managed/Metadata/global-metadata.dat"
                    if target in apk.namelist(): return apk.read(target)
    raise ValueError("No Unity metadata file")


def check(data):
    h = struct.unpack_from("<44I",data)
    if h[0] != 0xFAB11BAF or h[1] not in (27,31): raise ValueError("Expected metadata version 27 or 31")
    def table(i,fmt):
        start,size=h[i:i+2]
        return list(struct.iter_unpack("<"+fmt,data[start:start+size]))
    def name(i):
        off=h[6]+i
        return data[off:data.index(b"\0",off)].decode()
    fields=table(24,"3i")
    methods=table(12,"6i4H" if h[1]==27 else "7i4H")
    classes={}
    for row in table(40,"16i8H2I"):
        key=".".join(x for x in (name(row[1]),name(row[0])) if x)
        if key not in REQUIRED: continue
        values={name(f[0]) for f in fields[row[8]:row[8]+row[18]]}
        values.update(name(m[0])+"/"+str(m[-1]) for m in methods[row[9]:row[9]+row[16]])
        classes.setdefault(key,set()).update(values)
    missing=[key+"."+member for key,expected in REQUIRED.items() for member in expected.split()
             if member not in classes.get(key,set())]
    if missing: raise ValueError("Missing managed records: "+", ".join(missing))
    return sum(len(r.split()) for r in REQUIRED.values())


if __name__ == "__main__":
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("packages",nargs="+",type=Path)
    for package in p.parse_args().packages:
        print(f"{package.name}: {check(metadata(package))} station method/field records found")
