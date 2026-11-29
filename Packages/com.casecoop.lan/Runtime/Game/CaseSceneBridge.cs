using System;
using System.Collections.Generic;
using System.Linq;
using CaseCoop.Net;
using CaseCoop.World;
using UnityEngine;
using UnityEngine.SceneManagement;
using UnityEngine.UI;

namespace CaseCoop.Game
{
    [DisallowMultipleComponent]
    public sealed class CaseSceneBridge : MonoBehaviour
    {
        const string StationName = "2_PoliceStation";
        const string MenuName = "1_MainMenu";
        const float Period = .10f;
        static CaseSceneBridge current;
        LanSession session;
        CaseStation station;
        CoopLives lives = new CoopLives();
        readonly Dictionary<string, CaseActorState> actors = new Dictionary<string, CaseActorState>();
        readonly Dictionary<string, CasePeerAvatar> avatars = new Dictionary<string, CasePeerAvatar>();
        bool launched, gated;
        int generation;
        float nextTick;
        string pendingWorld, owlTarget;
        Transform owlView, originalOwlView;
        Component trackedOwl;
        public bool NeedsRespawn { get; private set; }

        void Awake() { current = this; }
        void OnEnable() { SceneManager.sceneLoaded += OnSceneLoaded; }
        void OnDisable() { SceneManager.sceneLoaded -= OnSceneLoaded; }

        void OnSceneLoaded(Scene scene, LoadSceneMode mode)
        {
            if (scene.name != StationName || !SourceHooksInstalled || session == null || !session.Connected || !session.Started) return;
            AttachStation(scene);
        }
        void AttachStation(Scene scene)
        {
            if (station != null && station.SceneHandle == scene.handle) return;
            ReleaseScene();
            station = new CaseStation(scene, session.IsHost);
            station.Audio.SetLocalId(session.LocalId);
            pendingWorld = session.LatestWorld;
        }

        static Button LaunchButton()
        {
            var resume = GameObject.Find("UI/Windows/Menu/Left/ButtonLoadGame")?.GetComponent<Button>();
            if (resume && resume.gameObject.activeInHierarchy && resume.interactable) return resume;
            return GameObject.Find("UI/Windows/Menu/Left/ButtonNewGame")?.GetComponent<Button>();
        }

        public static bool SourceHooksInstalled { get; } = Type.GetType("CaseCoop104Hooks, Assembly-CSharp") != null;

        public static bool CanLaunch()
        {
            if (!SourceHooksInstalled) return false;
            var scene = SceneManager.GetActiveScene().name;
            if (scene == StationName) return true;
            var button = scene == MenuName ? LaunchButton() : null;
            return button && button.interactable && Application.CanStreamedLevelBeLoaded(StationName);
        }

        public void Bind(LanSession value)
        {
            if (session == value) return;
            if (session != null)
            {
                session.CommandReceived -= OnCommand;
                session.WorldReceived -= OnWorld;
            }
            ResetRoom();
            session = value;
            if (session == null) return;
            session.CommandReceived += OnCommand;
            session.WorldReceived += OnWorld;
            pendingWorld = session.LatestWorld;
        }

        void ResetRoom()
        {
            ReleaseScene();
            lives = new CoopLives(); actors.Clear(); launched = false;
            nextTick = 0; pendingWorld = null; generation = 0;
        }

        void ReleaseScene()
        {
            if (gated && station != null && station.Controller) station.Controls(true);
            if (trackedOwl && originalOwlView)
                trackedOwl.GetType().GetField("_playerCameraTransform", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)?.SetValue(trackedOwl, originalOwlView);
            if (owlView) Destroy(owlView.gameObject);
            owlTarget = null; trackedOwl = null; owlView = originalOwlView = null;
            gated = NeedsRespawn = false;
            station?.Dispose(); station = null;
            foreach (var avatar in avatars.Values) if (avatar) Destroy(avatar.gameObject);
            avatars.Clear();
        }

        void OnDestroy()
        {
            Bind(null);
            if (current == this) current = null;
        }

        void LateUpdate()
        {
            if (session == null || !SourceHooksInstalled) return;
            if (!session.Connected || !session.Started)
            {
                // Keep a disconnected guest's replica passive until the session resumes or the menu exits.
                if (launched && SceneManager.GetActiveScene().name == MenuName && !session.Started) ResetRoom();
                return;
            }
            var scene = SceneManager.GetActiveScene();
            if (station != null && station.SceneHandle != scene.handle) ReleaseScene();
            if (scene.name == MenuName && !launched)
            {
                var button = LaunchButton();
                if (!button || !button.interactable) return;
                launched = true;
                button.onClick.Invoke();
                return;
            }
            if (scene.name != StationName) return;
            launched = true;
            if (station == null) AttachStation(scene);
            if (!station.Player || Time.unscaledTime < nextTick) return;
            nextTick = Time.unscaledTime + Period;

            if (session.IsHost) HostTick();
            else
            {
                if (!string.IsNullOrEmpty(pendingWorld))
                {
                    ApplyWorld(pendingWorld);
                    pendingWorld = null;
                }
                var pose = station.Capture(session.LocalId);
                session.SendCommand(JsonUtility.ToJson(new CaseInput { action = "pose", pose = pose, generation = generation }));
            }
        }

        void HostTick()
        {
            var roster = session.Players.Where(p => p.Online).ToArray();
            foreach (var p in roster) lives.Register(p.Id);
            var own = station.Capture(session.LocalId);
            if (own.dead) lives.Kill(session.LocalId);
            if (actors.TryGetValue(own.id, out var old)) own.generation = old.generation;
            own.dead = !lives.IsAlive(own.id);
            actors[own.id] = own;
            var online = roster.Where(p => actors.ContainsKey(p.Id)).Select(p => actors[p.Id]).ToArray();
            foreach (var prop in station.Props.Values)
                if (!prop.Door) TrackGuests(prop, online);
            var world = new CaseWorldState { version = 1, story = CaseMember.Index(station.Story),
                actors = online, props = station.Props.Values.Select(p => p.Capture()).ToArray(), cues = station.Audio.Capture(), pickups = station.Pickups.Capture() };
            session.PublishWorld(JsonUtility.ToJson(world));
            Render(online);
        }

        void TrackGuests(StationProp enemy, CaseActorState[] online)
        {
            if (!enemy.Script.isActiveAndEnabled) return;
            var enemyState = CaseMember.Read(enemy.Script, "StateEx")?.ToString();
            if (enemyState == "Offline" || enemyState == "Jump" || enemyState == "Attack") return;
            if (enemy.Script.GetType().Name == "Owl") return; // Its original gaze and teleport logic runs in FixedUpdate for the selected view.
            if (!(CaseMember.Read(enemy.Script, "CanSee") as bool? == true || CaseMember.Read(enemy.Script, "CanHear") as bool? == true)) return;
            Vector3 origin = enemy.Script.transform.position;
            float range = CaseMember.Read(enemy.Script, "SearchDistance") is int r ? r : 10f;
            float kill = CaseMember.Read(enemy.Script, "KillDistance") is float k ? k : 0;
            CaseActorState target = null;
            bool sees = CaseMember.Read(enemy.Script, "CanSee") as bool? == true;
            bool hears = CaseMember.Read(enemy.Script, "CanHear") as bool? == true;
            float nearest = range;
            var host = Array.Find(online, p => p.id == session.LocalId);
            if (host != null && !host.dead && !host.hidden && CanSense(enemy, host, sees, hears))
                nearest = Mathf.Min(range, Vector3.Distance(origin, host.position));
            foreach (var actor in online)
            {
                if (actor.id == session.LocalId || actor.dead || actor.hidden) continue;
                var offset = actor.position - origin;
                var dist = offset.magnitude;
                if (dist > nearest || Mathf.Abs(offset.y) > 2.25f) continue;
                if (!CanSense(enemy, actor, sees, hears)) continue;
                target = actor; nearest = dist;
            }
            if (target == null) return;
            if (nearest <= kill)
            {
                if (lives.Kill(target.id)) station.Audio.Scare(enemy.Script, target.id);
                target.dead = true;
            }
            else if (enemy.Agent && enemy.Agent.isActiveAndEnabled && enemy.Agent.isOnNavMesh)
            {
                CaseMember.Method(enemy.Script, "MoveTo", typeof(Vector3))?.Invoke(enemy.Script, new object[] { target.position });
            }
        }

        bool CanSense(StationProp enemy, CaseActorState actor, bool sees, bool hears)
        {
            Vector3 origin = enemy.Script.transform.position + Vector3.up;
            Vector3 direction = actor.position + Vector3.up - origin;
            if (direction.sqrMagnitude < .001f) return true;
            if (hears && actor.running && direction.sqrMagnitude < 16f) return true;
            if (!sees || (!actor.light && Vector3.Angle(enemy.Script.transform.forward, direction) > 65f)) return false;
            foreach (var hit in Physics.RaycastAll(origin, direction.normalized, direction.magnitude, Physics.DefaultRaycastLayers, QueryTriggerInteraction.Ignore))
                if (!hit.transform.IsChildOf(enemy.Script.transform) && !hit.transform.IsChildOf(station.Player.transform)) return false;
            return true;
        }

        void OnWorld(string data) { pendingWorld = data; }

        void ApplyWorld(string data)
        {
            CaseWorldState state;
            try { state = JsonUtility.FromJson<CaseWorldState>(data); }
            catch (ArgumentException) { return; }
            if (state == null || state.version != 1 || state.actors == null || state.props == null) return;
            station.MatchStory(state.story);
            station.Audio.Apply(state.cues);
            if (state.pickups != null) station.Pickups.Apply(state.pickups);
            foreach (var prop in state.props)
                if (prop != null && prop.key != null && station.Props.TryGetValue(prop.key, out var target)) target.Apply(prop);
            Render(state.actors);
        }

        void Render(CaseActorState[] poses)
        {
            var roster = session.Players;
            foreach (string id in avatars.Keys.Where(key => !poses.Any(p => p != null && p.id == key)).ToArray())
            {
                if (avatars[id]) Destroy(avatars[id].gameObject);
                avatars.Remove(id);
            }
            foreach (var pose in poses)
            {
                if (pose == null || string.IsNullOrEmpty(pose.id)) continue;
                if (pose.id == session.LocalId)
                {
                    if (pose.generation > generation)
                    {
                        generation = pose.generation;
                        station.MoveTo(pose.position, pose.rotation);
                    }
                    NeedsRespawn = pose.dead;
                    if (gated != pose.dead)
                    {
                        gated = pose.dead;
                        station.Controls(!gated);
                    }
                    continue;
                }
                var member = Array.Find(roster, p => p.Id == pose.id && p.Online);
                if (member == null) continue;
                if (!avatars.TryGetValue(pose.id, out var avatar) || !avatar)
                    avatars[pose.id] = avatar = CasePeerAvatar.Create(pose.id, member.Name, null);
                bool duplicate = Array.Exists(roster, other => other.Online && other.Id != member.Id && other.Name == member.Name);
                avatar.SetName(duplicate ? member.Name + " · " + member.Id.Substring(0, Math.Min(6, member.Id.Length)) : member.Name);
                avatar.SetAppearance(pose.appearance);
                avatar.SetPose(pose.position, pose.rotation, pose.moving, pose.running, pose.light, pose.hidden || pose.dead);
            }
        }

        public void RequestRespawn()
        {
            if (NeedsRespawn && session != null && session.Connected && session.Started)
                session.SendCommand(JsonUtility.ToJson(new CaseInput { action = "respawn", generation = generation }));
        }

        // Called at the top of Owl.FixedUpdate. True skips the native update only when nobody is available.
        public static bool TryChooseOwlView(Component owl, ref Transform view)
        {
            var bridge = current;
            if (!bridge || bridge.station == null || bridge.session == null || !bridge.session.Started) return false;
            if (!bridge.session.IsHost) return true;
            if (bridge.trackedOwl != owl)
            {
                bridge.trackedOwl = owl;
                bridge.originalOwlView = view;
            }
            if (!bridge.originalOwlView) return false;
            var roster = bridge.session.Players;
            var nativeView = bridge.originalOwlView;
            string id = bridge.session.LocalId;
            bridge.lives.Register(id);
            bool hasHost = bridge.actors.TryGetValue(id, out var host);
            bool hostAvailable = bridge.lives.IsAlive(id) && (!hasHost || !host.hidden);
            float nearest = hostAvailable ? (nativeView.position - owl.transform.position).sqrMagnitude : float.PositiveInfinity;
            var head = CaseMember.Read(owl, "HeadBone") as Transform;
            Vector3 eye = head ? head.position : owl.transform.position + Vector3.up;
            int mask = CaseMember.Read(owl, "IgnoreLayersVision") is LayerMask layers ? ~layers.value : Physics.DefaultRaycastLayers;
            bool visible = hostAvailable && bridge.OwlCanSee(eye, nativeView.position, mask, owl);
            CaseActorState remote = null;
            foreach (var actor in bridge.actors.Values)
            {
                if (actor.id == id || !bridge.lives.IsAlive(actor.id) || actor.hidden ||
                    !Array.Exists(roster, member => member.Online && member.Id == actor.id)) continue;
                float distance = (actor.viewPosition - owl.transform.position).sqrMagnitude;
                bool candidateVisible = bridge.OwlCanSee(eye, actor.viewPosition, mask, owl);
                if ((!candidateVisible && visible) || (candidateVisible == visible && distance >= nearest)) continue;
                nearest = distance; visible = candidateVisible; remote = actor;
            }
            if (remote == null)
            {
                bridge.owlTarget = hostAvailable ? id : null;
                view = nativeView;
                return !hostAvailable;
            }
            if (!bridge.owlView)
            {
                bridge.owlView = new GameObject("CASE Owl cooperative viewpoint").transform;
                SceneManager.MoveGameObjectToScene(bridge.owlView.gameObject, owl.gameObject.scene);
            }
            bridge.owlView.SetPositionAndRotation(remote.viewPosition, remote.rotation);
            view = bridge.owlView;
            bridge.owlTarget = remote.id;
            return false;
        }

        bool OwlCanSee(Vector3 eye, Vector3 view, int mask, Component owl)
        {
            var delta = view - eye;
            if (delta.sqrMagnitude < .001f) return true;
            foreach (var hit in Physics.RaycastAll(eye, delta.normalized, delta.magnitude, mask, QueryTriggerInteraction.Ignore))
                if (!hit.transform.IsChildOf(owl.transform) && !hit.transform.IsChildOf(station.Player.transform)) return false;
            return true;
        }

        public static bool TryCoopDeath(Component source)
        {
            if (!current || current.station == null || current.session == null || !current.session.Started ||
                !source || source.gameObject.scene.handle != current.station.SceneHandle) return false;
            // Only the host simulates attacks. The original attack coroutine otherwise changes the entire scene.
            if (current.session.IsHost)
            {
                bool owlAttack = source == current.trackedOwl;
                string victim = owlAttack ? current.owlTarget : current.session.LocalId;
                if (victim == null) return true;
                current.lives.Register(victim);
                if (current.lives.Kill(victim))
                {
                    if (current.actors.TryGetValue(victim, out var actor)) actor.dead = true;
                    if (source != current.station.Player) current.station.Audio.Scare(source, victim);
                }
                if (source.GetType().Name == "Animatronic" || source.GetType().Name == "Cat")
                    CaseMember.Method(source, "SetIdleTemp", typeof(float))?.Invoke(source, new object[] { 2f });
            }
            return true;
        }

        // Called from the original player interaction. Returning true consumes the guest input.
        public static bool RouteDoorIntent(Component door, GameObject interactor) => RouteIntent("door", door, interactor);
        public static bool RoutePickupIntent(Component item, GameObject interactor) => RouteIntent("pickup", item, interactor);

        static bool RouteIntent(string action, Component subject, GameObject interactor)
        {
            if (!current || current.station == null || !current.station.Player || !subject ||
                interactor != current.station.Player.gameObject || current.session == null) return false;
            if (current.session.IsHost && action != "pickup") return false;
            string key = action == "pickup" ? current.station.Pickups.KeyFor(subject) : current.station.KeyForDoor(subject);
            if (key == null) return false;
            if (current.session.IsHost)
            {
                current.lives.Register(current.session.LocalId);
                if (current.lives.CanPlay(current.session.LocalId)) current.station.Pickups.HandleIntent(key, interactor.transform.position);
                return true;
            }
            if (current.session.Connected && current.session.Started && !current.NeedsRespawn)
                current.session.SendCommand(JsonUtility.ToJson(new CaseInput { action = action, key = key, generation = current.generation }));
            return true;
        }

        static bool Finite(float v) { return !float.IsNaN(v) && !float.IsInfinity(v); }
        static bool ValidPose(CaseActorState p)
        {
            if (p == null || !Finite(p.position.sqrMagnitude) || p.position.sqrMagnitude > 100000000 ||
                !Finite(p.viewPosition.sqrMagnitude) || (p.viewPosition - p.position).sqrMagnitude > 36f) return false;
            float length = Quaternion.Dot(p.rotation, p.rotation);
            return Finite(length) && Mathf.Abs(length - 1f) < .05f;
        }

        void OnCommand(string id, string data)
        {
            if (station == null || !station.Player || !session.IsHost || !session.Players.Any(p => p.Id == id && p.Online)) return;
            CaseInput c;
            try { c = JsonUtility.FromJson<CaseInput>(data); }
            catch (ArgumentException) { return; }
            if (c == null) return;
            lives.Register(id);
            actors.TryGetValue(id, out var previous);
            if (c.generation != (previous?.generation ?? 0)) return;
            if (c.action == "respawn" && previous != null && !lives.IsAlive(id))
            {
                var spawn = station.Checkpoint();
                if (!spawn || !lives.Respawn(id)) return;
                previous.position = spawn.position; previous.rotation = spawn.rotation;
                previous.dead = false; previous.hidden = false; previous.generation++;
                if (id == session.LocalId)
                {
                    generation = previous.generation; station.MoveTo(spawn.position, spawn.rotation);
                }
            }
            else if (lives.CanPlay(id) && c.action == "pose" && id != session.LocalId && ValidPose(c.pose))
            {
                c.pose.id = id; c.pose.dead = false; c.pose.generation = c.generation;
                c.pose.appearance = CaseAvatarRoster.Normalize(c.pose.appearance);
                actors[id] = c.pose;
            }
            else if (lives.CanPlay(id) && c.action == "pickup" && c.key != null && previous != null)
                station.Pickups.HandleIntent(c.key, previous.position);
            else if (lives.CanPlay(id) && c.action == "door" && c.key != null && previous != null &&
                     station.Props.TryGetValue(c.key, out var door) && door.Door &&
                     Vector3.Distance(door.Script.transform.position, previous.position) <= 3f)
                door.Interact(station);
        }
    }
}
