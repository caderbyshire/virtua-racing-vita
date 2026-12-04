package vr.room;

import java.io.*;
import java.net.*;
import java.nio.*;
import java.nio.channels.*;
import java.util.*;

/** Public UDP entrance to one race room reachable over a private route such as WireGuard. */
public final class Gateway {
    private static final class Route {
        final SocketAddress racer;
        final DatagramChannel upstream;
        long lastRacer;
        Route(SocketAddress racer, InetSocketAddress room, Selector selector) throws IOException {
            this.racer=racer;
            upstream=DatagramChannel.open(StandardProtocolFamily.INET);
            try {
                upstream.configureBlocking(false);
                upstream.connect(room);
                upstream.register(selector,SelectionKey.OP_READ,this);
            } catch (IOException e) { upstream.close(); throw e; }
        }
    }
    static void serve(int publicPort,InetSocketAddress room) throws IOException {
        Map<SocketAddress,Route> routes=new HashMap<>();
        ByteBuffer bytes=ByteBuffer.allocate(1401);
        try (Selector selector=Selector.open();
             DatagramChannel outside=DatagramChannel.open(StandardProtocolFamily.INET)) {
            outside.configureBlocking(false);
            outside.bind(new InetSocketAddress(publicPort));
            outside.register(selector,SelectionKey.OP_READ);
            System.out.println("UDP "+publicPort+" forwards to "+room);
            while (!Thread.currentThread().isInterrupted()) {
                selector.select(500);
                long now=System.nanoTime()/1000000L;
                for (Iterator<SelectionKey> it=selector.selectedKeys().iterator(); it.hasNext();) {
                    SelectionKey key=it.next(); it.remove();
                    if (!key.isValid()) continue;
                    DatagramChannel channel=(DatagramChannel)key.channel();
                    Route route=(Route)key.attachment();
                    bytes.clear();
                    SocketAddress from;
                    try { from=channel.receive(bytes); }
                    catch (PortUnreachableException lost) { continue; }
                    int n=bytes.position();
                    if (from==null || n<15 || n>1400 || bytes.get(0)!='M' || bytes.get(1)!='1' ||
                        bytes.get(2)!='V' || bytes.get(3)!='R' || bytes.get(4)!=2 || bytes.get(5)!=5) continue;
                    bytes.flip();
                    if (route!=null) {
                        outside.send(bytes,route.racer);
                    } else {
                        route=routes.get(from);
                        if (route==null) {
                            if (routes.size()>=16 || bytes.get(6)!=2 || n<27 || bytes.get(25)!=1) continue;
                            route=new Route(from,room,selector); routes.put(from,route);
                        }
                        route.lastRacer=now;
                        try { route.upstream.write(bytes); } catch (PortUnreachableException ignored) { }
                    }
                }
                for (Iterator<Route> it=routes.values().iterator(); it.hasNext();) {
                    Route route=it.next();
                    if (now-route.lastRacer>10000) { route.upstream.close(); it.remove(); }
                }
            }
        } finally { for (Route route:routes.values()) route.upstream.close(); }
    }
}
