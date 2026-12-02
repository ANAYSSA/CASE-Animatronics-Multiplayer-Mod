package com.unity3d.player;

import android.content.res.AssetManager;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.text.InputType;
import android.view.Choreographer;
import android.view.Gravity;
import android.view.View;
import android.widget.*;
import org.json.*;
import org.casecoop.discovery.RoomBrowser;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.concurrent.atomic.AtomicLong;

/** Launcher of the private co-op build. Unity still runs the original player and scenes. */
public final class CaseCoopLanActivity extends UnityPlayerActivity {
    private static final String[] CAST = {"Оперативник", "Сотрудница охраны", "Инспектор", "Следователь"};
    private static final int GREEN = 0xff9bb27a, PAPER = 0xffefeddf, MUTED = 0xffa4aca0, INK = 0xff171b19;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final AtomicLong scheduled = new AtomicLong();
    private volatile boolean active, lobbyVisible, roomActive;
    private volatile byte[] assetPath;
    private float density;
    private Typeface gameFont;
    private Bitmap secondaryArt, actionArt;
    private long nextState, queuedAt;
    private long firstPlayerFrame;
    private boolean nativeLoaded, nativeLoadFailed;
    private FrameLayout lobbyLayer;
    private LinearLayout panel, rooms;
    private EditText nick, room, password, address;
    private Spinner cast;
    private TextView status, summary;
    private Button start, connectionAction;
    private FrameLayout recovery;
    private LinearLayout introActions;
    private boolean joinedPanel, lastStarted, pendingAction;
    private String lastRooms = "", lastStatus = "";
    private volatile boolean stationPanel;
    private boolean diagnosticPanel;
    private TextView roomInfo, journal, diagnostics;
    private LinearLayout memberRows;
    private Button checkpoint;
    private String memberKey="";
    private final java.util.Map<String,TextView> memberLabels=new java.util.HashMap<>();
    private final Bitmap[] portraits=new Bitmap[4];
    private JSONObject latest = new JSONObject();
    private RoomBrowser discovery;
    private String publishedRoom = "";

    private native int gameTick(byte[] directory);
    private native byte[] roomRequest(byte[] request);
    private native void chooseAppearance(int index);
    private native void requestRespawn();
    private native void retryLaunch();
    private native boolean stationAttached();
    private native boolean canSkipIntro();
    private native void requestSkipIntro();
    private native void pauseRecover();
    private native boolean hasCheckpoint();

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        discovery = new RoomBrowser(this);
        density = getResources().getDisplayMetrics().density;
        try (InputStream gray=getAssets().open("case-menu/menu.png"); InputStream green=getAssets().open("case-menu/action.png")) {
            gameFont=Typeface.createFromAsset(getAssets(),"case-menu/menu.ttf");
            secondaryArt=BitmapFactory.decodeStream(gray);actionArt=BitmapFactory.decodeStream(green);
        } catch (RuntimeException | IOException e) { android.util.Log.w("CASE-Coop","Menu artwork unavailable",e); }
        new Thread(() -> {
            try {
                File dir = installAssets();
                assetPath = dir.getAbsolutePath().getBytes(StandardCharsets.UTF_8);
            } catch (Exception | LinkageError failure) {
                android.util.Log.e("CASE-Coop","Cannot initialize cooperative player",failure);
                runOnUiThread(() -> Toast.makeText(this,"Не удалось загрузить кооператив: " + failure.getMessage(),Toast.LENGTH_LONG).show());
            }
        },"CASE-local-assets").start();
    }

    private File installAssets() throws Exception {
        File dir = new File(getFilesDir(),"casecoop");
        if (!dir.isDirectory() && !dir.mkdirs()) throw new IOException("game asset directory");
        AssetManager assets = getAssets();
        byte[] manifest;
        try (InputStream in = assets.open("casecoop-index.json")) { manifest = readAll(in); }
        JSONObject index = new JSONObject(new String(manifest,StandardCharsets.UTF_8));
        JSONArray entries = index.getJSONArray("files");
        File marker = new File(dir,".revision");
        String rev = index.getString("revision");
        boolean same = false;
        if (marker.isFile()) try (FileInputStream input = new FileInputStream(marker)) {
            same = rev.equals(new String(readAll(input),StandardCharsets.US_ASCII));
        }
        for (int i = 0; i < entries.length(); i++) {
            JSONObject e = entries.getJSONObject(i);
            String name = e.getString("path");
            File out = new File(dir,name);
            if (!out.getCanonicalPath().startsWith(dir.getCanonicalPath()+File.separator)) throw new IOException("asset path");
            if (same && out.isFile() && out.length() == e.getLong("size")) continue;
            if (!out.getParentFile().isDirectory() && !out.getParentFile().mkdirs()) throw new IOException("asset folder");
            File temp = File.createTempFile(".incoming","tmp",out.getParentFile());
            try {
                MessageDigest hash = MessageDigest.getInstance("SHA-256");
                try (InputStream in = assets.open("casecoop/"+name); OutputStream stream = new BufferedOutputStream(new FileOutputStream(temp))) {
                    byte[] b=new byte[65536]; int n;
                    while ((n=in.read(b))!=-1) { stream.write(b,0,n); hash.update(b,0,n); }
                }
                StringBuilder hex=new StringBuilder();
                for(byte b:hash.digest()) hex.append(String.format(java.util.Locale.ROOT,"%02x", b&255));
                if (!hex.toString().equals(e.getString("sha256")) || !temp.renameTo(out)) throw new IOException(name);
            } finally { temp.delete(); }
        }
        try (FileOutputStream out=new FileOutputStream(marker)) {out.write(rev.getBytes(StandardCharsets.US_ASCII));}
        return dir;
    }
    private static byte[] readAll(InputStream in) throws IOException {
        ByteArrayOutputStream out=new ByteArrayOutputStream(); byte[] b=new byte[8192]; int n;
        while ((n=in.read(b))!=-1) out.write(b,0,n);
        return out.toByteArray();
    }

    @Override protected void onResume() { super.onResume(); active=true; Choreographer.getInstance().removeFrameCallback(clock); Choreographer.getInstance().postFrameCallback(clock); }
    @Override protected void onPause() { active=false; Choreographer.getInstance().removeFrameCallback(clock); scheduled.set(0); super.onPause(); }
    @Override protected void onDestroy() { active=false; Choreographer.getInstance().removeFrameCallback(clock); ui.removeCallbacksAndMessages(null); hideLobby(); discovery.close(); super.onDestroy(); }

    private final Choreographer.FrameCallback clock = new Choreographer.FrameCallback() {
        public void doFrame(long frameTimeNanos) {
            if (!active) return;
            long now=SystemClock.uptimeMillis();
            if(assetPath!=null && mUnityPlayer!=null && (scheduled.get()==0 || now-queuedAt>1200)) {
                long token=now+1; scheduled.set(token); queuedAt=now;
                mUnityPlayer.queueGLThreadEvent(() -> {
                    if (!active || !scheduled.compareAndSet(token,0)) return;
                    if (firstPlayerFrame==0) { firstPlayerFrame=SystemClock.uptimeMillis(); return; }
                    // Startup and the first rendered frames belong to Unity before loading the native transport.
                    if (nativeLoadFailed || SystemClock.uptimeMillis()-firstPlayerFrame<2000) return;
                    if (!nativeLoaded) {
                        try { System.loadLibrary("casecoop_android"); nativeLoaded=true; }
                        catch (LinkageError error) { nativeLoadFailed=true; android.util.Log.e("CASE-Coop","Native transport unavailable",error); return; }
                    }
                    int life=gameTick(assetPath);
                    if(life!=0 && (lobbyVisible || roomActive) && SystemClock.uptimeMillis()>=nextState) {
                        nextState=SystemClock.uptimeMillis()+500;
                        for(String row;(row=discovery.read())!=null;) reportRoom(row);
                        JSONObject r=call(object("op","state","brief",true));
                        JSONObject state=r.optJSONObject("state");
                        boolean attached=stationAttached();
                        JSONObject details=stationPanel ? call(object("op","panel")) : null;
                        boolean available=stationPanel && hasCheckpoint();
                        if(state!=null) runOnUiThread(() -> {
                            updateState(state,life==2,attached);
                            if(stationPanel && details!=null) refreshPanel(details,available);
                        });
                    }
                });
            }
            Choreographer.getInstance().postFrameCallback(this);
        }
    };

    private static JSONObject object(Object... pairs) {
        JSONObject result=new JSONObject();
        try { for(int i=0;i<pairs.length;i+=2) result.put((String)pairs[i],pairs[i+1]); }
        catch(JSONException e){ throw new IllegalArgumentException(e); }
        return result;
    }
    private void reportRoom(String row) {
        String[] f=row.split("\\|",-1);
        if(f.length!=7 || !f[2].equals("1"))return;
        try {
            String room=new String(android.util.Base64.decode(f[6],android.util.Base64.NO_WRAP),StandardCharsets.UTF_8);
            call(object("op","reportRoom","address",f[0],"port",Integer.parseInt(f[1]),"room",room,
                    "players",Integer.parseInt(f[3]),"started",f[4].equals("1"),"locked",f[5].equals("1")));
        } catch(IllegalArgumentException ignored) {}
    }
    private void advertise(JSONObject state) {
        String descriptor="";
        int port=0;
        if(state.optBoolean("host") && state.optBoolean("connected")) {
            int online=0;
            JSONArray players=state.optJSONArray("players");
            if(players!=null)for(int i=0;i<players.length();i++) {
                JSONObject player=players.optJSONObject(i);
                if(player!=null && player.optBoolean("online"))online++;
            }
            String room=android.util.Base64.encodeToString(state.optString("room").getBytes(StandardCharsets.UTF_8),android.util.Base64.NO_WRAP);
            descriptor="1|"+online+"|"+(state.optBoolean("started")?"1":"0")+"|"+(state.optBoolean("locked")?"1":"0")+"|"+room;
            port=state.optInt("port",47772);
        }
        if(!descriptor.equals(publishedRoom)) {
            publishedRoom=descriptor;
            discovery.publish(port,descriptor);
        }
    }
    private JSONObject call(JSONObject request) {
        byte[] data=roomRequest(request.toString().getBytes(StandardCharsets.UTF_8));
        try { if(data!=null) return new JSONObject(new String(data,StandardCharsets.UTF_8)); }
        catch(JSONException e){ android.util.Log.e("CASE-Coop","Malformed local network reply",e); }
        return object("ok",false,"error","Сетевая служба ещё не готова.");
    }
    private void submit(JSONObject request, boolean appearance) {
        if (pendingAction) return;
        pendingAction=true;
        final int look=cast!=null ? cast.getSelectedItemPosition() : getPreferences(0).getInt("look",0);
        if(nick!=null) {
            getPreferences(0).edit().putString("nick",nick.getText().toString()).putInt("look",look).apply();
        }
        mUnityPlayer.queueGLThreadEvent(() -> {
            if(appearance) chooseAppearance(look);
            JSONObject r=call(request);
            boolean attached=stationAttached();
            runOnUiThread(() -> {
                pendingAction=false;
                if(!r.optBoolean("ok")) { setStatus(r.optString("error","Ошибка локальной сети")); return; }
                JSONObject state=r.optJSONObject("state");
                if(state!=null) updateState(state,false,attached);
            });
        });
    }

    /** Called on the Unity thread by the actual in-game menu action. */
    public void showLobbyFromGame() { final boolean inStation=stationAttached(); runOnUiThread(() -> {
        if (!active || isFinishing() || lobbyVisible) return;
        lobbyLayer=new FrameLayout(this); lobbyLayer.setBackgroundColor(0xcc070a08);
        lobbyLayer.setClickable(true); lobbyLayer.setFocusable(true);
        ScrollView scroll=new ScrollView(this); scroll.setFillViewport(true);
        panel=new LinearLayout(this);panel.setOrientation(LinearLayout.VERTICAL);panel.setPadding(dp(18),dp(10),dp(18),dp(12));
        panel.setBackgroundColor(INK);scroll.addView(panel);
        android.util.DisplayMetrics metrics=getResources().getDisplayMetrics();
        lobbyLayer.addView(scroll,new FrameLayout.LayoutParams(Math.min(dp(480),metrics.widthPixels-dp(24)),
            Math.min(dp(560),metrics.heightPixels-dp(16)),Gravity.CENTER));
        lobbyVisible=true; joinedPanel=false; stationPanel=inStation;
        if(inStation)drawSession();else drawEntry();
        addContentView(lobbyLayer,new FrameLayout.LayoutParams(-1,-1));
        if(!inStation)submit(object("op","discover"),false);
    }); }

    @Override public void onBackPressed() {
        if (lobbyVisible) hideLobby(); else super.onBackPressed();
    }
    private void hideLobby() {
        if(discovery!=null)discovery.stopScan();
        if (lobbyLayer!=null && lobbyLayer.getParent() instanceof android.view.ViewGroup)
            ((android.view.ViewGroup)lobbyLayer.getParent()).removeView(lobbyLayer);
        lobbyLayer=null; lobbyVisible=false; stationPanel=false; memberLabels.clear();cast=null;nick=null;
    }
    private void drawEntry() {
        discovery.scan();
        panel.removeAllViews(); joinedPanel=false; lastRooms=""; lastStatus="";
        section("Сетевая игра");
        nick=field("Имя игрока",getPreferences(0).getString("nick","Игрок"),false);
        cast=new Spinner(this); ArrayAdapter<String> options=new ArrayAdapter<String>(this,android.R.layout.simple_spinner_dropdown_item,CAST) {
            @Override public View getView(int pos,View old,android.view.ViewGroup parent) {
                TextView choice=(TextView)super.getView(pos,old,parent); choice.setText(CAST[pos]+"  ▾");choice.setTextColor(PAPER);
                if(gameFont!=null)choice.setTypeface(gameFont);return choice;
            }
            @Override public View getDropDownView(int pos,View old,android.view.ViewGroup parent) {
                TextView choice=(TextView)super.getDropDownView(pos,old,parent);choice.setTextColor(INK);choice.setBackgroundColor(PAPER);
                if(gameFont!=null)choice.setTypeface(gameFont);return choice;
            }
        };
        cast.setAdapter(options); cast.setContentDescription("Персонаж");cast.setBackgroundColor(0xff363c37); cast.setSelection(getPreferences(0).getInt("look",0));panel.addView(cast);
        room=field("Название комнаты","Участок",false);
        password=field("Пароль комнаты (если нужен)","",true);
        LinearLayout actions=row();
        addButton(actions,"Создать",() -> submit(object("op","host","name",value(nick),"room",value(room),"password",(password==null?"":password.getText().toString()),"port",47772),true));
        address=field("IP-адрес хоста","",false);
        addButton(panel,"Подключиться",() -> join(value(address),47772));
        rooms=new LinearLayout(this); rooms.setOrientation(LinearLayout.VERTICAL);panel.addView(rooms);
        status=label("",13,MUTED);panel.addView(status);
        addButton(panel,"Назад",this::hideLobby);
    }
    private void drawRoom() {
        discovery.stopScan();
        panel.removeAllViews();joinedPanel=true; nick=null;cast=null;rooms=null; lastStatus="";
        section("Комната");
        summary=label("",16,PAPER);panel.addView(summary);
        start=addButton(panel,"Начать расследование",() -> {
            if (!latest.optBoolean("started")) {
                submit(object("op","start"),false);
                return;
            }
            mUnityPlayer.queueGLThreadEvent(this::retryLaunch);
            hideLobby();
        });
        connectionAction=addButton(panel,"Выйти из комнаты",() -> submit(object("op","leave"),false));
        status=label("",13,MUTED);panel.addView(status);
    }
    private void join(String host,int port) {
        if (host.isEmpty()) {setStatus("Введите IP-адрес хоста или выберите комнату."); return;}
        int colon=host.lastIndexOf(':');
        if(colon>0 && host.indexOf(':')==colon) {
            try {port=Integer.parseInt(host.substring(colon+1)); if(port<1||port>65535)throw new NumberFormatException();}
            catch(NumberFormatException e){setStatus("Некорректный порт."); return;}
            host=host.substring(0,colon).trim();
        }
        submit(object("op","join","address",host,"port",port,"name",value(nick),"password",(password==null?"":password.getText().toString())),true);
    }
    private void updateState(JSONObject s,boolean dead,boolean attached) {
        if (!active || isFinishing()) return;
        latest=s;
        advertise(s);
        boolean connected=s.optBoolean("connected"),started=s.optBoolean("started");
        boolean justStarted=started && !lastStarted;
        boolean lost=lastStarted && !connected && !s.optString("localId").isEmpty();
        roomActive=connected || lost || s.optBoolean("connecting");
        if(started)lastStarted=true;
        if(!connected && !s.optBoolean("connecting") && s.optString("localId").isEmpty())lastStarted=false;
        if(stationPanel && (!connected || !started || dead))hideLobby();
        if(lobbyVisible && lobbyLayer!=null && !stationPanel) {
            if(justStarted) hideLobby();
            else if(connected) {
                if(!joinedPanel)drawRoom();
                StringBuilder names=new StringBuilder(s.optString("room")).append("\n");
                JSONArray members=s.optJSONArray("players");
                if(members!=null) for(int i=0;i<members.length();i++) {
                    JSONObject p=members.optJSONObject(i);if(p!=null)names.append("\n").append(p.optString("name")).append(p.optBoolean("online")?"":" · вне сети");
                }
                JSONArray ips=s.optJSONArray("addresses");
                if(s.optBoolean("host")){String ip=ips==null?"":ips.optString(0);if(ip.isEmpty())ip=localAddress();if(!ip.isEmpty())names.append("\n\nIP: ").append(ip).append(":").append(s.optInt("port",47772));}
                summary.setText(names.toString());
                start.setText(started?"Повторить вход в участок":"Начать расследование");
                start.setVisibility((started?!attached:s.optBoolean("host"))?View.VISIBLE:View.GONE);
                setStatus(s.optString("status"));
            } else {
                if(joinedPanel)drawEntry();
                JSONArray found=s.optJSONArray("rooms");String signature=found==null?"[]":found.toString();
                if(rooms!=null && !signature.equals(lastRooms)) {
                    rooms.removeAllViews();lastRooms=signature;
                    if(found!=null)for(int i=0;i<found.length();i++){
                        JSONObject r=found.optJSONObject(i);if(r==null)continue;
                        addButton(rooms,r.optString("name")+" · "+r.optInt("players")+(r.optBoolean("started")?" · в игре":""),() -> join(r.optString("address"),r.optInt("port",47772)));
                    }
                }
                if(!pendingAction && !s.optString("status").isEmpty()&&!s.optString("status").equals(lastStatus))setStatus(s.optString("status"));
            }
        }
        showIntroAction(connected && started && s.optBoolean("host") && !lobbyVisible && !dead && canSkipIntro());
        if (dead || lost) showRecovery(lost); else hideRecovery();
    }

    private void confirm(String question,Runnable action){
        final String roomId=latest.optString("roomId");
        new android.app.AlertDialog.Builder(this).setMessage(question).setNegativeButton("Отмена",null)
            .setPositiveButton("Подтвердить",(dialog,button) -> {
                if(stationPanel && roomId.equals(latest.optString("roomId")))action.run();
            }).show();
    }
    private void drawSession(){
        panel.removeAllViews();
        memberKey="";memberLabels.clear();
        section("Мультиплеер");
        roomInfo=label("Сведения о комнате…",15,PAPER);panel.addView(roomInfo);
        memberRows=new LinearLayout(this);memberRows.setOrientation(LinearLayout.VERTICAL);panel.addView(memberRows);
        addButton(panel,"Вернуться в игру",this::hideLobby);
        boolean host=latest.optBoolean("host");
        checkpoint=addButton(panel,host?"Загрузить общую контрольную точку":"Вернуться на безопасную точку",() -> {
            Runnable recover=() -> {mUnityPlayer.queueGLThreadEvent(this::pauseRecover);hideLobby();};
            if(host)confirm("Вернуть всех игроков к контрольной точке?",recover);else recover.run();
        });
        checkpoint.setEnabled(!host);
        addButton(panel,"Сетевая диагностика",() -> {
            diagnosticPanel=!diagnosticPanel;
            diagnostics.setVisibility(diagnosticPanel?View.VISIBLE:View.GONE);
        });
        diagnostics=label("",14,MUTED);diagnostics.setVisibility(diagnosticPanel?View.VISIBLE:View.GONE);panel.addView(diagnostics);
        section("Журнал комнаты");journal=label("",14,MUTED);panel.addView(journal);
        addButton(panel,"Выйти из комнаты",() -> confirm("Выйти из текущей комнаты?",() -> submit(object("op","leave"),false)));
    }
    private String number(JSONObject o,String key,String units){
        return o==null||o.isNull(key)?"—":Math.round(o.optDouble(key))+units;
    }
    private String percent(JSONObject sample,String key) {
        if(sample==null || sample.isNull(key))return "—";
        return String.format(java.util.Locale.ROOT,"%.2f%%",sample.optDouble(key));
    }
    private void refreshPanel(JSONObject response,boolean available){
        JSONObject v=response.optJSONObject("panel");
        if(v==null){roomInfo.setText("Ожидаем данные ведущего…");return;}
        boolean host=latest.optBoolean("host");
        JSONArray members=v.optJSONArray("players");
        int count=0;StringBuilder ids=new StringBuilder();
        if(members==null)return;
        for(int i=0;i<members.length();i++){
            JSONObject person=members.optJSONObject(i);if(person==null)continue;
            if(!"offline".equals(person.optString("status")))count++;
            ids.append(person.optString("id")).append(':').append(person.optInt("look",-1)).append(':').append(!"offline".equals(person.optString("status"))).append(',');
        }
        String address=v.optString("hostAddress");if(address.isEmpty() && host)address=localAddress();
        int sec=v.optInt("seconds");
        roomInfo.setText(latest.optString("room")+"  ·  Игроки: "+count+"  ·  "+(sec/60)+" мин "+(sec%60)+" с\n"
                +address+":"+v.optInt("port")+"  ·  Протокол "+v.optInt("protocol"));
        boolean rebuild=!ids.toString().equals(memberKey);
        if(rebuild){memberKey=ids.toString();memberRows.removeAllViews();memberLabels.clear();}
        for(int i=0;i<members.length();i++){
            JSONObject p=members.optJSONObject(i);if(p==null)continue;
            String id=p.optString("id"),name=p.optString("name"),status=p.optString("status");
            if(rebuild){
                LinearLayout row=new LinearLayout(this);row.setGravity(Gravity.CENTER_VERTICAL);memberRows.addView(row);
                int look=p.optInt("look",-1);
                if(look>=0&&look<4){
                    if(portraits[look]==null)try(InputStream im=getAssets().open("case-menu/portrait-"+look+".png")){portraits[look]=BitmapFactory.decodeStream(im);}catch(IOException ignored){}
                    ImageView avatar=new ImageView(this);avatar.setImageBitmap(portraits[look]);avatar.setContentDescription(CAST[look]);
                    row.addView(avatar,new LinearLayout.LayoutParams(dp(44),dp(44)));
                }
                TextView text=label("",14,PAPER);text.setPadding(dp(7),dp(4),0,dp(4));row.addView(text,new LinearLayout.LayoutParams(0,-2,1));memberLabels.put(id,text);
                if(host&&!p.optBoolean("host")&&!"offline".equals(status)){
                    Button kick=addButton(row,"Исключить",() -> confirm("Исключить "+name+" из комнаты?",() -> submit(object("op","kick","player",id),false)));
                    kick.setLayoutParams(new LinearLayout.LayoutParams(dp(100),dp(42)));
                }
            }
            String st="offline".equals(status)?"Вне сети":"dead".equals(status)?"Погиб":"respawning".equals(status)?"Возрождается":"joining".equals(status)?"Входит":"Жив";
            TextView text=memberLabels.get(id);
            String quality=p.isNull("pingMs")?"":p.optDouble("pingMs")<100?" · хорошая связь":p.optDouble("pingMs")<220?" · средняя связь":" · высокая задержка";
            if(text!=null)text.setText(name+(p.optBoolean("host")?" · ведущий":"")+(id.equals(latest.optString("localId"))?" · вы":"")+"\n"+st+" · смертей "+p.optInt("deaths")+" · "+number(p,"pingMs"," мс")+quality+(p.isNull("udpProbeLossPercent")?"":" · потери проб UDP "+percent(p,"udpProbeLossPercent"))+(p.isNull("tcpRetryPercent")?"":" · повторы TCP "+percent(p,"tcpRetryPercent")));
        }
        checkpoint.setEnabled(!host||available);
        JSONObject m=response.optJSONObject("metrics");
        String ping=m!=null&&m.optInt("rttSamples")>0?number(m,"rttMs"," мс"):"—";
        String jitter=m!=null&&m.optInt("rttSamples")>0?number(m,"rttJitterMs"," мс"):"—";
        diagnostics.setText("FPS "+number(response,"fps","")+" · Тики "+number(response,"tickHz"," Гц")+"\nPing "+ping+" · Jitter "+jitter+"\nПотери проб UDP: "+percent(m,"udpProbeLossPercent")+" (ответов "+number(m,"udpReplies","")+" из "+number(m,"udpProbes","")+")\nПовторно отправлено TCP: "+percent(m,"tcpRetryPercent")+" ("+number(m,"tcpRetransmissions","")+" сегм.)"+"\nРасхождения целей: "+v.optInt("objectiveDifferences")+" · объектов на этом клиенте: "+number(response,"localWorldDifferences",""));
        JSONArray events=v.optJSONArray("events");StringBuilder lines=new StringBuilder();
        if(events!=null)for(int i=events.length()-1;i>=0;i--){
            JSONObject e=events.optJSONObject(i);if(e!=null){int t=e.optInt("seconds"); if(lines.length()>0)lines.append('\n');lines.append(String.format(java.util.Locale.ROOT,"%d:%02d  %s",t/60,t%60,e.optString("text")));}
        }
        journal.setText(lines.toString());
    }

    private String localAddress() {
        android.net.ConnectivityManager cm=(android.net.ConnectivityManager)getSystemService(CONNECTIVITY_SERVICE);
        if(cm!=null) try {
            for(android.net.Network n:cm.getAllNetworks()) {
                android.net.NetworkCapabilities caps=cm.getNetworkCapabilities(n);
                if(caps==null||!caps.hasTransport(android.net.NetworkCapabilities.TRANSPORT_WIFI))continue;
                android.net.LinkProperties lp=cm.getLinkProperties(n);
                if(lp!=null)for(android.net.LinkAddress a:lp.getLinkAddresses())if(a.getAddress() instanceof java.net.Inet4Address)return a.getAddress().getHostAddress();
            }
        } catch(SecurityException ignored) {}
        try { for(java.net.NetworkInterface iface:java.util.Collections.list(java.net.NetworkInterface.getNetworkInterfaces()))
            for(java.net.InetAddress a:java.util.Collections.list(iface.getInetAddresses()))
                if(a instanceof java.net.Inet4Address && !a.isLoopbackAddress() && a.isSiteLocalAddress())return a.getHostAddress();
        } catch(java.net.SocketException ignored) {}
        return "";
    }

    private void showIntroAction(boolean visible) {
        if (!visible) {
            if (introActions != null && introActions.getParent() instanceof android.view.ViewGroup)
                ((android.view.ViewGroup) introActions.getParent()).removeView(introActions);
            introActions = null;
            return;
        }
        if (introActions != null) return;
        introActions = new LinearLayout(this);
        introActions.setOrientation(LinearLayout.VERTICAL);
        addButton(introActions, "Пропустить", this::requestSkipIntro);
        FrameLayout.LayoutParams placement = new FrameLayout.LayoutParams(dp(148), -2, Gravity.BOTTOM | Gravity.END);
        placement.setMargins(dp(16), 0, dp(16), dp(12));
        addContentView(introActions, placement);
    }

    private boolean recoveryLost;
    private void showRecovery(boolean lost) {
        if(recovery!=null && recoveryLost==lost)return;
        hideRecovery();recoveryLost=lost;
        recovery=new FrameLayout(this);
        LinearLayout box=new LinearLayout(this);box.setOrientation(LinearLayout.VERTICAL);box.setPadding(dp(10),dp(6),dp(10),dp(6));box.setBackgroundColor(INK);
        boolean kicked=lost && "Ведущий исключил вас из этой комнаты".equals(latest.optString("status"));
        box.addView(label(lost?latest.optString("status","Связь с хостом прервана"):"Вы погибли",15,PAPER));
        if(lost&&!kicked)addButton(box,"Подключиться снова",() -> submit(object("op","reconnect"),false));
        else if(!lost)addButton(box,"Возродиться",() -> mUnityPlayer.queueGLThreadEvent(this::requestRespawn));
        if(lost)addButton(box,"Покинуть комнату",() -> submit(object("op","leave"),false));
        recovery.addView(box,new FrameLayout.LayoutParams(-2,-2,Gravity.CENTER));
        addContentView(recovery,new FrameLayout.LayoutParams(-1,-1));
    }
    private void hideRecovery(){ if(recovery==null)return; android.view.ViewParent p=recovery.getParent();if(p instanceof android.view.ViewGroup)((android.view.ViewGroup)p).removeView(recovery);recovery=null; }
    private int dp(float v){ return Math.round(v*density); }
    private static String value(EditText v){return v==null?"":v.getText().toString().trim();}
    private void section(String text){TextView t=label(text,24,PAPER);t.setTypeface(gameFont==null?Typeface.DEFAULT:gameFont,Typeface.BOLD);panel.addView(t);}
    private TextView label(String text,int size,int color){TextView t=new TextView(this);t.setText(text);if(gameFont!=null)t.setTypeface(gameFont);t.setTextSize(size);t.setTextColor(color);t.setPadding(0,dp(3),0,dp(3));return t;}
    private EditText field(String hint,String value,boolean secret){EditText e=new EditText(this);e.setSingleLine();e.setHint(hint);e.setContentDescription(hint);e.setTextColor(PAPER);e.setHintTextColor(MUTED);e.setTextSize(15);e.setInputType(InputType.TYPE_CLASS_TEXT|(secret?InputType.TYPE_TEXT_VARIATION_PASSWORD:0));e.setText(value);if(gameFont!=null)e.setTypeface(gameFont);panel.addView(e);return e;}
    private LinearLayout row(){LinearLayout row=new LinearLayout(this);row.setOrientation(LinearLayout.HORIZONTAL);panel.addView(row);return row;}
    private Button addButton(LinearLayout parent,String title,Runnable action) {
        Button b=new Button(this);
        b.setText(title); b.setAllCaps(false); b.setTextColor(PAPER); b.setTextSize(15);
        if(gameFont!=null)b.setTypeface(gameFont);
        boolean primary=title.equals("Создать") || title.equals("Начать расследование") || title.equals("Подключиться");
        Bitmap art=primary?actionArt:secondaryArt;
        b.setBackgroundTintList(null);
        if(art!=null) {
            BitmapDrawable painted=new BitmapDrawable(getResources(),art);
            painted.setGravity(Gravity.FILL);
            // The stock secondary sprite is a white mask tinted grey by the original uGUI Image.
            if(!primary)painted.setColorFilter(0xff525352,android.graphics.PorterDuff.Mode.MULTIPLY);
            b.setBackground(painted);
        } else {
            GradientDrawable background=new GradientDrawable();
            background.setColor(primary?GREEN:0xff525352); background.setCornerRadius(dp(2));
            b.setBackground(background); if(primary)b.setTextColor(INK);
        }
        boolean horizontal=parent.getOrientation()==LinearLayout.HORIZONTAL;
        LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(horizontal?0:-1,dp(45));
        if(horizontal)lp.weight=1;
        lp.topMargin=dp(4);parent.addView(b,lp);
        b.setOnClickListener(v->action.run());
        return b;
    }
    private void setStatus(String value){lastStatus=value;if(status!=null)status.setText(value);else if(!value.isEmpty())Toast.makeText(this,value,Toast.LENGTH_SHORT).show();}
}
