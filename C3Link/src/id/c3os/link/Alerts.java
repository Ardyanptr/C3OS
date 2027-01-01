package id.c3os.link;

import android.app.Notification;
import android.service.notification.*;
import java.util.Collections;

public class Alerts extends NotificationListenerService {
    static volatile boolean ready;
    @Override public void onListenerConnected(){ready=true;}
    @Override public void onListenerDisconnected(){
        ready=false;
        if(LinkService.instance!=null)LinkService.instance.settingsChanged();
    }
    @Override public void onNotificationPosted(StatusBarNotification sbn){
        LinkService service=LinkService.instance;
        if(service==null||!ready||sbn==null||!sbn.isClearable())return;
        String pkg=sbn.getPackageName();
        if(!service.prefs.getStringSet("apps",Collections.emptySet()).contains(pkg))return;
        Notification n=sbn.getNotification();
        if(n==null||n.extras==null||n.visibility==Notification.VISIBILITY_SECRET||
           (n.flags&Notification.FLAG_GROUP_SUMMARY)!=0)return;
        String title="",text="";
        if(service.prefs.getBoolean("preview",false)){
            title=LinkService.clean(n.extras.getCharSequence(Notification.EXTRA_TITLE),34);
            text=LinkService.clean(n.extras.getCharSequence(Notification.EXTRA_TEXT),89);
            String content=title+" "+text;
            if(content.matches("(?i).*(otp|passcode|verifi|password|kode|\\d{4,8}).*"))return;
        }
        service.alert(pkg,title,text);
    }
}