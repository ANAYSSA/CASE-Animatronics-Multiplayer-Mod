using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using UnityEngine;
using UnityEngine.AI;
using UnityEngine.SceneManagement;

namespace CaseCoop.Game
{
    // The game's Assembly-CSharp can't be referenced by an assembly-definition package.
    // Only read named scene members and call a bounded set of the game's public methods.
    internal static class CaseMember
    {
        internal static object Read(Component obj, string name)
        {
            if (!obj) return null;
            var t = obj.GetType();
            var p = t.GetProperty(name, BindingFlags.Public | BindingFlags.Instance);
            if (p != null && p.CanRead) return p.GetValue(obj, null);
            for (; t != null && t != typeof(MonoBehaviour); t = t.BaseType)
            {
                var f = t.GetField(name, BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly);
                if (f != null) return f.GetValue(obj);
            }
            return null;
        }

        internal static MethodInfo Method(Component obj, string name, params Type[] args)
        {
            return obj ? obj.GetType().GetMethod(name, BindingFlags.Instance | BindingFlags.Public, null, args, null) : null;
        }

        internal static int Index(Component story)
        {
            var result = Method(story, "GetIndex")?.Invoke(story, null);
            return result is int index ? index : -1;
        }

        internal static Transform TransformOf(object value)
        {
            if (value is Component c && c) return c.transform;
            return value is GameObject g && g ? g.transform : null;
        }
    }

    [Serializable] internal class CaseActorState
    {
        public string id;
        public Vector3 position, viewPosition;
        public Quaternion rotation;
        public bool moving, running, light, hidden, dead;
        public int generation, appearance;
    }
    [Serializable] internal class CaseObjectState
    {
        public string key;
        public Vector3 position;
        public Quaternion rotation;
        public bool active, locked, on, closed;
        public int animation, door;
        public float phase;
    }
    [Serializable] internal class CaseWorldState
    {
        public int version, story;
        public CaseActorState[] actors;
        public CaseObjectState[] props;
        public CaseAudioCue[] cues;
        public CasePickupState pickups;
    }
    [Serializable] internal class CaseInput
    {
        public string action, key;
        public int generation;
        public CaseActorState pose;
    }

    internal sealed class CaseStation
    {
        internal readonly Component Player, Controller, Story, Flashlight, Interactor;
        internal readonly Dictionary<string, StationProp> Props = new Dictionary<string, StationProp>();
        internal readonly Transform Start;
        internal readonly int SceneHandle;
        internal readonly CaseAudioRelay Audio;
        internal readonly CasePickups Pickups;
        readonly List<Action> restore = new List<Action>();

        internal CaseStation(Scene scene, bool host)
        {
            SceneHandle = scene.handle;
            foreach (var root in scene.GetRootGameObjects())
            foreach (var script in root.GetComponentsInChildren<MonoBehaviour>(true))
            {
                if (!script) continue;
                string type = script.GetType().Name;
                switch (type)
                {
                    case "PlayerHandler": Player = script; break;
                    case "FirstPersonController": Controller = script; break;
                    case "InteractionManager": Interactor = script; break;
                    case "PlayerFlashlight": Flashlight = script; break;
                    case "LineStory": Story = script; break;
                    case "Animatronic": case "Cat": case "Owl": case "Interactible_Door":
                        var prop = new StationProp(script, type == "Interactible_Door");
                        Props.Add(prop.Key, prop);
                        if (!host && !prop.Door) prop.MakeReplica(restore);
                        break;
                }
            }
            Audio = new CaseAudioRelay(scene, Player, host);
            Pickups = new CasePickups(scene, Player);
            if (Player)
            {
                Start = new GameObject("CASE cooperative entrance").transform;
                Start.SetPositionAndRotation(Player.transform.position, Player.transform.rotation);
                SceneManager.MoveGameObjectToScene(Start.gameObject, scene);
            }
        }

        internal void Dispose()
        {
            Audio.Dispose();
            foreach (var action in restore) action();
            if (Start) UnityEngine.Object.Destroy(Start.gameObject);
        }

        internal string KeyForDoor(Component script)
        {
            foreach (var prop in Props.Values) if (prop.Door && prop.Script == script) return prop.Key;
            return null;
        }

        internal Transform Checkpoint()
        {
            var story = CaseMember.Read(Story, "Story") as IList;
            if (story != null)
                for (int i = Math.Min(story.Count - 1, CaseMember.Index(Story)); i >= 0; i--)
                {
                    var point = story[i] as Component;
                    if (!(CaseMember.Read(point, "IsCheckpoint") is bool check) || !check) continue;
                    var spawn = CaseMember.TransformOf(CaseMember.Read(point, "PlayerSpawnCheckpoint"));
                    if (spawn) return spawn;
                }
            return Start;
        }

        internal void MatchStory(int target)
        {
            var points = CaseMember.Read(Story, "Story") as IList;
            if (points == null || target < 0 || target >= points.Count || target == CaseMember.Index(Story)) return;
            CaseMember.Method(Story, "LoadPoint", typeof(int))?.Invoke(Story, new object[] { target });
        }

        internal CaseActorState Capture(string id)
        {
            var t = Player.transform;
            var state = CaseMember.Read(Player, "State")?.ToString();
            var view = CaseMember.Read(Controller, "PlayerCamera") as Camera;
            return new CaseActorState {
                id = id, appearance = CaseAvatarRoster.Selected, position = t.position,
                viewPosition = view ? view.transform.position : t.position + Vector3.up,
                rotation = view ? view.transform.rotation : t.rotation, dead = state == "Dead",
                hidden = state == "InWardrobe" || state == "InWardrobeProcess",
                light = CaseMember.Method(Flashlight, "IsActive")?.Invoke(Flashlight, null) as bool? == true,
                moving = CaseMember.Method(Controller, "IsMove")?.Invoke(Controller, null) as bool? == true,
                running = CaseMember.Read(Controller, "IsRunning") as bool? == true
            };
        }

        internal void MoveTo(Vector3 position, Quaternion rotation)
        {
            var original = CaseMember.Method(Player, "Respawn", typeof(Vector3), typeof(Quaternion));
            if (original != null) original.Invoke(Player, new object[] { position, rotation });
            else
            {
                // Some editions take a Transform. Reuse the real game overload for controller look state.
                var marker = new GameObject("CASE cooperative checkpoint");
                marker.transform.SetPositionAndRotation(position, rotation);
                CaseMember.Method(Player, "Respawn", typeof(Transform))?.Invoke(Player, new object[] { marker.transform });
                UnityEngine.Object.Destroy(marker);
            }
        }

        internal void Controls(bool enabled)
        {
            CaseMember.Method(Controller, "StateControls", typeof(bool))?.Invoke(Controller, new object[] { enabled });
        }
    }

    internal sealed class StationProp
    {
        internal readonly bool Door;
        internal readonly string Key;
        internal readonly MonoBehaviour Script;
        internal readonly Animator Animator;
        internal readonly NavMeshAgent Agent;
        readonly Transform transform;
        int lastDoor = -1;

        internal StationProp(MonoBehaviour script, bool door)
        {
            Script = script; Door = door; transform = script.transform;
            Animator = script.GetComponent<Animator>(); Agent = script.GetComponent<NavMeshAgent>();
            Key = SceneObjectKey.Of(script);
        }

        internal void MakeReplica(List<Action> restore)
        {
            foreach (var b in Script.GetComponentsInChildren<Behaviour>(true))
            {
                if (!b || (b != Script && b != Agent && b.GetType().Name != "AIFindDoor" && !b.GetType().Name.StartsWith("Detect", StringComparison.Ordinal))) continue;
                bool enabled = b.enabled;
                if (b is MonoBehaviour behaviour) behaviour.StopAllCoroutines();
                b.enabled = false;
                restore.Add(() => { if (b) b.enabled = enabled; });
            }
            var body = Script.GetComponent<Rigidbody>();
            if (body) { bool k = body.isKinematic; body.isKinematic = true; restore.Add(() => { if (body) body.isKinematic = k; }); }
            if (Animator) { bool root = Animator.applyRootMotion; Animator.applyRootMotion = false; restore.Add(() => { if (Animator) Animator.applyRootMotion = root; }); }
        }

        internal CaseObjectState Capture()
        {
            var s = new CaseObjectState { key = Key, active = Script.gameObject.activeSelf, position = transform.position, rotation = transform.rotation, door = -1 };
            if (Door)
            {
                object state = CaseMember.Read(Script, "_currentState");
                if (state != null) s.door = Convert.ToInt32(state);
                s.locked = CaseMember.Read(Script, "LockMode") as bool? == true;
                s.on = CaseMember.Read(Script, "IsOn") as bool? == true;
                s.closed = CaseMember.Read(Script, "DoorClosed") as bool? == true;
            }
            else if (Animator && Animator.isActiveAndEnabled && Animator.runtimeAnimatorController && Animator.layerCount > 0)
            {
                var info = Animator.GetCurrentAnimatorStateInfo(0);
                s.animation = info.fullPathHash; s.phase = info.normalizedTime;
            }
            return s;
        }

        internal void Apply(CaseObjectState s)
        {
            if (Script.gameObject.activeSelf != s.active) Script.gameObject.SetActive(s.active);
            if (!s.active) return;
            if (Door)
            {
                ApplyFlag("LockMode", s.locked);
                ApplyFlag("IsOn", s.on);
                ApplyFlag("DoorClosed", s.closed);
                if (s.door < 0 || lastDoor == s.door) return;
                lastDoor = s.door;
                object current = CaseMember.Read(Script, "_currentState");
                if (current == null || Convert.ToInt32(current) == s.door) return;
                if (s.door == 2) CaseMember.Method(Script, "ForceClose")?.Invoke(Script, null);
                else if (s.door == 0 || s.door == 1) CaseMember.Method(Script, "ForceOpen", typeof(bool))?.Invoke(Script, new object[] { s.door == 0 });
                return;
            }
            transform.SetPositionAndRotation(s.position, s.rotation);
            if (Animator && Animator.isActiveAndEnabled && Animator.runtimeAnimatorController && s.animation != 0 && Animator.HasState(0, s.animation))
            {
                var info = Animator.GetCurrentAnimatorStateInfo(0);
                if (info.fullPathHash != s.animation || Mathf.Abs(Mathf.DeltaAngle(info.normalizedTime * 360, s.phase * 360)) > 30f)
                    Animator.Play(s.animation, 0, s.phase);
            }
        }

        void ApplyFlag(string name, bool value)
        {
            var field = Script.GetType().GetProperty(name);
            if (field != null && field.CanWrite && (bool)field.GetValue(Script, null) != value)
                field.SetValue(Script, value, null);
        }

        internal void Interact(CaseStation station)
        {
            if (!Door || !Script.isActiveAndEnabled) return;
            foreach (var method in Script.GetType().GetMethods(BindingFlags.Instance | BindingFlags.Public))
            {
                if (method.Name != "TryInteract") continue;
                var p = method.GetParameters();
                if (p.Length != 1) continue;
                var type = p[0].ParameterType;
                object actor = type == typeof(GameObject) ? (object)station.Player.gameObject :
                    type == typeof(Transform) ? station.Player.transform : typeof(Component).IsAssignableFrom(type) ? station.Player.GetComponent(type) : null;
                if (actor == null) return;
                method.Invoke(Script, new[] { actor });
                return;
            }
        }
    }
}
