package id.c3os.link;

import android.Manifest;
import android.app.*;
import android.bluetooth.*;
import android.content.*;
import android.content.pm.*;
import android.graphics.*;
import android.graphics.drawable.GradientDrawable;
import android.os.*;
import android.provider.Settings;
import android.view.*;
import android.widget.*;
import java.util.*;

public class MainActivity extends Activity {
    private static final int MINT=0xff69e5bb, FG=0xffedf5fa, MUTED=0xffa5b7c7;
    private SharedPreferences prefs;
    private TextView status, detail, filter;
    private Button connect;
    private final Handler ui=new Handler(Looper.getMainLooper());
    private int dp(int n){ return Math.round(n*getResources().getDisplayMetrics().density); }
    private GradientDrawable bg(int color,int radius){
        GradientDrawable d=new GradientDrawable();
        d.setColor(color); d.setCornerRadius(dp(radius)); return d;
    }
    private <T extends View> T add(LinearLayout box,T view,int gap){
        LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-1,-2);
        lp.topMargin=dp(gap);box.addView(view,lp);return view;
    }
    private TextView line(LinearLayout box,String text,int size,int color,int gap){
        TextView v=new TextView(this);v.setText(text);v.setTextColor(color);v.setTextSize(size);
        v.setLineSpacing(dp(2),1); if(size>=19)v.setTypeface(Typeface.DEFAULT_BOLD);
        return add(box,v,gap);
    }
    private LinearLayout card(LinearLayout parent){
        LinearLayout b=new LinearLayout(this);b.setOrientation(LinearLayout.VERTICAL);
        b.setPadding(dp(18),dp(16),dp(18),dp(18));b.setBackground(bg(0xff192731,19));
        return add(parent,b,16);
    }
    private Button button(LinearLayout parent,String label,boolean primary,Runnable fn){
        Button b=new Button(this);b.setText(label);b.setAllCaps(false);
        b.setTextColor(primary?0xff092a24:FG); b.setBackground(bg(primary?MINT:0xff293d4c,12));
        b.setOnClickListener(v->fn.run());return add(parent,b,12);
    }
    private void toggle(LinearLayout box,String label,String key){
        Switch sw=new Switch(this);sw.setChecked(prefs.getBoolean(key,false));sw.setText(label);
        sw.setTextColor(FG);sw.setMinHeight(dp(48));
        sw.setOnCheckedChangeListener((v,on)->{
            prefs.edit().putBoolean(key,on).apply();
            LinkService s=LinkService.instance;
            if(s!=null)s.settingsChanged();
        });add(box,sw,6);
    }
    private boolean permitted(){
        return Build.VERSION.SDK_INT<31 || checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT)==PackageManager.PERMISSION_GRANTED;
    }
    private void message(String s){Toast.makeText(this,s,Toast.LENGTH_LONG).show();}
    private void connect(){
        if(!permitted()){
            requestPermissions(new String[]{Manifest.permission.BLUETOOTH_CONNECT},1);return;
        }
        if(Build.VERSION.SDK_INT>=33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)!=PackageManager.PERMISSION_GRANTED
           && !prefs.getBoolean("asked",false)){
            prefs.edit().putBoolean("asked",true).apply();
            requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS},2);return;
        }
        BluetoothAdapter a=getSystemService(BluetoothManager.class).getAdapter();
        if(a==null||!a.isEnabled()){ message("Aktifkan Bluetooth dulu.");return; }
        List<BluetoothDevice> boards=new ArrayList<>();
        List<String> names=new ArrayList<>();
        for(BluetoothDevice d:a.getBondedDevices()){
            String n=d.getName();
            if(n!=null && n.startsWith("C3OS")){
                boards.add(d);names.add(n+"  ·  "+d.getAddress());
            }
        }
        if(boards.isEmpty()){message("Pasangkan C3OS-Link di pengaturan Bluetooth Android dulu.");return;}
        new AlertDialog.Builder(this).setTitle("Pilih C3 milikmu").setItems(names.toArray(new String[0]),(dialog,i)->{
            String mac=boards.get(i).getAddress();
            prefs.edit().putString("board",mac).putBoolean("enabled",true).apply();
            startForegroundService(new Intent(this,LinkService.class));
        }).show();
    }
    @Override public void onRequestPermissionsResult(int id,String[] p,int[] results){
        super.onRequestPermissionsResult(id,p,results);
        if(permitted())connect();else message("Izin perangkat sekitar diperlukan untuk koneksi.");
    }
    private void selectApps(){
        Intent query=new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER);
        PackageManager pm=getPackageManager();
        Map<String,String> packages=new HashMap<>();
        for(ResolveInfo info:pm.queryIntentActivities(query,0)){
            String pkg=info.activityInfo.packageName;
            if(!pkg.equals(getPackageName()))packages.put(pkg,info.loadLabel(pm).toString());
        }
        List<String> ids=new ArrayList<>(packages.keySet());
        ids.sort((a,b)->packages.get(a).compareToIgnoreCase(packages.get(b)));
        Set<String> allowed=new HashSet<>(prefs.getStringSet("apps",Collections.emptySet()));
        allowed.retainAll(ids);
        String[] names=new String[ids.size()];boolean[] checked=new boolean[ids.size()];
        for(int i=0;i<ids.size();i++){
            names[i]=packages.get(ids.get(i))+"\n"+ids.get(i);checked[i]=allowed.contains(ids.get(i));
        }
        new AlertDialog.Builder(this).setTitle("Kirim notifikasi dari").setMultiChoiceItems(names,checked,(d,i,on)->{
            if(on)allowed.add(ids.get(i));else allowed.remove(ids.get(i));
        }).setNegativeButton("Batal",null).setPositiveButton("Simpan",(d,i)->{
            prefs.edit().putStringSet("apps",allowed).apply();
            if(LinkService.instance!=null)LinkService.instance.settingsChanged();
        }).show();
    }
    private final Runnable refresh=new Runnable(){
        public void run(){
            boolean running=LinkService.instance!=null;
            status.setText(running?LinkService.state:"Belum terhubung");
            detail.setText(running?prefs.getString("board","")+"  ·  BLE":"Pasangkan C3OS-Link, lalu pilih perangkat.");
            connect.setText(running?"Putuskan":"Sambungkan");
            String access=Alerts.ready?"Akses aktif":"Akses belum aktif";
            filter.setText(access+"  ·  "+prefs.getStringSet("apps",Collections.emptySet()).size()+" aplikasi dipilih");
            ui.postDelayed(this,700);
        }
    };
    @Override protected void onResume(){super.onResume();ui.post(refresh);}
    @Override protected void onPause(){ui.removeCallbacks(refresh);super.onPause();}
    @Override public void onCreate(Bundle saved){
        super.onCreate(saved);prefs=getSharedPreferences("link",0);
        ScrollView scroll=new ScrollView(this);
        scroll.setOnApplyWindowInsetsListener((v,insets)->{
            v.setPadding(0,insets.getSystemWindowInsetTop(),0,insets.getSystemWindowInsetBottom());return insets;
        });
        LinearLayout root=new LinearLayout(this);root.setOrientation(LinearLayout.VERTICAL);
        root.setPadding(dp(20),dp(18),dp(20),dp(36));scroll.addView(root);setContentView(scroll);
        line(root,"C3OS     /     PHONE LINK",12,MINT,4).setLetterSpacing(.12f);
        line(root,"C3Link",34,FG,5);
        LinearLayout link=card(root);
        status=line(link,"",22,MINT,0);detail=line(link,"",14,MUTED,5);
        connect=button(link,"Sambungkan",true,()->{
            if(LinkService.instance!=null)LinkService.instance.disconnect();else connect();
        });
        button(link,"Kirim toast uji",false,()->{
            if(LinkService.instance==null||!LinkService.instance.test())message("Sambungkan C3 dulu.");
        });
        EditText remote = new EditText(this);
        remote.setSingleLine(true);
        remote.setHint("Teks untuk keyboard C3OS");
        remote.setTextColor(FG);
        remote.setHintTextColor(MUTED);
        remote.setFilters(new android.text.InputFilter[]{new android.text.InputFilter.LengthFilter(96)});
        remote.setSaveEnabled(false);
        add(link,remote,12);
        button(link,"Kirim teks",false,()->{
            LinkService service=LinkService.instance;
            if(service==null){message("Sambungkan C3 dulu.");return;}
            if(!service.keyboardText(remote.getText().toString())){
                message("Gunakan 1–96 karakter ASCII saat koneksi aktif.");return;
            }
            remote.setText("");
        });
        line(link,"Koneksi tetap aktif setelah layar aplikasi ditutup. Gunakan Putuskan untuk berhenti.",13,MUTED,12);
        LinearLayout pair=card(root);
        line(pair,"Pasangkan perangkat",19,FG,0);
        line(pair,"1   Di C3, aktifkan Bluetooth di Settings.\n2   Buka Phone Link → Pairing & guide.\n3   Pilih C3OS-Link di Bluetooth HP dan masukkan kode OLED.\n4   Kembali ke sini lalu tekan Sambungkan.",14,MUTED,9);
        button(pair,"Buka Bluetooth",false,()->startActivity(new Intent(Settings.ACTION_BLUETOOTH_SETTINGS)));
        LinearLayout alerts=card(root);
        line(alerts,"Notifikasi & media",19,FG,0);filter=line(alerts,"",13,MINT,6);
        line(alerts,"Akses notifikasi Android memungkinkan C3Link membaca notifikasi dan sesi media. Hanya aplikasi pilihan yang diteruskan. Isi pesan tetap di HP jika pratinjau mati.",14,MUTED,10);
        button(alerts,"Kelola akses notifikasi",false,()->startActivity(new Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)));
        button(alerts,"Pilih aplikasi",false,this::selectApps);
        toggle(alerts,"Pratinjau isi pesan","preview");
        toggle(alerts,"Info & kontrol musik","media");
        toggle(alerts,"Cari HP dengan getaran","find");
        toggle(alerts,"Sinkronkan waktu C3","time");
        line(root,"C3Link 1.0.2   ·   Koneksi lokal tanpa internet",12,MUTED,18);
    }
}
