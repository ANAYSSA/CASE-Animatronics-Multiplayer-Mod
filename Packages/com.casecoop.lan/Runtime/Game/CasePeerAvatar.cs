using System;
using UnityEngine;

namespace CaseCoop.Game
{
    // Only the remote player gets a third-person body; the local player keeps the station camera.
    public sealed class CasePeerAvatar : MonoBehaviour
    {
        Transform visual, head, forearm, hand, flashlight;
        TextMesh nameplate;
        GameObject body;
        Animation motion;
        Camera viewer;
        int appearance = -1;
        Vector3 target;
        Quaternion facing, headBeforeTilt, forearmBeforeLift;
        bool placed, moving, running, lit, tilted, lifted;
        string currentClip;

        public static CasePeerAvatar Create(string id, string displayName, Transform parent)
        {
            var root = new GameObject("LAN partner " + id);
            root.transform.SetParent(parent, false);
            var peer = root.AddComponent<CasePeerAvatar>();
            peer.visual = new GameObject("Partner visuals").transform;
            peer.visual.SetParent(root.transform, false);
            peer.nameplate = new GameObject("Nickname").AddComponent<TextMesh>();
            var label = peer.nameplate;
            label.transform.SetParent(peer.visual, false);
            label.transform.localPosition = Vector3.up * 2.08f;
            label.text = displayName;
            label.richText = false;
            label.fontSize = 54;
            label.characterSize = .055f;
            label.anchor = TextAnchor.MiddleCenter;
            label.alignment = TextAlignment.Center;
            label.color = new Color32(232, 235, 215, 255);
            peer.visual.gameObject.SetActive(false);
            return peer;
        }

        public void SetName(string value)
        {
            if (nameplate.text != value) nameplate.text = value;
        }

        public void SetAppearance(int index)
        {
            index = CaseAvatarRoster.Normalize(index);
            if (index == appearance) return;
            string path = CaseAvatarRoster.ResourcePath(index);
            var source = Resources.Load<GameObject>(path);
            if (!source)
            {
                Debug.LogError("Missing CASE co-op character at " + path);
                appearance = index;
                return;
            }
            if (body)
            {
                body.SetActive(false);
                Destroy(body);
            }
            appearance = index;
            body = Instantiate(source, visual, false);
            if (flashlight) Destroy(flashlight.gameObject);
            head = forearm = hand = flashlight = null;
            tilted = lifted = false;
            motion = body.GetComponentInChildren<Animation>(true);
            if (!motion) motion = body.AddComponent<Animation>();
            motion.playAutomatically = false;
            foreach (var clip in Resources.LoadAll<AnimationClip>(path))
            {
                if (!clip.legacy || clip.name.StartsWith("__preview__", StringComparison.Ordinal)) continue;
                string name = clip.name.Substring(clip.name.LastIndexOf('|') + 1);
                if (name != "Idle" && name != "Walk" && name != "Run") continue;
                if (!motion.GetClip(name)) motion.AddClip(clip, name);
                motion[name].wrapMode = WrapMode.Loop;
            }
            currentClip = null;
            foreach (var bone in body.GetComponentsInChildren<Transform>(true))
            {
                switch (bone.name)
                {
                    case "Bip01 Head": head = bone; break;
                    case "Bip01 R Forearm": forearm = bone; break;
                    case "Bip01 R Hand": hand = bone; break;
                }
            }
            if (hand) flashlight = MakeTorch(visual);
        }

        static Transform MakeTorch(Transform parent)
        {
            var torch = new GameObject("Partner flashlight").transform;
            torch.SetParent(parent, false);
            // Primitive renderers share Unity's material. Colour per instance avoids allocating material copies.
            TorchPart(torch, "Grip", .028f, .118f, 0, new Color32(38, 42, 45, 255));
            TorchPart(torch, "Bezel", .037f, .032f, .072f, new Color32(51, 53, 54, 255));
            TorchPart(torch, "Lens", .030f, .004f, .09f, new Color32(225, 222, 179, 255));
            torch.gameObject.SetActive(false);
            return torch;
        }

        static void TorchPart(Transform parent, string name, float radius, float length, float z, Color color)
        {
            var part = GameObject.CreatePrimitive(PrimitiveType.Cylinder);
            part.name = name;
            var collider = part.GetComponent<Collider>();
            collider.enabled = false;
            Destroy(collider);
            var t = part.transform;
            t.SetParent(parent, false);
            t.localPosition = new Vector3(0, 0, z);
            t.localRotation = Quaternion.Euler(90, 0, 0);
            t.localScale = new Vector3(radius * 2, length / 2, radius * 2);
            var block = new MaterialPropertyBlock();
            block.SetColor("_Color", color);
            part.GetComponent<Renderer>().SetPropertyBlock(block);
        }

        public void SetPose(Vector3 position, Quaternion rotation, bool moving, bool running,
                            bool flashlightOn, bool hiddenOrDead)
        {
            if (!placed || Vector3.SqrMagnitude(position - transform.position) > 9f || !visual.gameObject.activeSelf)
                transform.SetPositionAndRotation(position, Quaternion.Euler(0, rotation.eulerAngles.y, 0));
            placed = true;
            target = position;
            facing = rotation;
            this.moving = moving;
            this.running = running;
            lit = flashlightOn;
            if (flashlight) flashlight.gameObject.SetActive(lit);
            visual.gameObject.SetActive(!hiddenOrDead);
            if (hiddenOrDead) currentClip = null;
        }

        void Update()
        {
            if (tilted && head) head.localRotation = headBeforeTilt;
            if (lifted && forearm) forearm.localRotation = forearmBeforeLift;
            tilted = lifted = false;
            if (!placed || !visual.gameObject.activeSelf || !motion) return;
            string clip = moving ? (running ? "Run" : "Walk") : "Idle";
            if (clip == currentClip) return;
            if (motion.GetClip(clip)) motion.CrossFade(clip, .16f);
            currentClip = clip;
        }

        void LateUpdate()
        {
            if (!placed || !visual.gameObject.activeSelf) return;
            float t = 1 - Mathf.Exp(-Time.unscaledDeltaTime * 18);
            transform.position = Vector3.Lerp(transform.position, target, t);
            transform.rotation = Quaternion.Slerp(transform.rotation, Quaternion.Euler(0, facing.eulerAngles.y, 0), t);
            float pitch = Mathf.Clamp(Mathf.DeltaAngle(0, facing.eulerAngles.x), -50, 50);
            if (head)
            {
                headBeforeTilt = head.localRotation;
                head.rotation = Quaternion.AngleAxis(pitch, transform.right) * head.rotation;
                tilted = true;
            }
            if (lit && forearm && flashlight)
            {
                forearmBeforeLift = forearm.localRotation;
                forearm.rotation = Quaternion.AngleAxis(-45, transform.right) * forearm.rotation;
                flashlight.SetPositionAndRotation(hand.position, transform.rotation * Quaternion.Euler(pitch, 0, 0));
                lifted = true;
            }
            if (!viewer || !viewer.isActiveAndEnabled) viewer = Camera.main;
            if (viewer) nameplate.transform.rotation = viewer.transform.rotation;
        }
    }
}
