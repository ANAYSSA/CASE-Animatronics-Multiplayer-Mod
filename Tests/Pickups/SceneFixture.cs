// Stand-ins for the scene operations that need a running Unity player. The test compiles
// the shipping CasePickups.cs itself so intent validation and state application are exercised.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
namespace UnityEngine
{
    public class Object { public static implicit operator bool(Object obj) => obj != null; }
    public class Component : Object
    {
        public GameObject gameObject;
        public Transform transform => gameObject.transform;
        public int GetInstanceID() => GetHashCode();
        public Component GetComponent(string type) => gameObject.scripts.FirstOrDefault(s => s.GetType().Name == type);
        public T[] GetComponentsInChildren<T>(bool _) => gameObject.scripts.OfType<T>().ToArray();
    }
    public class MonoBehaviour : Component { public bool isActiveAndEnabled => gameObject.activeSelf; }
    public struct Vector3
    {
        public float x,y,z;
        public Vector3(float x, float y, float z) { this.x=x; this.y=y; this.z=z; }
        public static Vector3 up => new Vector3(0,1,0);
        public static Vector3 operator +(Vector3 a, Vector3 b) => new Vector3(a.x+b.x,a.y+b.y,a.z+b.z);
        public static Vector3 operator -(Vector3 a, Vector3 b) => new Vector3(a.x-b.x,a.y-b.y,a.z-b.z);
        public static Vector3 operator *(Vector3 a, float f) => new Vector3(a.x*f,a.y*f,a.z*f);
        public static Vector3 operator /(Vector3 a, float f) => a * (1/f);
        public float magnitude => (float)Math.Sqrt(x*x+y*y+z*z);
    }
    public struct Quaternion {}
    public class Transform
    {
        public GameObject gameObject;
        public string name => gameObject.name;
        public Transform parent;
        public int siblingIndex;
        public int GetSiblingIndex() => siblingIndex;
        public Vector3 position; public Quaternion rotation;
        public bool IsChildOf(Transform t) => this == t;
        public void SetPositionAndRotation(Vector3 p, Quaternion r) { position=p; rotation=r; }
    }
    public class GameObject : Object
    {
        public string name; public bool activeSelf=true;
        public readonly Transform transform;
        public UnityEngine.SceneManagement.Scene scene;
        public GameObject() { transform=new Transform { gameObject=this }; }
        public readonly List<Component> scripts=new List<Component>();
        public T Attach<T>() where T : Component,new() { var t=new T { gameObject=this }; scripts.Add(t); return t; }
        public T[] GetComponentsInChildren<T>(bool _) => scripts.OfType<T>().ToArray();
        public void SetActive(bool value) { activeSelf=value; }
    }
    public struct RaycastHit { public Transform transform; }
    public enum QueryTriggerInteraction { Ignore }
    public static class Physics
    {
        public const int DefaultRaycastLayers=0;
        public static RaycastHit[] hits=Array.Empty<RaycastHit>();
        public static RaycastHit[] RaycastAll(Vector3 p,Vector3 d,float reach,int layers,QueryTriggerInteraction q) => hits;
    }
}
namespace UnityEngine.SceneManagement
{
    public struct Scene { public UnityEngine.GameObject[] roots; public UnityEngine.GameObject[] GetRootGameObjects() => roots; }
}
namespace CaseCoop.Game
{
    using UnityEngine;
    internal static class CaseMember
    {
        public static object Read(Component item,string name) => item?.GetType().GetField(name)?.GetValue(item) ?? item?.GetType().GetProperty(name)?.GetValue(item);
        public static MethodInfo Method(Component item,string name,params Type[] args) => item?.GetType().GetMethod(name,args);
    }
}
