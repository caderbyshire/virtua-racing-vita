package vr.room;

import android.app.Activity;
import android.content.Intent;
import android.os.*;
import android.widget.*;
import java.net.*;
import java.util.*;

public final class RoomActivity extends Activity {
    private final Handler handler=new Handler(Looper.getMainLooper());
    private TextView state,join;
    private NumberPicker count;
    private Button start,launch,stop;
    private EditText title;
    private final Runnable refresh=new Runnable() {
        @Override public void run() {
            RaceRoom room=RoomService.active;
            String status=room==null ? RoomService.state : room.status();
            if (!status.contentEquals(state.getText())) state.setText(status);
            boolean idle=room==null && !"Opening room".equals(RoomService.state);
            start.setEnabled(idle); count.setEnabled(idle); title.setEnabled(idle); launch.setEnabled(room!=null && room.canStart()); stop.setEnabled(!idle);
            StringBuilder addresses=new StringBuilder();
            if (room!=null) try {
                for (NetworkInterface network:Collections.list(NetworkInterface.getNetworkInterfaces()))
                    for (InetAddress ip:Collections.list(network.getInetAddresses()))
                        if (ip instanceof Inet4Address && !ip.isLoopbackAddress())
                            addresses.append(ip.getHostAddress()).append(":").append(room.port()).append("\n");
            } catch (SocketException ignored) { }
            String endpoints=addresses.toString().trim();
            if (!endpoints.contentEquals(join.getText())) join.setText(endpoints);
            handler.postDelayed(this,900);
        }
    };
    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        LinearLayout layout=new LinearLayout(this);
        int pad=Math.round(20*getResources().getDisplayMetrics().density);
        layout.setPadding(pad,pad,pad,pad); layout.setOrientation(LinearLayout.VERTICAL);
        TextView label=new TextView(this); label.setText("Room name"); layout.addView(label);
        title=new EditText(this); title.setSingleLine(true); title.setSelectAllOnFocus(true);
        title.setFilters(new android.text.InputFilter[]{new android.text.InputFilter.LengthFilter(10)});
        title.setText(getPreferences(MODE_PRIVATE).getString("title","RACE ROOM")); layout.addView(title);
        TextView prompt=new TextView(this); prompt.setText("Room size (starts automatically when full)"); layout.addView(prompt);
        count=new NumberPicker(this); count.setMinValue(2); count.setMaxValue(8); count.setValue(8); layout.addView(count);
        start=new Button(this); start.setText("Open race room"); layout.addView(start);
        launch=new Button(this); launch.setText("Start race"); layout.addView(launch);
        stop=new Button(this); stop.setText("Close room"); layout.addView(stop);
        state=new TextView(this); state.setTextSize(20); layout.addView(state);
        join=new TextView(this); join.setTextIsSelectable(true); layout.addView(join);
        start.setOnClickListener(v->{
            String name=RaceRoom.title(title.getText().toString());
            title.setText(name); getPreferences(MODE_PRIVATE).edit().putString("title",name).apply();
            startForegroundService(new Intent(this,RoomService.class).putExtra("racers",count.getValue()).putExtra("title",name));
        });
        launch.setOnClickListener(v->{ RaceRoom room=RoomService.active; if (room!=null) room.startRace(); });
        stop.setOnClickListener(v->stopService(new Intent(this,RoomService.class)));
        ScrollView scroll=new ScrollView(this); scroll.addView(layout); setContentView(scroll);
    }
    @Override public void onResume() { super.onResume(); handler.post(refresh); }
    @Override public void onPause() { handler.removeCallbacks(refresh); super.onPause(); }
}
