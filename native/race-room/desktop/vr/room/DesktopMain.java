package vr.room;

import java.awt.*;
import java.awt.event.WindowAdapter;
import java.awt.event.WindowEvent;
import java.io.IOException;
import java.net.*;
import java.util.Collections;
import javax.swing.*;
import javax.swing.border.EmptyBorder;

public final class DesktopMain {
    private final JFrame window = new JFrame("VR Race Room");
    private final JTextField name = new JTextField("RACE ROOM", 12);
    private final JSpinner seats = new JSpinner(new SpinnerNumberModel(8, 2, 8, 1));
    private final JButton open = new JButton("Open race room");
    private final JButton start = new JButton("Start race");
    private final JButton close = new JButton("Close room");
    private final JLabel status = new JLabel("Room closed");
    private final JTextArea join = new JTextArea(3, 38);
    private RaceRoom active;

    public static void main(String[] args) throws Exception {
        if (args.length > 0 || GraphicsEnvironment.isHeadless()) {
            Main.main(args);
            return;
        }
        UIManager.setLookAndFeel(UIManager.getSystemLookAndFeelClassName());
        SwingUtilities.invokeLater(() -> new DesktopMain().show());
    }

    private void show() {
        JPanel content = new JPanel();
        content.setLayout(new BoxLayout(content, BoxLayout.Y_AXIS));
        content.setBorder(new EmptyBorder(16, 16, 16, 16));
        JPanel settings = new JPanel(new FlowLayout(FlowLayout.LEADING));
        settings.add(new JLabel("Room name")); settings.add(name);
        settings.add(new JLabel("Seats")); settings.add(seats);
        JPanel buttons = new JPanel(new FlowLayout(FlowLayout.LEADING));
        buttons.add(open); buttons.add(start); buttons.add(close);
        join.setEditable(false);
        join.setLineWrap(true);
        join.setWrapStyleWord(true);
        join.setOpaque(false);
        content.add(settings); content.add(buttons); content.add(status); content.add(join);
        open.addActionListener(e -> openRoom());
        start.addActionListener(e -> { if (active != null) active.startRace(); });
        close.addActionListener(e -> closeRoom());
        Timer timer = new Timer(300, e -> refresh());
        window.addWindowListener(new WindowAdapter() {
            @Override public void windowClosing(WindowEvent e) { timer.stop(); closeRoom(); }
        });
        window.setDefaultCloseOperation(JFrame.DISPOSE_ON_CLOSE);
        window.setContentPane(content);
        refresh();
        window.pack(); window.setLocationByPlatform(true); window.setVisible(true);
        timer.start();
    }

    private void openRoom() {
        String title = RaceRoom.title(name.getText());
        try {
            RaceRoom room = new RaceRoom(19793, (Integer)seats.getValue(), title);
            active = room;
            name.setText(title);
            join.setText("On your Vita, choose Local Wi-Fi and join " + title + ".\n" + addresses(room.port()));
            Thread worker = new Thread(() -> {
                try { room.run(); }
                catch (IOException ex) { SwingUtilities.invokeLater(() -> {
                    if (active == room) { closeRoom(); status.setText("Room closed: " + ex.getMessage()); }
                }); }
            }, "race-room");
            worker.setDaemon(true); worker.start();
        } catch (IOException ex) {
            status.setText("Could not open UDP port 19793: " + ex.getMessage());
        }
        refresh();
    }

    private static String addresses(int port) {
        StringBuilder result = new StringBuilder();
        try {
            for (NetworkInterface iface : Collections.list(NetworkInterface.getNetworkInterfaces())) {
                if (!iface.isUp() || iface.isLoopback()) continue;
                for (InetAddress ip : Collections.list(iface.getInetAddresses())) {
                    if (ip instanceof Inet4Address) {
                        if (result.length() > 0) result.append(", ");
                        result.append(ip.getHostAddress()).append(':').append(port);
                    }
                }
            }
        } catch (SocketException ignored) { }
        return result.length() == 0 ? "" : "Local address: " + result;
    }

    private void closeRoom() {
        if (active != null) active.close();
        active = null; status.setText("Room closed"); join.setText(""); refresh();
    }

    private void refresh() {
        boolean idle = active == null;
        open.setEnabled(idle); name.setEnabled(idle); seats.setEnabled(idle);
        close.setEnabled(!idle); start.setEnabled(!idle && active.canStart());
        if (!idle) status.setText(active.status());
    }
}
