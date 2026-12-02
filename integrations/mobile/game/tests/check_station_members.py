"""Check the fixed station adapter bindings in a supplied XAPK/IPA's managed metadata."""
import argparse
import io
from pathlib import Path
import struct
import zipfile

# type -> methods with arity and fields. IL2CPP release stripping can remove public Unity APIs.
REQUIRED = {
    "UnityEngine.Transform": "get_right/0 get_localPosition/0 set_localPosition/1 get_localRotation/0 set_localRotation/1 get_localScale/0 set_localScale/1 set_localEulerAngles/1 set_parent/1 LookAt/1 get_position/0 set_position/1 get_rotation/0 set_rotation/1 get_parent/0 get_childCount/0 GetChild/1 IsChildOf/1",
    "UnityEngine.Object": "get_name/0 FindObjectsOfType/2 op_Implicit/1",
    "UnityEngine.GameObject": "get_activeSelf/0 get_activeInHierarchy/0 SetActive/1 GetComponentInChildren/2",
    "UnityEngine.Behaviour": "get_isActiveAndEnabled/0 get_enabled/0 set_enabled/1",
    "UnityEngine.MonoBehaviour": "IsInvoking/1 StopAllCoroutines/0",
    "UnityEngine.Random": "Range/2",
    "UnityEngine.Physics": "RaycastAll/5 OverlapSphere/4",
    "UnityEngine.Collider": "get_bounds/0 ClosestPoint/1 get_isTrigger/0 get_enabled/0 set_enabled/1",
    "UnityEngine.RaycastHit": "get_transform/0 get_point/0 get_normal/0 get_collider/0",
    "UnityEngine.Rigidbody": "get_isKinematic/0 set_isKinematic/1 set_velocity/1 set_angularVelocity/1",
    "UnityEngine.Animation": "get_isPlaying/0 Stop/0 Play/1 IsPlaying/1 get_Item/1 Sample/0",
    "UnityEngine.AnimationState": "get_time/0 set_time/1 get_length/0",
    "UnityEngine.Animator": "GetCurrentAnimatorStateInfo/1 Play/3 SetBool/2 StringToHash/1 Update/1",
    "UnityEngine.AnimatorStateInfo": "m_FullPath get_normalizedTime/0",
    "UnityEngine.Renderer": "get_enabled/0 set_enabled/1",
    "UnityEngine.AudioSource": "PlayOneShot/1 get_volume/0 get_isPlaying/0 get_clip/0 set_clip/1 set_volume/1 set_spatialBlend/1 set_maxDistance/1 Play/0",
    "UnityEngine.AudioClip": "get_length/0",
    "Settings": "Audio", "Audio": "SoundsVolume",
    "RoomSystem": "RoomName",
    "FirstPersonController": "m_OriginalCameraPosition m_FootstepWalkLeftSounds m_FootstepWalkRightSounds m_FootstepRunLeftSounds m_FootstepRunRightSounds m_FootstepWoodLeftSounds m_FootstepWoodRightSounds m_AudioSource m_NextStep ClearInput/0 StateControls/1 get_ControlsEnabled/0 get_MouseLock/0",
    "AimingControl": "_azimuthNode _clampAzimuth _azimuthMinimumDegress _azimuthMaximumDegress _elevetaionMinimumDegress _elevetaionMaximumDegress SetupRotation/1",
    "Dialogue": "CurrentSpeech ClearStack/0 ResetCurrentVoice/0",
    "PlayerBreathing": "FearSounds PlayLoopGeneral/0", "PlayerHearting": "Play/0",
    "UnityEngine.TextMesh": "get_text/0 set_text/1", "System.String": "Contains/1",
    "LHToolkit.LHElectroPanelLock": "InputCode Code lockParent Enter/1", "OpenLockedDoor": "Door",
    "PhoneInCorridor": "Telephone _phoneInteractable", "PhoneInDirector": "Phone _interactPhone",
    "StationLightControl": "get_StationEnergyMode/0 SetStateInBackground/1",
    "RoomLight": "get_IsOn/0 set_IsOn/1",
    "EnableElectrobox": "LinkToElectrobox", "EnableElectrobox2": "LinkToElectrobox2",
    "Interactible_ElectroBox": "OnStateChange TryInteract/1 AudioSource SwitchSounds get_IsOn/0 EnableInBackground/0 DisableInBackground/0",
    "Interactible_Switch": "AudioSource SwitchSound get_IsOn/0 set_IsOn/1 TryInteract/1",
    "Interactible_Shower": "get_IsOn/0 set_IsOn/1 TryInteract/1",
    "Interactible_Radio": "get_IsOn/0 set_IsOn/1 TryInteract/1",
    "Interactible_StateObjects": "get_IsOn/0 set_IsOn/1 TryInteract/1",
    "Interactible_MetalDoor": "_audio OpenSound get_IsOn/0 set_IsOn/1 TryInteract/1",
    "Interactible_Lamp": "AudioSource SwitchSounds get_Light/0 TryInteract/1",
    "Telephone": "get_IsOn/0 set_IsOn/1",
    "FreeRoamTime": "_timer", "OpenLockedDoorTutorial": "_timer",
    "WakeUp": "SkipMission/1 _tempCameraParent",
    "WakeUpTutorial": "SkipMission/1 _tempCameraParent _aimingControl _tempAzimuthCamera _tempAzimuthMinimumDegress _tempAzimuthMaximumDegress _tempElevetaionMinimumDegress _tempElevetaionMaximumDegress",
    "PlayerInterface": "StatePlayerTips/1 CinematicClip/1 HideSubtitles/0",
    "Screamer": "Length HiddenType Sound AnimatorParameter CameraPositionOffset CameraRotationOffset IsCameraParenting IsCameraOffset",
    "System.Array": "GetValue/1",
    "System.Delegate": "Combine/2 Remove/2 get_Target/0 GetInvocationList/0",
    "InputHandler": "get_Instance/0 get_ActionClick/0",
    "PlayerHandler": "Cinematic PlayCinematicEffect/2 State CurrentWardrobe Audio OnScreamEventStart/0 HideOrShowItems/1 get_PlayerCamera/0 get_PlayerController/0 get_PlayerKeyHander/0 get_HasBattery/0 set_HasBattery/1 get_HasLockpicks/0 set_HasLockpicks/1 Respawn/2",
    "PlayerKeyHangler": "PlayerKeyTypes HaveKey/1 AddKey/1 DeleteKey/1",
    "PlayerKeys": "KeyID",
    "PlayerItemBase": "ItemWielded",
    "PlayerFlashlight": "LightOnSound LightOffSound",
    "PlayerItemTablet": "FlashLight LightOnSound LightOffSound TabletOnSound TabletOffSound WieldFlashlight/0 WieldTablet/0",
    "InteractDelegate": "Invoke/0",
    "LineStory": "GetIndex/0 CurrentStoryPoint Story",
    "Interactible_AnswerQuest": "_complete _win CanInteract/0 OnQuestPlay WinQuest/0 LoseQuest/0",
    "CardQuestGame": "CardList CardTypesList _quest BlockControl PushedCards PushedCardsMax ActionMax PushedCardsList RandomizateGame/0 LeaveGame/0",
    "GameCardType": "FrontSideTexture", "GameCard": "FrontSideTexture",
    "Interactible_Safe2": "_isOpen _process IsOn CanInteract/0 TryInteract/1",
    "PlayerEnergy": "get_Energy/0", "Interactible_Charger": "ChargedEmessiveColor IsOn _hasTablet _switching TabletObject RendererObject ChargingEmessiveColor OnEmessiveColor OffEmessiveColor StartCharging/0 StopCharging/0 Enable/0 Disable/0",
    "Interactible_PlayAnimation": "get_IsCanInteract/0 set_IsCanInteract/1 get_IsOn/0 set_IsOn/1 CanInteract/0 TryInteract/1",
    "PlayInQuest": "Quest Charger",
    "StoryPoint": "IsCheckpoint PlayerSpawnCheckpoint SkipMission/1",
    "StoryTrigger": "OnTriggerEnter/1 OnTriggerExit/1 _onceEnter _onceExit",
    "InteractionManager": "FindInteractable/1 m_LastInteractable m_CurrentCrosshairInteractable m_CurrentInteractable",
    "LHToolkit.LHLock": "lockState _isUnlocking lockpick sweetspot randomSweetspot sweetspotRange sweetspotFalloff rotateRange",
    "RandomClose": "Wardrobes CodePaper CodeProjector",
    "PlayerCondition": "get_IsOn/0 set_IsOn/1",
    "Interactible_Monitor": "CodeTexture _currentMonitorObject get_LockMode/0 set_LockMode/1 CanInteract/0",
    "Interactible_Door": "OnStateChanged/2 GetNextDoorState/1 isOn AnimObject CanOpenDoor/0 CheckCard/0 DoorCloseChance/1 AudioSource DoorOpenSound DoorCloseSound CodeTexture _currentLockObject DoorTypeKey ElectroDoorOpenSound PlaySound/1 Unlock/0 _currentState TryInteract/1 CanInteract/0 ForceClose/0 ForceOpen/1 get_LockMode/0 set_LockMode/1 get_IsOn/0 set_IsOn/1 get_DoorClosed/0 set_DoorClosed/1",
    "Interactible_Wardrobe": "Closed Close/0 LocationType ColliderInside AnimRoot CameraRoot PlayerExitPoint get_Inside/0 TryWardrobe/1 CancelWardrobe/0 StopWardrobeEffects/0",
    "Interactible_Pickup": "CanInteract/0",
    "Interactable": "m_InteractActor InteractDistance OnInteract TryInteract/1 CanInteract/0 get_ColliderCahched/0",
    "PickupItem": "PickUpSound PickupType",
    "PickupKeyCard": "CardID Pickup/2",
    "AIBehaviour": "MoveTo/1",
    "ModelLmLight": "_Light _useLightmapColor1 _currentColor",
    "Animatronic": "_tempLight _lightChanger _modelLmLight Audio LeftWalkSounds RightWalkSounds LeftRunSounds RightRunSounds set_StateEx/1 Screamers FindTransformInChildren/2 get_StateEx/0 get_CanSee/0 get_CanHear/0 _currentAttempt _tempWardrobe NearestPlaceSearch/0 _eyes _isJumpProcess KillDistance SearchDistance",
    "FOV2DEyes": "get_IsSawPlayer/0 IsPlayerVisibleInCamera/3 fovAngle",
    "Owl": "CanSeePlayer KillDistance _owlSawPlayer _isKillProcess Screamers",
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
