package vr.room;

import android.app.*;
import android.content.Intent;
import android.os.*;
import java.io.IOException;

public final class RoomService extends Service {
    static volatile String state="Room closed";
    static volatile RaceRoom active;
    private Thread worker;
    private PowerManager.WakeLock wake;
    private volatile boolean stopping;
    @Override public IBinder onBind(Intent intent) { return null; }
    @Override public int onStartCommand(Intent intent,int flags,int startId) {
        if (worker!=null) return START_NOT_STICKY;
        NotificationManager manager=getSystemService(NotificationManager.class);
        manager.createNotificationChannel(new NotificationChannel("room","Race room",NotificationManager.IMPORTANCE_LOW));
        PendingIntent open=PendingIntent.getActivity(this,0,new Intent(this,RoomActivity.class),PendingIntent.FLAG_IMMUTABLE);
        Notification notice=new Notification.Builder(this,"room").setSmallIcon(android.R.drawable.ic_dialog_info)
            .setContentTitle("VR Race Room").setContentText("Tap to view or stop the room").setContentIntent(open).setOngoing(true).build();
        startForeground(1,notice);
        int target=intent==null ? 8 : intent.getIntExtra("racers",8);
        String title=intent==null ? null : intent.getStringExtra("title");
        wake=getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK,"VR:RaceRoom");
        wake.acquire();
        state="Opening room";
        worker=new Thread(()->{
            try (RaceRoom room=new RaceRoom(19793,target,title)) {
                active=room;
                if (!stopping) room.run();
            } catch (IOException e) {
                if (!stopping) state="Could not run room ("+e.getMessage()+")";
            } finally {
                active=null;
                stopSelf(startId);
            }
        },"VR room");
        worker.start();
        return START_NOT_STICKY;
    }
    @Override public void onDestroy() {
        stopping=true;
        RaceRoom room=active;
        if (room!=null) room.close();
        if (wake!=null && wake.isHeld()) wake.release();
        if (!state.startsWith("Could not")) state="Room closed";
        super.onDestroy();
    }
}
