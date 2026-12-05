package vr.room;

import java.io.BufferedReader;
import java.io.IOException;
import java.io.InputStreamReader;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.util.Collections;
import java.util.Enumeration;
import java.util.LinkedHashSet;
import java.util.Set;
import java.util.function.Consumer;

final class RoomAddresses {
    static final String LOOKUP = "Show internet address";
    static final String SHARING = "Only share your home IP address with people you love and trust. "
            + "You share it at your own risk. For public races, run Race Room on a separate server and share that server’s address.";
    static final String FREE_HOST = "Oracle Cloud (free tier)";
    static final String FREE_HOST_URL = "https://www.oracle.com/cloud/free/";
    static final String PAID_HOST = "DigitalOcean (paid plans)";
    static final String PAID_HOST_URL = "https://www.digitalocean.com/pricing/droplets";
    static final String DESCRIPTION = "Looks up your public IPv4 address with ipify.org.";
    static final String CHECKING = "Looking up the internet address…";
    static final String UNAVAILABLE = "Lookup unavailable. Try again or check your router’s Internet/WAN IPv4 address.";

    static String local(int port) {
        Set<String> endpoints = new LinkedHashSet<>();
        try {
            Enumeration<NetworkInterface> networks = NetworkInterface.getNetworkInterfaces();
            if (networks != null) {
                for (NetworkInterface network : Collections.list(networks)) {
                    if (!network.isUp() || network.isLoopback()) continue;
                    for (InetAddress ip : Collections.list(network.getInetAddresses())) {
                        if (ip instanceof Inet4Address && !ip.isLoopbackAddress() && !ip.isLinkLocalAddress())
                            endpoints.add(ip.getHostAddress() + ":" + port);
                    }
                }
            }
        } catch (SocketException | SecurityException ignored) {}
        return endpoints.isEmpty() ? "Join by room name on the same Wi-Fi." : String.join(", ", endpoints);
    }

    static void lookup(int port, Consumer<String> finished) {
        Thread worker = new Thread(() -> {
            String result;
            try {
                result = "Multiplayer → Internet\n" + publicAddress() + ":" + port + "\nOn a home router, forward UDP " + port
                        + " to the room host and allow it through the host firewall.";
            } catch (IOException | SecurityException failure) {
                result = UNAVAILABLE;
            }
            finished.accept(result);
        }, "room-address-lookup");
        worker.setDaemon(true);
        worker.start();
    }

    private static String publicAddress() throws IOException {
        HttpURLConnection request = (HttpURLConnection)new URL("https://api.ipify.org").openConnection();
        request.setConnectTimeout(5000);
        request.setReadTimeout(5000);
        request.setUseCaches(false);
        request.setInstanceFollowRedirects(false);
        try {
            if (request.getResponseCode() != 200) throw new IOException("Address lookup failed");
            try (BufferedReader in = new BufferedReader(new InputStreamReader(request.getInputStream(),
                    StandardCharsets.US_ASCII))) {
                char[] reply = new char[32];
                int length = 0;
                while (length < reply.length) {
                    int count = in.read(reply, length, reply.length - length);
                    if (count == -1) break;
                    length += count;
                }
                if (length == reply.length) throw new IOException("Invalid address response");
                String text = new String(reply, 0, length).trim();
                if (!text.matches("[0-9]{1,3}(\\.[0-9]{1,3}){3}")) throw new IOException("Invalid IPv4 address");
                String[] parts = text.split("\\.");
                byte[] bytes = new byte[4];
                for (int i = 0; i < bytes.length; i++) {
                    int octet = Integer.parseInt(parts[i]);
                    if (octet > 255) throw new IOException("Invalid IPv4 address");
                    bytes[i] = (byte)octet;
                }
                InetAddress ip = InetAddress.getByAddress(bytes);
                int first = bytes[0] & 255, second = bytes[1] & 255;
                if (first == 0 || first >= 224 || (first == 100 && second >= 64 && second < 128)
                        || ip.isLoopbackAddress() || ip.isLinkLocalAddress() || ip.isSiteLocalAddress())
                    throw new IOException("A public IPv4 address is required");
                return ip.getHostAddress();
            }
        } finally {
            request.disconnect();
        }
    }
}
