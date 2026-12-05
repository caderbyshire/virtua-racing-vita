package vr.room;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.net.Uri;
import android.os.*;
import android.widget.*;

public final class RoomActivity extends Activity {
    private final Handler handler=new Handler(Looper.getMainLooper());
    private TextView state,join,internet;
    private NumberPicker count;
    private Button start,launch,stop,lookup;
    private EditText title;
    private RaceRoom shownRoom;
    private boolean lookingUp;
    private final Runnable refresh=new Runnable() {
        @Override public void run() {
            RaceRoom room=RoomService.active;
            String status=room==null ? RoomService.state : room.status();
            if (!status.contentEquals(state.getText())) state.setText(status);
            boolean idle=room==null && !"Opening room".equals(RoomService.state);
            start.setEnabled(idle); count.setEnabled(idle); title.setEnabled(idle); launch.setEnabled(room!=null && room.canStart()); stop.setEnabled(!idle);
            if (room!=shownRoom) {
                shownRoom=room;
                lookingUp=false;
                internet.setText(room==null ? "" : RoomAddresses.DESCRIPTION);
            }
            lookup.setEnabled(room!=null && !lookingUp);
            String endpoints=room==null ? "" : RoomAddresses.local(room.port());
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
        TextView localLabel=new TextView(this); localLabel.setText("Local Wi-Fi · same network"); layout.addView(localLabel);
        join=new TextView(this); join.setTextIsSelectable(true); layout.addView(join);
        TextView internetLabel=new TextView(this); internetLabel.setText("Internet · players on another network"); layout.addView(internetLabel);
        TextView warning=new TextView(this); warning.setText(RoomAddresses.SHARING); layout.addView(warning);
        lookup=new Button(this); lookup.setText(RoomAddresses.LOOKUP); lookup.setEnabled(false); layout.addView(lookup);
        internet=new TextView(this); internet.setTextIsSelectable(true); layout.addView(internet);
        TextView hosting=new TextView(this); hosting.setText("Server hosting"); layout.addView(hosting);
        layout.addView(hostLink(RoomAddresses.FREE_HOST,RoomAddresses.FREE_HOST_URL));
        layout.addView(hostLink(RoomAddresses.PAID_HOST,RoomAddresses.PAID_HOST_URL));
        lookup.setOnClickListener(v->{
            RaceRoom room=shownRoom;
            if (room==null || room!=RoomService.active || lookingUp) return;
            lookingUp=true; lookup.setEnabled(false); internet.setText(RoomAddresses.CHECKING);
            RoomAddresses.lookup(room.port(),result->runOnUiThread(()->{
                if (isDestroyed() || shownRoom!=room || RoomService.active!=room) return;
                lookingUp=false; lookup.setEnabled(true); internet.setText(result);
            }));
        });
        start.setOnClickListener(v->{
            String name=RaceRoom.title(title.getText().toString());
            title.setText(name); getPreferences(MODE_PRIVATE).edit().putString("title",name).apply();
            startForegroundService(new Intent(this,RoomService.class).putExtra("racers",count.getValue()).putExtra("title",name));
        });
        launch.setOnClickListener(v->{ RaceRoom room=RoomService.active; if (room!=null) room.startRace(); });
        stop.setOnClickListener(v->stopService(new Intent(this,RoomService.class)));
        ScrollView scroll=new ScrollView(this); scroll.addView(layout); setContentView(scroll);
    }
    private Button hostLink(String label,String url) {
        Button button=new Button(this); button.setText(label);
        button.setOnClickListener(v->{
            try {
                startActivity(new Intent(Intent.ACTION_VIEW,Uri.parse(url)));
            } catch (ActivityNotFoundException ex) {
                TextView address=new TextView(this); address.setText(url); address.setTextIsSelectable(true);
                new AlertDialog.Builder(this).setTitle("Copy this link into your browser")
                        .setView(address).setPositiveButton(android.R.string.ok,null).show();
            }
        });
        return button;
    }
    @Override public void onResume() { super.onResume(); handler.post(refresh); }
    @Override public void onPause() { handler.removeCallbacks(refresh); super.onPause(); }
}
