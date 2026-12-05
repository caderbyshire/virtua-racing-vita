package vr.room;

import java.awt.*;
import java.awt.event.WindowAdapter;
import java.awt.event.WindowEvent;
import java.io.IOException;
import java.net.URI;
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
    private final JTextArea join = new JTextArea(2, 42);
    private final JButton lookup = new JButton(RoomAddresses.LOOKUP);
    private final JTextArea internet = new JTextArea(5, 42);
    private RaceRoom active;
    private boolean lookingUp;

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
        internet.setEditable(false);
        internet.setLineWrap(true);
        internet.setWrapStyleWord(true);
        internet.setOpaque(false);
        content.add(settings); content.add(buttons); content.add(status);
        content.add(new JLabel("Local Wi-Fi · same network")); content.add(join);
        content.add(new JLabel("Internet · players on another network"));
        JTextArea warning = new JTextArea(RoomAddresses.SHARING, 4, 42);
        warning.setEditable(false); warning.setOpaque(false);
        warning.setLineWrap(true); warning.setWrapStyleWord(true);
        content.add(warning);
        content.add(lookup); content.add(internet);
        JPanel hosts = new JPanel(new FlowLayout(FlowLayout.LEADING));
        hosts.add(new JLabel("Server hosting"));
        hosts.add(hostLink(RoomAddresses.FREE_HOST, RoomAddresses.FREE_HOST_URL));
        hosts.add(hostLink(RoomAddresses.PAID_HOST, RoomAddresses.PAID_HOST_URL));
        content.add(hosts);
        for (Component child : content.getComponents()) ((JComponent)child).setAlignmentX(Component.LEFT_ALIGNMENT);
        open.addActionListener(e -> openRoom());
        start.addActionListener(e -> { if (active != null) active.startRace(); });
        close.addActionListener(e -> closeRoom());
        lookup.addActionListener(e -> lookupInternet());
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

    private JButton hostLink(String label, String url) {
        JButton button = new JButton(label);
        button.addActionListener(e -> {
            try {
                if (Desktop.isDesktopSupported() && Desktop.getDesktop().isSupported(Desktop.Action.BROWSE)) {
                    Desktop.getDesktop().browse(URI.create(url));
                } else if (System.getProperty("os.name").equals("Linux")) {
                    new ProcessBuilder("xdg-open", url).start();
                } else {
                    throw new UnsupportedOperationException();
                }
            } catch (IOException | UnsupportedOperationException | SecurityException ex) {
                JTextField address = new JTextField(url);
                address.setEditable(false); address.selectAll();
                JOptionPane.showMessageDialog(window, address, "Copy this link into your browser", JOptionPane.INFORMATION_MESSAGE);
            }
        });
        return button;
    }

    private void openRoom() {
        String title = RaceRoom.title(name.getText());
        try {
            RaceRoom room = new RaceRoom(19793, (Integer)seats.getValue(), title);
            active = room;
            name.setText(title);
            join.setText("Choose Multiplayer → Local Wi-Fi and join " + title + ".\n" + RoomAddresses.local(room.port()));
            internet.setText(RoomAddresses.DESCRIPTION);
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

    private void lookupInternet() {
        RaceRoom room = active;
        if (room == null || lookingUp) return;
        lookingUp = true;
        internet.setText(RoomAddresses.CHECKING);
        refresh();
        RoomAddresses.lookup(room.port(), result -> SwingUtilities.invokeLater(() -> {
            if (active != room) return;
            lookingUp = false;
            internet.setText(result);
            refresh();
        }));
    }

    private void closeRoom() {
        if (active != null) active.close();
        active = null; lookingUp = false;
        status.setText("Room closed"); join.setText(""); internet.setText(""); refresh();
    }

    private void refresh() {
        boolean idle = active == null;
        open.setEnabled(idle); name.setEnabled(idle); seats.setEnabled(idle);
        lookup.setEnabled(!idle && !lookingUp);
        close.setEnabled(!idle); start.setEnabled(!idle && active.canStart());
        if (!idle) status.setText(active.status());
    }
}
