using System;
using System.Collections;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using UnityEngine;
using UnityEngine.SceneManagement;

namespace CaseCoop.Game
{
    [Serializable] internal sealed class CasePickupEntry
    {
        public string key;
        public bool active;
        public Vector3 position;
        public Quaternion rotation;
    }

    [Serializable] internal sealed class CasePickupState
    {
        public CasePickupEntry[] items;
        public string[] keys;
        public bool hasKeyInfo, battery, lockpicks, flashlight, tablet;
    }

    internal sealed class CasePickups
    {
        sealed class Item
        {
            internal MonoBehaviour script, interactable;
            internal string type;
            internal MethodInfo pickup;
            internal bool claimed;
        }

        readonly Dictionary<string, Item> items = new Dictionary<string, Item>();
        readonly Dictionary<int, string> keysByInstance = new Dictionary<int, string>();
        readonly Component player, keyHandler, equipment;
        readonly MethodInfo haveKey, addKey, deleteKey;
        readonly HashSet<string> knownKeys = new HashSet<string>(StringComparer.Ordinal);
        bool flashlight, tablet;

        internal CasePickups(Scene scene, Component player)
        {
            this.player = player;
            if (!player) return;
            equipment = player.GetComponentsInChildren<MonoBehaviour>(true).FirstOrDefault(b => b && b.GetType().Name == "PlayerItemTablet");
            keyHandler = CaseMember.Read(player, "PlayerKeyHander") as Component;
            if (!keyHandler) keyHandler = player.GetComponent("PlayerKeyHangler");
            haveKey = CaseMember.Method(keyHandler, "HaveKey", typeof(string));
            addKey = CaseMember.Method(keyHandler, "AddKey", typeof(string));
            deleteKey = CaseMember.Method(keyHandler, "DeleteKey", typeof(string));
            if (CaseMember.Read(keyHandler, "PlayerKeyTypes") is IEnumerable catalogue)
                foreach (var slot in catalogue)
                {
                    var id = slot?.GetType().GetField("KeyID")?.GetValue(slot) as string;
                    if (!string.IsNullOrEmpty(id)) knownKeys.Add(id);
                }

            foreach (var root in scene.GetRootGameObjects())
            foreach (var script in root.GetComponentsInChildren<MonoBehaviour>(true))
            {
                if (!script) continue;
                string type = script.GetType().Name;
                switch (type)
                {
                    case "PickupBattery": case "PickupBook": case "PickupFlashlight":
                    case "PickupKeyCard": case "PickupLockpicks": case "PickupTablet":
                        break;
                    default: continue;
                }
                var method = CaseMember.Method(script, "Pickup", player.GetType(), typeof(bool));
                if (method == null) continue;
                string key = SceneObjectKey.Of(script);
                if (items.ContainsKey(key)) continue;
                items.Add(key, new Item { script = script, type = type, pickup = method,
                    interactable = script.GetComponent("Interactible_Pickup") as MonoBehaviour });
                keysByInstance[script.GetInstanceID()] = key;
                if (CaseMember.Read(script, "CardID") is string id && id.Length > 0) knownKeys.Add(id);
            }
        }

        internal string KeyFor(Component item)
        {
            return item && keysByInstance.TryGetValue(item.GetInstanceID(), out var key) ? key : null;
        }

        internal void HandleIntent(string key, Vector3 position)
        {
            if (key == null || !items.TryGetValue(key, out var item) || item.claimed || !item.script ||
                !item.script.isActiveAndEnabled || !player) return;
            var target = item.script.transform;
            float reach = 3f;
            if (Convert.ToInt32(CaseMember.Read(item.script, "PickupType")) == 1)
            {
                var interact = item.interactable;
                if (!interact || !interact.isActiveAndEnabled ||
                    !(CaseMember.Method(interact, "CanInteract")?.Invoke(interact, null) is bool can) || !can) return;
                if (CaseMember.Read(interact, "InteractDistance") is float distance && distance > 0) reach = distance;
            }
            var origin = position + Vector3.up * .9f;
            var offset = target.position - origin;
            float length = offset.magnitude;
            if (float.IsNaN(length) || length > reach) return;
            if (length > .01f)
                foreach (var hit in Physics.RaycastAll(origin, offset / length, length, Physics.DefaultRaycastLayers, QueryTriggerInteraction.Ignore))
                    if (!hit.transform.IsChildOf(target) && !hit.transform.IsChildOf(player.transform)) return;

            // Stock pickup overrides notify story listeners synchronously and normally Destroy at end of frame.
            // Reserve first so two players or reentrant listeners cannot award the item twice.
            item.claimed = true;
            item.pickup.Invoke(item.script, new object[] { player, true });
            if (item.type == "PickupFlashlight") flashlight = true;
            if (item.type == "PickupTablet") tablet = true;
        }

        internal CasePickupState Capture()
        {
            var state = new CasePickupState {
                items = new CasePickupEntry[items.Count],
                hasKeyInfo = keyHandler && haveKey != null,
                battery = CaseMember.Read(player, "HasBattery") is bool b && b,
                lockpicks = CaseMember.Read(player, "HasLockpicks") is bool l && l,
                flashlight = flashlight, tablet = tablet
            };
            if (state.hasKeyInfo) state.keys = knownKeys.Where(HasKey).ToArray();
            int index = 0;
            foreach (var pair in items)
            {
                var item = pair.Value;
                var entry = new CasePickupEntry { key = pair.Key };
                if (item.script && !item.claimed)
                {
                    entry.active = item.script.gameObject.activeSelf;
                    entry.position = item.script.transform.position;
                    entry.rotation = item.script.transform.rotation;
                }
                state.items[index++] = entry;
            }
            return state;
        }

        internal void Apply(CasePickupState state)
        {
            if (state == null || !player) return;
            if (state.items != null)
                foreach (var entry in state.items)
                {
                    if (entry == null || entry.key == null || !items.TryGetValue(entry.key, out var item) || !item.script) continue;
                    var obj = item.script.gameObject;
                    if (entry.active) obj.transform.SetPositionAndRotation(entry.position, entry.rotation);
                    if (entry.active != obj.activeSelf) obj.SetActive(entry.active);
                }
            if (state.hasKeyInfo && keyHandler && haveKey != null && addKey != null && deleteKey != null)
                foreach (var id in knownKeys)
                {
                    bool wanted = state.keys != null && Array.IndexOf(state.keys, id) >= 0;
                    if (wanted != HasKey(id)) (wanted ? addKey : deleteKey).Invoke(keyHandler, new object[] { id });
                }
            SetPlayerFlag("HasBattery", state.battery);
            SetPlayerFlag("HasLockpicks", state.lockpicks);
            if ((state.flashlight && !flashlight) || (state.tablet && !tablet))
            {
                if (!equipment) return;
                var wielded = equipment.GetType().GetField("ItemWielded");
                if (wielded != null) wielded.SetValue(equipment, true);
                if (state.flashlight && !flashlight) flashlight = Wield(equipment, "WieldFlashlight");
                if (state.tablet && !tablet) tablet = Wield(equipment, "WieldTablet");
            }
        }

        static bool Wield(Component equipment, string method)
        {
            var action = CaseMember.Method(equipment, method);
            if (action == null) return false;
            action.Invoke(equipment, null);
            return true;
        }
        bool HasKey(string id) { return (bool)haveKey.Invoke(keyHandler, new object[] { id }); }
        void SetPlayerFlag(string name, bool value)
        {
            var prop = player.GetType().GetProperty(name);
            if (prop != null && prop.CanWrite && (bool)prop.GetValue(player, null) != value) prop.SetValue(player, value, null);
        }
    }
}
