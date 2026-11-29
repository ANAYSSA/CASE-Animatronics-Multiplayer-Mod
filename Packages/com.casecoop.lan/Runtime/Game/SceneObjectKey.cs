using System.Collections.Generic;
using UnityEngine;

namespace CaseCoop.Game
{
    internal static class SceneObjectKey
    {
        internal static string Of(Component item)
        {
            var segments = new Stack<string>();
            var node = item.transform;
            while (node.parent != null)
            {
                segments.Push(node.name + "[" + node.GetSiblingIndex() + "]");
                node = node.parent;
            }

            // Android 104 has extra seasonal roots. Only roots with the same name
            // need a tie-breaker; unrelated roots may be added or reordered.
            int occurrence = 0;
            int rootIndex = node.GetSiblingIndex();
            foreach (var root in node.gameObject.scene.GetRootGameObjects())
                if (root.name == node.name && root.transform.GetSiblingIndex() < rootIndex) occurrence++;
            segments.Push(node.name + "[" + occurrence + "]");
            return string.Join("/", segments.ToArray());
        }
    }
}
