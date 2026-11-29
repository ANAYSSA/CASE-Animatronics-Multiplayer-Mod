#if UNITY_IOS
using System.IO;
using UnityEditor;
using UnityEditor.Callbacks;
using UnityEditor.iOS.Xcode;

namespace CaseCoop.Editor
{
    public static class LocalNetworkBuild
    {
        [PostProcessBuild(200)]
        public static void Configure(BuildTarget target, string output)
        {
            if (target != BuildTarget.iOS) return;
            var path = Path.Combine(output, "Info.plist");
            var plist = new PlistDocument();
            plist.ReadFromFile(path);
            if (!plist.root.values.ContainsKey("NSLocalNetworkUsageDescription"))
                plist.root.SetString("NSLocalNetworkUsageDescription", "Find your friends and play CASE together over local Wi-Fi.");
            var services = plist.root.values.TryGetValue("NSBonjourServices", out var existing)
                ? existing.AsArray() : plist.root.CreateArray("NSBonjourServices");
            if (!services.values.Exists(item => item.AsString() == "_casecoop._tcp"))
                services.AddString("_casecoop._tcp");
            plist.WriteToFile(path);
        }
    }
}
#endif
