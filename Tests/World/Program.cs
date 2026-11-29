using System;
using CaseCoop.World;
using CaseCoop.Game;
using UnityEngine;

var host = new CoopLives();
void Check(bool ok) { if (!ok) throw new Exception("Life state regression"); }
host.Register("detective");
host.Register("partner");
Check(!host.Respawn("unknown") && !host.CanPlay("unknown"));
for (int death = 0; death < 100; death++)
{
    Check(host.Kill("detective") && !host.Kill("detective"));
    host.Register("detective"); // Reconnecting must not grant a free teleport.
    Check(!host.CanPlay("detective") && host.CanPlay("partner"));
    Check(host.Respawn("detective") && !host.Respawn("detective"));
}
Console.WriteLine("PASS: independent lives, reconnect and 100 consecutive respawns");

var models = new[] { "Patrol", "Security", "Officer", "Investigator" };
PlayerPrefs.SetInt("CaseCoop.Appearance", 2);
if (CaseAvatarRoster.Selected != 2 || CaseAvatarRoster.Names.Length != models.Length)
    throw new Exception("Saved character selection was lost");
for (int i = 0; i < models.Length; i++)
{
    CaseAvatarRoster.Select(i);
    string expected = "CaseCoop/Cast/" + models[i] + "/" + models[i];
    if (CaseAvatarRoster.ResourcePath(CaseAvatarRoster.Selected) != expected ||
        PlayerPrefs.GetInt("CaseCoop.Appearance", -1) != i)
        throw new Exception("Wrong character selected for " + models[i]);
}
if (PlayerPrefs.SaveCount != 4 || CaseAvatarRoster.Normalize(-1) != 0 ||
    CaseAvatarRoster.Normalize(int.MaxValue) != 0)
    throw new Exception("Invalid appearance handling or unsaved selection");
Console.WriteLine("PASS: four avatar resource paths, saved selection and invalid network index fallback");
