package id.c3os.link;

import android.app.*;
import android.bluetooth.*;
import android.content.*;
import android.content.pm.*;
import android.media.MediaMetadata;
import android.media.session.*;
import android.os.*;
import java.nio.charset.StandardCharsets;
import java.util.*;

public class LinkService extends Service {
    static volatile LinkService instance;
    static volatile String state="";
    static final UUID SERVICE=UUID.fromString("c3100001-15b1-42bc-9a20-43c301000001");
    static final UUID CHANNEL=UUID.fromString("c3100002-15b1-42bc-9a20-43c301000001");
    static final UUID CCCD=UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");
    private static final String STOP="id.c3os.link.STOP";
    SharedPreferences prefs;
    private final Handler handler=new Handler(Looper.getMainLooper());
    private final ArrayDeque<String> queue=new ArrayDeque<>();
    private BluetoothGatt gatt;
    private BluetoothGattCharacteristic channel;
    private BluetoothAdapter adapter;
    private boolean active,online,writing;
    private int retry,offset,part,capacity;
    private String lastMedia="",lastBattery="";
    private long lastSync,lastPing,lastBuzz;
    private NotificationManager manager;
    @Override public IBinder onBind(Intent i){return null;}
    @Override public void onCreate(){
        super.onCreate();
        prefs=getSharedPreferences("link",0);
        manager=getSystemService(NotificationManager.class);
        manager.createNotificationChannel(new NotificationChannel("connection","Koneksi C3",NotificationManager.IMPORTANCE_LOW));
        adapter=getSystemService(BluetoothManager.class).getAdapter();
        instance=this;
    }
    private Notification notification(){
        PendingIntent open=PendingIntent.getActivity(this,1,new Intent(this,MainActivity.class),PendingIntent.FLAG_IMMUTABLE);
        PendingIntent stop=PendingIntent.getService(this,2,new Intent(this,LinkService.class).setAction(STOP),PendingIntent.FLAG_IMMUTABLE);
        return new Notification.Builder(this,"connection").setSmallIcon(R.drawable.status)
            .setContentTitle("C3Link  ·  "+state).setContentText("Bluetooth LE  /  C3OS")
            .setOngoing(true).setOnlyAlertOnce(true).setContentIntent(open)
            .addAction(new Notification.Action.Builder(null,"Putuskan",stop).build()).build();
    }
    private void update(String value){
        state=value;
        if(active)manager.notify(41,notification());
    }
    @Override public int onStartCommand(Intent intent,int flags,int id){
        if((intent!=null&&STOP.equals(intent.getAction()))||!prefs.getBoolean("enabled",false)||
            (Build.VERSION.SDK_INT>=31&&checkSelfPermission("android.permission.BLUETOOTH_CONNECT")!=PackageManager.PERMISSION_GRANTED)){
            disconnect();return START_NOT_STICKY;
        }
        if(active)return START_STICKY;
        state="Menghubungkan";
        try{
            if(Build.VERSION.SDK_INT>=29)startForeground(41,notification(),ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
            else startForeground(41,notification());
        }catch(RuntimeException e){disconnect();return START_NOT_STICKY;}
        active=true;
        connect();
        return START_STICKY;
    }
    void disconnect(){
        prefs.edit().putBoolean("enabled",false).apply();
        active=false;clear();
        stopForeground(STOP_FOREGROUND_REMOVE);stopSelf();
    }
    @Override public void onDestroy(){
        active=false;clear();instance=null;super.onDestroy();
    }
    private void clear(){
        handler.removeCallbacksAndMessages(null);
        online=writing=false;
        queue.clear();channel=null;
        offset=0;capacity=19;lastMedia=lastBattery="";lastSync=lastPing=0;
        BluetoothGatt old=gatt;gatt=null;
        if(old!=null)try{old.disconnect();old.close();}catch(SecurityException ignored){}
    }
    private void retry(String reason){
        clear();
        if(!active)return;
        int wait=Math.min(60,2<<Math.min(5,retry++));
        update(reason+" · "+wait+" dtk");
        handler.postDelayed(this::connect,wait*1000L);
    }
    private final Runnable timeout=()->retry("Tidak ada respons");
    private void watch(long ms){handler.removeCallbacks(timeout);handler.postDelayed(timeout,ms);}
    private void connect(){
        if(!active)return;
        try{
            if(adapter==null||!adapter.isEnabled()){retry("Bluetooth mati");return;}
            BluetoothDevice board=adapter.getRemoteDevice(prefs.getString("board",""));
            if(board.getBondState()!=BluetoothDevice.BOND_BONDED){retry("Pasangkan ulang");return;}
            update("Menghubungkan");
            gatt=board.connectGatt(this,false,callbacks,BluetoothDevice.TRANSPORT_LE);
            if(gatt==null){retry("BLE belum siap");return;}
            watch(20000);
        }catch(SecurityException|IllegalArgumentException e){disconnect();}
    }
    private void event(BluetoothGatt g,Runnable action){
        handler.post(()->{
            if(!active||g!=gatt)return;
            try{action.run();}catch(SecurityException e){disconnect();}
        });
    }
    private void discover(){
        if(!gatt.discoverServices())retry("Gagal membaca layanan");
        else watch(12000);
    }
    private final BluetoothGattCallback callbacks=new BluetoothGattCallback(){
        @Override public void onConnectionStateChange(BluetoothGatt g,int status,int next){
            event(g,()->{
                if(status!=0||next==BluetoothProfile.STATE_DISCONNECTED){retry("C3 terputus");return;}
                if(next==BluetoothProfile.STATE_CONNECTED){
                    if(!g.requestMtu(185))discover();else watch(10000);
                }
            });
        }
        @Override public void onMtuChanged(BluetoothGatt g,int mtu,int status){
            event(g,()->{
                if(status==0)capacity=Math.max(19,Math.min(181,mtu-4));
                if(channel==null)discover();
            });
        }
        @Override public void onServicesDiscovered(BluetoothGatt g,int status){
            event(g,()->{
                BluetoothGattService service=g.getService(SERVICE);
                if(status!=0||service==null||(channel=service.getCharacteristic(CHANNEL))==null){
                    retry("Periksa firmware C3");return;
                }
                BluetoothGattDescriptor d=channel.getDescriptor(CCCD);
                if(d==null||!g.setCharacteristicNotification(channel,true)){retry("Kanal BLE gagal");return;}
                d.setValue(BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE);
                if(!g.writeDescriptor(d)){retry("Izin BLE gagal");return;}
                watch(10000);
            });
        }
        @Override public void onDescriptorWrite(BluetoothGatt g,BluetoothGattDescriptor d,int code){
            event(g,()->{
                if(code!=0){retry("Periksa pairing");return;}
                handler.removeCallbacks(timeout);
                online=true;update("Sinkronisasi");refresh.run();
            });
        }
        @Override public void onCharacteristicWrite(BluetoothGatt g,BluetoothGattCharacteristic c,int code){
            event(g,()->{
                if(code!=0||!writing||queue.isEmpty()){retry("Gagal mengirim");return;}
                handler.removeCallbacks(timeout);writing=false;
                offset+=part;
                if(offset==queue.peek().length()){
                    String sent=queue.remove();offset=0;
                    if(sent.startsWith("B\t")){retry=0;update("Terhubung");}
                }
                pump();
            });
        }
        @Override public void onCharacteristicChanged(BluetoothGatt g,BluetoothGattCharacteristic c){
            byte[] b=c.getValue();if(b!=null)onCharacteristicChanged(g,c,b);
        }
        @Override public void onCharacteristicChanged(BluetoothGatt g,BluetoothGattCharacteristic c,byte[] b){
            if(CHANNEL.equals(c.getUuid())&&b.length==1){
                int command=b[0];event(g,()->control(command));
            }
        }
    };
    static String clean(CharSequence value,int max){
        if(value==null)return "";
        StringBuilder result=new StringBuilder();
        for(int i=0;i<value.length()&&result.length()<max;i++){
            char c=value.charAt(i);
            result.append(c<32?' ':c>126?'?':c);
        }
        return result.toString().trim();
    }
    private String label(String pkg){
        try{
            PackageManager pm=getPackageManager();
            return clean(pm.getApplicationLabel(pm.getApplicationInfo(pkg,0)),26);
        }catch(PackageManager.NameNotFoundException e){return clean(pkg,26);}
    }
    private boolean send(String s){
        if(!online||queue.size()>=16||s.length()>192)return false;
        queue.add(s);pump();return true;
    }
    private void pump(){
        if(writing||queue.isEmpty()||!online)return;
        String item=queue.peek();
        part=Math.min(capacity,item.length()-offset);
        byte[] bytes=new byte[part+1];
        bytes[0]=(byte)((offset==0?1:0)|(offset+part==item.length()?2:0));
        System.arraycopy(item.substring(offset,offset+part).getBytes(StandardCharsets.US_ASCII),0,bytes,1,part);
        channel.setWriteType(BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT);
        channel.setValue(bytes);writing=true;
        try{
            if(!gatt.writeCharacteristic(channel)){retry("Kanal sibuk");return;}
            watch(8000);
        }catch(SecurityException e){disconnect();}
    }
    void alert(String pkg,String title,String message){
        if(!online||!Alerts.ready)return;
        send("N\t"+label(pkg)+"\t"+title+"\t"+message);
    }
    boolean test(){return send("N\tC3Link\tTes koneksi\tHalo dari Android");}
    boolean keyboardText(String value){
        if(value.isEmpty() || value.length()>96)return false;
        for(int i=0;i<value.length();i++){
            char c=value.charAt(i);
            if(c<32 || c>126)return false;
        }
        return send("K\t"+value);
    }
    void settingsChanged(){
        if(!online)return;
        // Discard queued private data after a filter or permission change.
        String current=writing?queue.peek():null;
        queue.clear();if(current!=null)queue.add(current);
        lastMedia="";lastSync=0;
        handler.removeCallbacks(refresh);handler.post(refresh);
    }
    private MediaController player(){
        if(!Alerts.ready||!prefs.getBoolean("media",false))return null;
        try{
            List<MediaController> all=getSystemService(MediaSessionManager.class)
                .getActiveSessions(new ComponentName(this,Alerts.class));
            for(MediaController c:all)if(c.getPlaybackState()!=null&&c.getPlaybackState().getState()==PlaybackState.STATE_PLAYING)return c;
            return all.isEmpty()?null:all.get(0);
        }catch(SecurityException e){return null;}
    }
    private String media(){
        MediaController c=player();
        if(c==null)return "M\t\t\t\t0\t0";
        MediaMetadata m=c.getMetadata();PlaybackState s=c.getPlaybackState();
        long a=s==null?0:s.getActions();
        boolean playing=s!=null&&s.getState()==PlaybackState.STATE_PLAYING;
        int mask=((a&PlaybackState.ACTION_SKIP_TO_PREVIOUS)!=0?1:0)|
            ((a&(PlaybackState.ACTION_PLAY_PAUSE|(playing?PlaybackState.ACTION_PAUSE:PlaybackState.ACTION_PLAY)))!=0?2:0)|
            ((a&PlaybackState.ACTION_SKIP_TO_NEXT)!=0?4:0)|((a&PlaybackState.ACTION_STOP)!=0?8:0);
        return "M\t"+label(c.getPackageName())+"\t"+clean(m==null?null:m.getText(MediaMetadata.METADATA_KEY_TITLE),63)
            +"\t"+clean(m==null?null:m.getText(MediaMetadata.METADATA_KEY_ARTIST),39)+"\t"+(playing?1:0)+"\t"+mask;
    }
    private void control(int cmd){
        if(!online)return;
        if(cmd==6 || cmd==7){
            android.widget.Toast.makeText(this,cmd==6 ? "Teks masuk antrean keyboard"
                : "Buka keyboard biasa di C3OS dan coba lagi",android.widget.Toast.LENGTH_SHORT).show();
            return;
        }
        if(cmd==5){
            long now=SystemClock.elapsedRealtime();
            if(prefs.getBoolean("find",false)&&(lastBuzz==0||now-lastBuzz>6000)){
                lastBuzz=now;
                getSystemService(Vibrator.class).vibrate(VibrationEffect.createWaveform(new long[]{0,600,250,600,250,600},-1));
                send("N\tC3Link\tCari HP\tGetaran dikirim");
            }
            return;
        }
        MediaController c=player();if(c==null)return;
        MediaController.TransportControls t=c.getTransportControls();
        switch(cmd){
            case 1:t.skipToPrevious();break;
            case 2:if(c.getPlaybackState()!=null&&c.getPlaybackState().getState()==PlaybackState.STATE_PLAYING)t.pause();else t.play();break;
            case 3:t.skipToNext();break;
            case 4:t.stop();break;
        }
        handler.removeCallbacks(refresh);handler.postDelayed(refresh,350);
    }
    private final Runnable refresh=new Runnable(){
        public void run(){
            if(!online)return;
            long now=SystemClock.elapsedRealtime();
            if(lastPing==0||now-lastPing>=60000){
                BatteryManager bm=getSystemService(BatteryManager.class);
                String battery="B\t"+clean(Build.MODEL+" / Android "+Build.VERSION.RELEASE,31)+"\t"+
                    bm.getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY)+"\t"+(bm.isCharging()?1:0);
                if(send(battery)){lastBattery=battery;lastPing=now;}
            }
            if(prefs.getBoolean("time",false)&&(lastSync==0||now-lastSync>1800000)){
                if(send("T\t"+System.currentTimeMillis()/1000))lastSync=now;
            }
            String current=media();
            if(!current.equals(lastMedia)&&send(current))lastMedia=current;
            if(online)handler.postDelayed(this,prefs.getBoolean("media",false)&&Alerts.ready?3000:60000);
        }
    };
}
