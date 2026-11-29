"""Import settings for Unity 2021's built-in rendering pipeline."""
import hashlib
from pathlib import Path

def guid(path): return hashlib.md5(('casecoop:rocketbox:'+str(path)).encode()).hexdigest()

def folder(path):
    m=Path(str(path)+'.meta')
    if not m.exists():
        key='/'.join(path.parts[path.parts.index('Runtime'):])
        m.write_text(f'fileFormatVersion: 2\nguid: {guid(key)}\nfolderAsset: yes\nDefaultImporter:\n  externalObjects: {{}}\n  userData:\n  assetBundleName:\n  assetBundleVariant:\n')

def material(out, name, alpha=False):
    tex=name+'.png'; p=out/(name+'.mat')
    texid=guid(out.name+'/'+tex)
    (out/(tex+'.meta')).write_text(f'''fileFormatVersion: 2
guid: {texid}
TextureImporter:
  serializedVersion: 11
  mipmaps:
    mipMapMode: 0
    enableMipMap: 1
    sRGBTexture: 1
  isReadable: 0
  textureSettings:
    serializedVersion: 2
    filterMode: 2
    aniso: 2
    wrapU: 0
    wrapV: 0
    wrapW: 0
  maxTextureSize: 1024
  alphaSource: 1
  alphaIsTransparency: {int(alpha)}
  textureType: 0
  textureShape: 1
  userData:
  assetBundleName:
  assetBundleVariant:
''')
    p.write_text(f'''%YAML 1.1
%TAG !u! tag:unity3d.com,2011:
--- !u!21 &2100000
Material:
  serializedVersion: 6
  m_ObjectHideFlags: 0
  m_CorrespondingSourceObject: {{fileID: 0}}
  m_PrefabInstance: {{fileID: 0}}
  m_PrefabAsset: {{fileID: 0}}
  m_Name: {name}
  m_Shader: {{fileID: 46, guid: 0000000000000000f000000000000000, type: 0}}
  m_ShaderKeywords:{' _ALPHATEST_ON' if alpha else ''}
  m_LightmapFlags: 4
  m_EnableInstancingVariants: 1
  m_DoubleSidedGI: {int(alpha)}
  m_CustomRenderQueue: {2450 if alpha else -1}
  stringTagMap: {'{RenderType: TransparentCutout}' if alpha else '{}'}
  disabledShaderPasses: []
  m_SavedProperties:
    serializedVersion: 3
    m_TexEnvs:
    - _MainTex:
        m_Texture: {{fileID: 2800000, guid: {texid}, type: 3}}
        m_Scale: {{x: 1, y: 1}}
        m_Offset: {{x: 0, y: 0}}
    m_Floats:
    - _Mode: {1 if alpha else 0}
    - _Cutoff: 0.35
    - _Glossiness: 0.18
    - _Metallic: 0
    - _SrcBlend: 1
    - _DstBlend: 0
    - _ZWrite: 1
    m_Colors:
    - _Color: {{r: 1, g: 1, b: 1, a: 1}}
''')
    matid=guid(out.name+'/'+p.name)
    (out/(p.name+'.meta')).write_text(f'fileFormatVersion: 2\nguid: {matid}\nNativeFormatImporter:\n  externalObjects: {{}}\n  mainObjectFileID: 2100000\n  userData:\n  assetBundleName:\n  assetBundleVariant:\n')
    return matid

def model(out,mats,clips):
    filename=out.name+'.fbx'
    objects='\n'.join(f'''  - first:
      type: UnityEngine:Material
      assembly: UnityEngine.CoreModule
      name: {mat}
    second: {{fileID: 2100000, guid: {g}, type: 2}}''' for mat,g in mats.items())
    take_list='\n'.join(f'''    - serializedVersion: 16
      name: {label}
      takeName: {take}
      firstFrame: 0
      lastFrame: {last}
      wrapMode: 2
      orientationOffsetY: 0
      level: 0
      cycleOffset: 0
      loop: 1
      loopTime: 1
      loopBlend: 0
      loopBlendOrientation: 0
      loopBlendPositionY: 0
      loopBlendPositionXZ: 0
      keepOriginalOrientation: 1
      keepOriginalPositionY: 1
      keepOriginalPositionXZ: 1
      maskType: 3
      maskSource: {{fileID: 0}}
      additiveReferencePoseFrame: 0
      events: []
      transformMask: []
      curves: []''' for label,take,last in clips)
    (out/(filename+'.meta')).write_text(f'''fileFormatVersion: 2
guid: {guid(out.name+'/'+filename)}
ModelImporter:
  serializedVersion: 21300
  internalIDToNameTable: []
  externalObjects:
{objects}
  materials:
    materialImportMode: 1
    materialName: 0
    materialSearch: 1
    materialLocation: 1
  animations:
    legacyGenerateAnimations: 4
    bakeSimulation: 0
    resampleCurves: 1
    optimizeGameObjects: 0
    animationCompression: 1
    animationRotationError: 0.5
    animationPositionError: 0.5
    animationScaleError: 0.5
    animationWrapMode: 2
    clipAnimations:
{take_list}
    isReadable: 0
  meshes:
    globalScale: 1
    meshCompression: 0
    addColliders: 0
    useFileUnits: 1
    useFileScale: 1
    bakeAxisConversion: 1
    preserveHierarchy: 1
    skinWeightsMode: 0
    maxBonesPerVertex: 4
    minBoneWeight: 0.001
    optimizeBones: 0
  importAnimation: 1
  animationType: 1
  humanoidOversampling: 1
  avatarSetup: 0
  userData:
  assetBundleName:
  assetBundleVariant:
''')
