using System.Collections.Generic;

// Stand-in for the device preference store while running the runtime roster outside Unity.
namespace UnityEngine
{
    internal static class PlayerPrefs
    {
        static readonly Dictionary<string, int> values = new Dictionary<string, int>();
        internal static int SaveCount { get; private set; }
        public static int GetInt(string key, int fallback) =>
            values.TryGetValue(key, out int stored) ? stored : fallback;
        public static void SetInt(string key, int value) { values[key] = value; }
        public static void Save() { SaveCount++; }
    }
}
