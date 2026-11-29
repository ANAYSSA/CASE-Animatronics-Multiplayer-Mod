using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using UnityEngine;
using UnityEngine.SceneManagement;

namespace CaseCoop.Game
{
    [Serializable]
    internal sealed class CaseAudioCue
    {
        public long seq;
        public string clip, listener, emitter;
        public Vector3 position;
        public float volume;
        public bool loop;
        public int offset;
    }

    internal sealed class CaseAudioRelay : IDisposable
    {
        sealed class Emitter
        {
            public AudioSource Source;
            public AudioClip Last;
            public int Sample;
            public bool WasMuted;
        }
        readonly bool host;
        readonly Dictionary<string,Emitter> emitters = new Dictionary<string,Emitter>();
        readonly Dictionary<string,AudioClip> clips = new Dictionary<string,AudioClip>();
        readonly Dictionary<string,AudioSource> loops = new Dictionary<string,AudioSource>();
        readonly Queue<KeyValuePair<float, CaseAudioCue>> recent = new Queue<KeyValuePair<float,CaseAudioCue>>();
        readonly GameObject sceneRoot;
        string localId;
        bool first = true;
        long sequence, lastPlayed;
        public void SetLocalId(string value) => localId = value;

        internal CaseAudioRelay(Scene scene, Component player, bool host)
        {
            this.host = host;
            sceneRoot = new GameObject("CASE cooperative audio");
            SceneManager.MoveGameObjectToScene(sceneRoot, scene);
            foreach (var clip in Resources.FindObjectsOfTypeAll<AudioClip>()) {
                var key = ClipKey(clip);
                if (clips.ContainsKey(key)) clips[key] = null; else clips.Add(key,clip);
            }
            foreach (var root in scene.GetRootGameObjects())
            foreach (var script in root.GetComponentsInChildren<MonoBehaviour>(true)) {
                if (!script) continue;
                var name=script.GetType().Name;
                if (name!="Animatronic" && name!="Cat" && name!="Owl") continue;
                var sources=script.GetComponentsInChildren<AudioSource>(true);
                foreach (var source in sources) {
                    var onObject=Array.IndexOf(source.GetComponents<AudioSource>(), source);
                    var key=SceneObjectKey.Of(source)+"#"+onObject;
                    if (!emitters.ContainsKey(key)) {
                        emitters.Add(key,new Emitter{Source=source, WasMuted=source.mute});
                    }
                }
            }
        }

        static string ClipKey(AudioClip c) => c.name+"|"+c.samples+"|"+c.frequency+"|"+c.channels;

        internal void Scare(Component enemy, string targetId)
        {
            if (!host || !enemy || string.IsNullOrEmpty(targetId)) return;
            var choices = CaseMember.Read(enemy,"Screamers") as IList;
            if (choices==null || choices.Count==0) return;
            // Choose only from clip references already bound to this enemy.
            AudioClip sound=null;
            foreach (var choice in choices) {
                if (choice==null) continue;
                var field=choice.GetType().GetField("Sound",BindingFlags.Instance|BindingFlags.Public|BindingFlags.NonPublic);
                if (field?.GetValue(choice) is AudioClip c && c) {sound=c; break;}
            }
            if (!sound) return;
            var cue=Record(sound,enemy.transform.position,1f,targetId);
            if (targetId==localId) OneShot(cue);
        }
        CaseAudioCue Record(AudioClip clip, Vector3 pos, float volume, string target)
        {
            var cue=new CaseAudioCue{seq=++sequence,clip=ClipKey(clip),position=pos,volume=volume,listener=target};
            recent.Enqueue(new KeyValuePair<float,CaseAudioCue>(Time.unscaledTime,cue));
            while(recent.Count>64) recent.Dequeue();
            return cue;
        }
        internal CaseAudioCue[] Capture()
        {
            var result=new List<CaseAudioCue>();
            foreach(var pair in emitters) {
                var e=pair.Value;
                var s=e.Source;
                var c=(s && s.isPlaying && !s.mute)?s.clip:null;
                if (c) {
                    int pos=s.timeSamples;
                    if (s.loop) result.Add(new CaseAudioCue{loop=true,emitter=pair.Key,position=s.transform.position,
                        volume=s.volume,clip=ClipKey(c),offset=pos});
                    else if (e.Last!=c || pos<e.Sample) Record(c,s.transform.position,s.volume,null);
                    e.Sample=pos;
                }
                e.Last=c;
            }
            while(recent.Count>0 && recent.Peek().Key < Time.unscaledTime-1.5f) recent.Dequeue();
            foreach(var row in recent) result.Add(row.Value);
            return result.ToArray();
        }
        void OneShot(CaseAudioCue c)
        {
            if (c.clip==null || !clips.TryGetValue(c.clip,out var clip) || !clip) return;
            var pos=c.listener!=null && c.listener.Length>0 && Camera.main ? Camera.main.transform.position : c.position;
            AudioSource.PlayClipAtPoint(clip,pos,Mathf.Clamp01(c.volume));
        }
        internal void Apply(CaseAudioCue[] cues)
        {
            if(host || cues==null) return;
            var keep=new HashSet<string>();
            foreach(var c in cues) {
                if(c==null || c.clip==null) continue;
                if(!c.loop) {
                    if(c.seq<=lastPlayed) continue;
                    lastPlayed=c.seq;
                    if(!first && (string.IsNullOrEmpty(c.listener)||c.listener==localId)) OneShot(c);
                    continue;
                }
                if(c.emitter==null || !emitters.ContainsKey(c.emitter) ||
                   !clips.TryGetValue(c.clip,out var clip) || !clip) continue;
                keep.Add(c.emitter);
                var original = emitters[c.emitter];
                if (original.Source && original.Source.loop && original.Source.clip == clip) original.Source.mute=true;
                if(!loops.TryGetValue(c.emitter,out var playback)) {
                    var node=new GameObject("Shared enemy sound"); node.transform.SetParent(sceneRoot.transform,false);
                    playback=node.AddComponent<AudioSource>(); playback.loop=true; playback.spatialBlend=1;
                    loops[c.emitter]=playback;
                }
                playback.transform.position=c.position; playback.volume=Mathf.Clamp01(c.volume);
                if(playback.clip!=clip || !playback.isPlaying) {
                    playback.clip=clip; playback.timeSamples=Mathf.Clamp(c.offset,0,Mathf.Max(0,clip.samples-1)); playback.Play();
                }
            }
            foreach(var row in loops) if(!keep.Contains(row.Key)) {
                if (row.Value.isPlaying) row.Value.Stop();
                var original = emitters[row.Key];
                if (original.Source) original.Source.mute=original.WasMuted;
            }
            first=false;
        }
        public void Dispose()
        {
            if (!host) foreach (var e in emitters.Values) if (e.Source) e.Source.mute=e.WasMuted;
            if(sceneRoot) UnityEngine.Object.Destroy(sceneRoot);
        }
    }
}
