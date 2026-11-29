using System;
using UnityEngine;
using UnityEngine.EventSystems;
using UnityEngine.UI;

namespace CaseCoop.UI
{
    // Copy only the visible parts of each control. A shop button's purchase listener
    // and a localized label's original localization key must stay with their owners.
    internal sealed class CaseMenuSkin
    {
        sealed class ButtonFace
        {
            public Sprite Sprite;
            public Image.Type Type;
            public Material Material;
            public Color Color;
            public ColorBlock States;
            public SpriteState Sprites;
            public Selectable.Transition Transition;
        }

        readonly ButtonFace ordinary;
        readonly ButtonFace primary;
        readonly RuntimeAnimatorController originalAnimation;
        readonly AnimationTriggers triggers;
        readonly string labelName;
        readonly Font font;
        readonly FontStyle fontStyle;
        readonly Material textMaterial;
        readonly Color ink;
        readonly AudioSource audio;
        readonly AudioClip click;

        public CaseMenuSkin(Button original, Image green, AudioSource audio, AudioClip click)
        {
            ordinary = ReadFace(original, original.targetGraphic as Image, new Color(.29f, .29f, .29f));
            primary = ReadFace(original, green, new Color(.21f, .36f, .19f));
            // In the shop the green strip is a child Image at full opacity. The
            // original Button tints the card behind it, not this strip.
            primary.States = ColorBlock.defaultColorBlock;
            primary.Transition = Selectable.Transition.ColorTint;
            if (original.animator) originalAnimation = original.animator.runtimeAnimatorController;
            triggers = original.animationTriggers;
            if (originalAnimation && original.transition == Selectable.Transition.Animation)
                ordinary.Transition = Selectable.Transition.Animation;
            Text label = original.GetComponentInChildren<Text>(true);
            labelName = label ? label.name : "Text";
            font = label && label.font ? label.font : Resources.GetBuiltinResource<Font>("Arial.ttf");
            fontStyle = label ? label.fontStyle : FontStyle.Normal;
            textMaterial = label ? label.material : null;
            ink = label ? label.color : Color.white;
            this.audio = audio;
            this.click = click;
        }

        static ButtonFace ReadFace(Button source, Image image, Color fallback)
        {
            return new ButtonFace
            {
                Sprite = image ? image.overrideSprite : null,
                Type = image ? image.type : Image.Type.Simple,
                Material = image ? image.material : null,
                Color = image ? image.color : fallback,
                States = source ? source.colors : ColorBlock.defaultColorBlock,
                Sprites = source ? source.spriteState : default(SpriteState),
                Transition = source && source.transition == Selectable.Transition.SpriteSwap
                    ? Selectable.Transition.SpriteSwap : Selectable.Transition.ColorTint
            };
        }

        internal static RectTransform Rect(string name, Transform parent)
        {
            var obj = new GameObject(name, typeof(RectTransform));
            var rect = (RectTransform)obj.transform;
            rect.SetParent(parent, false);
            if (parent) obj.layer = parent.gameObject.layer;
            return rect;
        }

        internal static void Stretch(RectTransform rect, float horizontal = 0, float vertical = 0)
        {
            rect.anchorMin = Vector2.zero;
            rect.anchorMax = Vector2.one;
            rect.offsetMin = new Vector2(horizontal, vertical);
            rect.offsetMax = new Vector2(-horizontal, -vertical);
        }

        internal Text Text(RectTransform rect, string value, int size, TextAnchor align = TextAnchor.MiddleCenter)
        {
            var text = rect.gameObject.AddComponent<Text>();
            text.font = font;
            text.fontStyle = fontStyle;
            text.material = textMaterial;
            text.color = ink;
            text.fontSize = size;
            text.resizeTextForBestFit = true;
            text.resizeTextMinSize = Math.Min(size, 15);
            text.resizeTextMaxSize = size;
            text.alignment = align;
            text.supportRichText = false;
            text.raycastTarget = false;
            text.text = value;
            return text;
        }

        internal Button Button(RectTransform rect, string title, Action action, bool accent = false, int size = 22)
        {
            var face = accent ? primary : ordinary;
            var image = rect.gameObject.AddComponent<Image>();
            image.sprite = face.Sprite;
            image.type = face.Type;
            image.material = face.Material;
            image.color = face.Color;
            if (face.Transition == Selectable.Transition.Animation)
                rect.gameObject.AddComponent<Animator>().runtimeAnimatorController = originalAnimation;
            var button = rect.gameObject.AddComponent<Button>();
            button.targetGraphic = image;
            button.transition = face.Transition;
            button.colors = face.States;
            button.spriteState = face.Sprites;
            if (face.Transition == Selectable.Transition.Animation) button.animationTriggers = triggers;
            var label = Rect(labelName, rect);
            Stretch(label, 8, 2);
            Text(label, title, size);
            button.onClick.AddListener(() =>
            {
                if (audio && click) audio.PlayOneShot(click);
                action();
            });
            return button;
        }

        internal InputField Field(RectTransform rect, string value, string hint, int limit, bool password)
        {
            var background = rect.gameObject.AddComponent<Image>();
            background.color = new Color(.11f, .12f, .11f);
            var field = rect.gameObject.AddComponent<InputField>();
            field.targetGraphic = background;
            var textRect = Rect("Text", rect);
            Stretch(textRect, 14, 3);
            var text = Text(textRect, "", 23, TextAnchor.MiddleLeft);
            text.resizeTextForBestFit = false;
            text.horizontalOverflow = HorizontalWrapMode.Overflow;
            var hintRect = Rect("Placeholder", rect);
            Stretch(hintRect, 14, 3);
            var placeholder = Text(hintRect, hint, 21, TextAnchor.MiddleLeft);
            placeholder.color = new Color(.72f, .74f, .72f);
            field.textComponent = text;
            field.placeholder = placeholder;
            field.contentType = password ? InputField.ContentType.Password : InputField.ContentType.Standard;
            field.lineType = InputField.LineType.SingleLine;
            field.characterLimit = limit;
            field.text = value;
            return field;
        }
    }

    // A landscape frame in Canvas space that also fits phones with a cutout or home indicator.
    internal sealed class CaseMenuSurface
    {
        readonly CaseMenuSkin skin;
        readonly Canvas canvas;
        readonly RectTransform safe;
        readonly RectTransform page;
        public GameObject Root { get { return canvas.gameObject; } }
        Rect previous;
        int width, height;

        public CaseMenuSurface(CaseMenuSkin skin, Transform owner)
        {
            this.skin = skin;
            var root = CaseMenuSkin.Rect("CASE · Multiplayer", owner);
            canvas = root.gameObject.AddComponent<Canvas>();
            canvas.renderMode = RenderMode.ScreenSpaceOverlay;
            canvas.sortingOrder = 31000;
            root.gameObject.AddComponent<GraphicRaycaster>();
            var shade = root.gameObject.AddComponent<Image>();
            shade.color = new Color(.014f, .014f, .014f, .95f);
            safe = CaseMenuSkin.Rect("Safe area", root);
            for (int x = 0; x <= 1; x++)
            for (int y = 0; y <= 1; y++)
            {
                FrameEdge(x, y, 84, 1.5f);
                FrameEdge(x, y, 1.5f, 48);
            }
            page = CaseMenuSkin.Rect("Page", safe);
            page.sizeDelta = new Vector2(840, 400);
            Resize();
        }

        void FrameEdge(int x, int y, float w, float h)
        {
            var edge = CaseMenuSkin.Rect("Frame", safe);
            edge.anchorMin = edge.anchorMax = edge.pivot = new Vector2(x, y);
            edge.anchoredPosition = new Vector2(x == 0 ? 9 : -9, y == 0 ? 9 : -9);
            edge.sizeDelta = new Vector2(w, h);
            var image = edge.gameObject.AddComponent<Image>();
            image.color = new Color(.23f, .23f, .23f);
            image.raycastTarget = false;
        }

        public void Resize()
        {
            var area = Screen.safeArea;
            if (Screen.width <= 0 || Screen.height <= 0) return;
            if (area.width < 1 || area.height < 1) area = new Rect(0, 0, Screen.width, Screen.height);
            if (area == previous && width == Screen.width && height == Screen.height) return;
            previous = area; width = Screen.width; height = Screen.height;
            canvas.scaleFactor = Mathf.Min(area.width / 860f, area.height / 420f);
            safe.anchorMin = new Vector2(area.xMin / width, area.yMin / height);
            safe.anchorMax = new Vector2(area.xMax / width, area.yMax / height);
            safe.offsetMin = safe.offsetMax = Vector2.zero;
        }

        public void Clear()
        {
            for (int i = page.childCount - 1; i >= 0; --i)
            {
                var item = page.GetChild(i).gameObject;
                item.SetActive(false);
                UnityEngine.Object.Destroy(item);
            }
        }

        RectTransform At(string name, float x, float y, float w, float h)
        {
            var rect = CaseMenuSkin.Rect(name, page);
            rect.anchoredPosition = new Vector2(x, -y);
            rect.sizeDelta = new Vector2(w, h);
            return rect;
        }

        public Text Label(string title, float x, float y, float w, float h, int size)
        {
            return skin.Text(At("Label", x, y, w, h), title, size);
        }

        public Button Button(string title, float x, float y, float w, Action action, bool accent = false)
        {
            return skin.Button(At(title, x, y, w, 43), title, action, accent);
        }

        public InputField Field(string title, string value, string hint, int limit, float y, bool password = false)
        {
            return skin.Field(At(title, 0, y, 450, 44), value, hint, limit, password);
        }

        public void Select(Selectable item)
        {
            if (item && item.IsInteractable() && EventSystem.current)
                EventSystem.current.SetSelectedGameObject(item.gameObject);
        }
    }
}
