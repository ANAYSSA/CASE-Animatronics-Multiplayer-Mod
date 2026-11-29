using System;
using System.Collections.Generic;
using CaseCoop.Game;
using UnityEngine;
using UnityEngine.SceneManagement;

class PlayerHandler : MonoBehaviour
{
    public PlayerKeyHangler PlayerKeyHander;
    public bool HasBattery { get; set; }
    public bool HasLockpicks { get; set; }
}
class PlayerKeyHangler : MonoBehaviour
{
    public class Key { public string KeyID; }
    public List<Key> PlayerKeyTypes = new List<Key> { new Key { KeyID="blue" }, new Key { KeyID="red" } };
    public readonly HashSet<string> held = new HashSet<string>();
    public int adds, removals;
    public bool HaveKey(string key) => held.Contains(key);
    public void AddKey(string key) { held.Add(key); adds++; }
    public void DeleteKey(string key) { held.Remove(key); removals++; }
}
class Interactible_Pickup : MonoBehaviour
{
    public bool allowed;
    public float InteractDistance=2;
    public bool CanInteract() => allowed;
}
class PickupKeyCard : MonoBehaviour
{
    public string CardID="blue";
    public int PickupType=1, calls;
    public void Pickup(PlayerHandler player,bool sound) { calls++; player.PlayerKeyHander.AddKey(CardID); }
}
class Fixture
{
    public readonly CasePickups bridge;
    public readonly PlayerHandler player;
    public readonly Interactible_Pickup interaction;
    public readonly PickupKeyCard card;
    public Fixture()
    {
        var actor=new GameObject {name="player"}; var item=new GameObject {name="card"};
        player=actor.Attach<PlayerHandler>(); player.PlayerKeyHander=actor.Attach<PlayerKeyHangler>();
        card=item.Attach<PickupKeyCard>(); interaction=item.Attach<Interactible_Pickup>();
        var scene = new Scene {roots=new[] {actor,item}};
        actor.scene = item.scene = scene;
        item.transform.siblingIndex = 1;
        bridge=new CasePickups(scene,player);
    }
}
class Program
{
    static void Check(bool ok,string what) { if (!ok) throw new Exception(what); }
    static string SceneKey(string first, string second)
    {
        var roots = new[] {new GameObject {name=first}, new GameObject {name=second}};
        var scene = new Scene {roots=roots};
        for (int i=0; i<roots.Length; i++)
        {
            roots[i].scene = scene;
            roots[i].transform.siblingIndex = i;
        }
        var door = new GameObject {name="Door", scene=scene};
        door.transform.parent = (second == "Station" ? roots[1] : roots[0]).transform;
        door.transform.siblingIndex = 7;
        return SceneObjectKey.Of(door.Attach<Interactible_Pickup>());
    }

    static void Main()
    {
        // Two station layouts can insert different roots before a shared item.
        Check(SceneKey("Seasonal", "Station") == SceneKey("Station", "Seasonal"), "unrelated scene roots changed the network key");
        Check(SceneKey("Station", "Station") == "Station[1]/Door[7]", "same-named root collision");
        var host=new Fixture(); var guest=new Fixture();
        var key=host.bridge.KeyFor(host.card);
        host.bridge.HandleIntent(key,new Vector3());
        host.interaction.allowed=true;
        host.bridge.HandleIntent(key,new Vector3(10,0,0));
        Physics.hits=new[] {new RaycastHit {transform=new Transform()}};
        host.bridge.HandleIntent(key,new Vector3());
        Check(host.card.calls==0,"blocked, distant and occluded interactions must be rejected");
        Physics.hits=Array.Empty<RaycastHit>();
        host.bridge.HandleIntent(key,new Vector3());
        host.bridge.HandleIntent(key,new Vector3());
        Check(host.card.calls==1,"two same-frame requests called stock pickup twice");
        host.player.HasBattery=true;
        var state=host.bridge.Capture();
        guest.bridge.Apply(state); guest.bridge.Apply(state);
        Check(!guest.card.gameObject.activeSelf && guest.card.calls==0 && guest.player.HasBattery,"guest should apply world/equipment without replaying stock Pickup");
        Check(guest.player.PlayerKeyHander.HaveKey("blue") && guest.player.PlayerKeyHander.adds==1,"team key must be applied once");
        var late=new Fixture(); late.bridge.Apply(state);
        Check(!late.card.gameObject.activeSelf && late.player.PlayerKeyHander.HaveKey("blue"),"late join");
        host.player.PlayerKeyHander.DeleteKey("blue");
        guest.bridge.Apply(host.bridge.Capture()); guest.bridge.Apply(host.bridge.Capture());
        Check(!guest.player.PlayerKeyHander.HaveKey("blue") && guest.player.PlayerKeyHander.removals==1,"team key spending must reconcile once");
        Console.WriteLine("PASS: shipping pickup bridge with scene stand-ins: validation, same-frame deduplication, key grant/spend, equipment, late join and idempotent snapshots.");
    }
}
