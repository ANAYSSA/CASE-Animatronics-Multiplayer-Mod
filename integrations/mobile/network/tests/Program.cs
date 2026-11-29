using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text.Json;
using CaseCoop.Net;
using CaseCoop.World;

sealed class NativeSession : IDisposable {
    [DllImport("casecoop_net", CallingConvention=CallingConvention.Cdecl)] static extern ulong case_net_new();
    [DllImport("casecoop_net", CallingConvention=CallingConvention.Cdecl)] static extern IntPtr case_net_call(ulong id,[MarshalAs(UnmanagedType.LPUTF8Str)] string json);
    [DllImport("casecoop_net", CallingConvention=CallingConvention.Cdecl)] static extern IntPtr case_net_next(ulong id);
    [DllImport("casecoop_net", CallingConvention=CallingConvention.Cdecl)] static extern void case_net_free(IntPtr result);
    [DllImport("casecoop_net", CallingConvention=CallingConvention.Cdecl)] static extern void case_net_close(ulong id);

    readonly ulong id = case_net_new();
    static JsonElement Read(IntPtr ptr) {
        try {return JsonDocument.Parse(Marshal.PtrToStringUTF8(ptr)).RootElement.Clone();}
        finally {case_net_free(ptr);}
    }
    public JsonElement Call(object message) {
        var result=Read(case_net_call(id,JsonSerializer.Serialize(message)));
        if(!result.GetProperty("ok").GetBoolean())throw new Exception(result.GetProperty("error").GetString());
        return result.GetProperty("state");
    }
    public JsonElement State => Call(new{op="state",brief=true});
    public JsonElement? Next() {var ptr=case_net_next(id);return ptr==IntPtr.Zero?null:Read(ptr);}
    public void Dispose()=>case_net_close(id);
}
class Program {
    static void Check(bool condition,string message){if(!condition)throw new Exception(message);}
    static void Wait(LanSession managed,Func<bool> ready,string what){
        var time=Stopwatch.StartNew();
        while(time.Elapsed.TotalSeconds<15){
            managed.Pump(); if(ready())return; Thread.Sleep(4);
        }
        throw new Exception("Timed out: "+what+" (managed "+managed.Status+")");
    }
    static string Event(NativeSession s,string kind,string id=null){
        for(JsonElement? e=s.Next();e.HasValue;e=s.Next()){
            var v=e.Value;if(v.GetProperty("kind").GetString()!=kind)continue;
            if(id!=null)Check(v.GetProperty("player").GetString()==id,"command bound to authenticated player");
            return v.GetProperty("data").GetString();
        }return null;
    }
    static void Main(string[] args) {
        if(args.Length!=1)throw new ArgumentException("Pass the absolute path to the host native library");
        NativeLibrary.SetDllImportResolver(typeof(Program).Assembly,(name,_,_)=>name=="casecoop_net"?NativeLibrary.Load(args[0]):IntPtr.Zero);
        using var managed=new LanSession();
        using var native=new NativeSession();
        managed.Host("Ведущий","Защищённая","дверь",0);
        native.Call(new{op="discover"});
        Wait(managed,()=>native.State.GetProperty("rooms").EnumerateArray().Any(r=>r.GetProperty("port").GetInt32()==managed.Port),"native discovery finds managed host");
        native.Call(new{op="join",address="127.0.0.1",name="Guest",password="wrong",port=managed.Port});
        Wait(managed,()=>!native.State.GetProperty("connecting").GetBoolean(),"password rejected");
        Check(!native.State.GetProperty("connected").GetBoolean() && managed.OnlineCount==1,"protected room membership");
        native.Call(new{op="join",address="127.0.0.1",name="Детектив",password="дверь",port=managed.Port});
        Wait(managed,()=>native.State.GetProperty("players").GetArrayLength()==2,"native client joins managed host");
        var nativeId=native.State.GetProperty("localId").GetString();
        managed.StartGame();Wait(managed,()=>native.State.GetProperty("started").GetBoolean(),"native sees managed start");
        var lives=new CoopLives();lives.Register(nativeId);lives.Kill(nativeId);
        string who=null;
        managed.CommandReceived+=(id,cmd)=>{if(cmd=="respawn"&&lives.Respawn(id))who=id;};
        native.Call(new{op="command",data="respawn"});Wait(managed,()=>who==nativeId,"actual coop respawn on managed host");
        var snapshot="{\"generation\":1,\"alive\":true,\"fixture\":\""+new string('я',300000)+"\"}";
        managed.PublishWorld(snapshot);Wait(managed,()=>Event(native,"world")==snapshot,"native receives managed 600 KB snapshot");
        native.Call(new{op="reconnect"});Wait(managed,()=>Event(native,"world")==snapshot,"managed snapshot replay to native after reconnect");
        Check(native.State.GetProperty("localId").GetString()==nativeId&&managed.Players.Length==2,"native retains identity");
        managed.Leave();Wait(managed,()=>!native.State.GetProperty("connected").GetBoolean(),"native sees host departure");

        int port=native.Call(new{op="host",name="Native",room="Night",password="ключ",port=0}).GetProperty("port").GetInt32();
        managed.Discover();Wait(managed,()=>managed.Rooms.Any(r=>r.Port==port&&r.Locked),"managed discovery finds native host");
        managed.Join("127.0.0.1","Друг","ключ",port);Wait(managed,()=>managed.Connected&&managed.OnlineCount==2,"managed client joins native host");
        native.Call(new{op="start"});Wait(managed,()=>managed.Started,"native replicates start");
        var managedId=managed.LocalId;managed.SendCommand("открыть дверь");
        Wait(managed,()=>Event(native,"command",managedId)=="открыть дверь","native receives player-bound command");
        native.Call(new{op="world",data=snapshot});Wait(managed,()=>managed.LatestWorld==snapshot,"managed receives large native snapshot");
        int replays=0;managed.WorldReceived+=value=>{if(value==snapshot)replays++;};
        managed.Reconnect();Wait(managed,()=>replays==1&&managed.Started,"native host replays to reconnecting managed client");
        Check(managed.LocalId==managedId&&native.State.GetProperty("players").GetArrayLength()==2,"managed retains identity");
        using var late=new NativeSession();
        late.Call(new{op="join",address="127.0.0.1",name="Late",password="ключ",port});
        Wait(managed,()=>Event(late,"world")==snapshot&&managed.OnlineCount==3,"mixed native/managed lobby and late join");
        native.Call(new{op="leave"});Wait(managed,()=>!managed.Connected&&!late.State.GetProperty("connected").GetBoolean(),"native host teardown");
        Console.WriteLine("PASS: native C ABI <-> shipping C# in both host directions, actual UDP/TCP, credentials, identity/reconnect, authenticated input, cooperative respawn, 600 KB state, mixed late join and teardown.");
    }
}
