package vr.room;

import java.io.Closeable;
import java.io.IOException;
import java.net.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.security.SecureRandom;
import java.util.*;

/** A transport host. Only racing cabinets are assigned Model 1 seats. */
public final class RaceRoom implements Closeable {
    private static final int BEACON=1, JOIN=2, LIST=3, LEAVE=4, REFUSED=5, START=6, BLOCK=9;
    private static final byte[] MAGIC={'M','1','V','R',2,5};
    private static final int FINGERPRINT=0xaef2a90e;
    private final SecureRandom random=new SecureRandom();
    private final DatagramSocket socket;
    private final int target;
    private final ArrayList<Racer> seats=new ArrayList<>(8);
    private final byte[] buffer=new byte[1401];
    private final DatagramPacket incoming=new DatagramPacket(buffer,buffer.length);
    private final DatagramPacket outgoing=new DatagramPacket(new byte[0],0);
    private final InetSocketAddress broadcast=new InetSocketAddress("255.255.255.255",19794);
    private final InetSocketAddress loopback=new InetSocketAddress("127.0.0.1",19794);
    private int room,serial,generation,revision;
    private boolean playing;
    private long nextService,nextBeacon;
    private volatile String status;
    private final byte[] roomName;
    private final java.util.concurrent.atomic.AtomicInteger startRequest=new java.util.concurrent.atomic.AtomicInteger();
    private volatile int readyRoom;

    public static String title(String text) {
        String result=text==null ? "" : text.toUpperCase(Locale.ROOT).replaceAll("[^A-Z0-9. -]"," ").trim();
        if (result.length()>10) result=result.substring(0,10).trim();
        return result.isEmpty() ? "RACE ROOM" : result;
    }
    public boolean canStart() { return readyRoom!=0; }
    public void startRace() { startRequest.set(readyRoom); }

    private static final class Racer {
        final int id;
        final byte[] name;
        final InetSocketAddress address;
        int status;
        boolean started, gone, confirmed;
        long heard;
        Racer(int id, byte[] name, InetSocketAddress address) {
            this.id=id; this.name=name; this.address=address;
        }
    }
    public RaceRoom(int port,int racers) throws IOException {
        this(port,racers,"RACE ROOM");
    }
    public RaceRoom(int port,int racers,String title) throws IOException {
        roomName=Arrays.copyOf(title(title).getBytes(StandardCharsets.US_ASCII),10);
        if (racers<2 || racers>8 || port<1 || port>65535) throw new IllegalArgumentException("Choose 2 to 8 racers and a valid UDP port");
        target=racers;
        socket=new DatagramSocket(port);
        try {
            socket.setBroadcast(true);
            socket.setSoTimeout(30);
            reset();
        } catch (SocketException e) { socket.close(); throw e; }
    }
    public String status() { return status; }
    public int port() { return socket.getLocalPort(); }
    public void close() { socket.close(); }
    private int newId() { int id; do { id=random.nextInt(); } while (id==0); return id; }
    private void reset() {
        readyRoom=0; startRequest.set(0); room=newId(); seats.clear(); playing=false; revision=0; nextService=nextBeacon=0; describe();
    }
    private void describe() {
        int live=0;
        for (Racer racer:seats) if (!racer.gone) live++;
        status=(playing ? "Racing" : "Waiting")+"  "+live+" / "+target+"  •  UDP "+port();
    }
    private ByteBuffer packet(int kind,int sender,int capacity) {
        return ByteBuffer.allocate(capacity).order(ByteOrder.LITTLE_ENDIAN)
                         .put(MAGIC).put((byte)kind).putInt(sender).putInt(room);
    }
    private void send(byte[] bytes,int length,InetSocketAddress to) throws IOException {
        outgoing.setData(bytes,0,length); outgoing.setSocketAddress(to); socket.send(outgoing);
    }
    private void send(ByteBuffer p,InetSocketAddress to) throws IOException { send(p.array(),p.position(),to); }
    // Older guests recognize control traffic under grid seat one's ID.
    // Seat one itself accepts control traffic under the independent room ID.
    private int controlId(Racer to) { return to==seats.get(0) ? room : seats.get(0).id; }
    private void sendList(Racer to) throws IOException {
        ByteBuffer p=packet(LIST,controlId(to),224);
        p.putShort((short)revision).put((byte)seats.size());
        for (Racer r:seats)
            p.putInt(r.id).put(r.name).put((byte)1).put((byte)(r.gone?1:0)).putInt(0).putShort((short)0).put((byte)r.status);
        send(p,to.address);
    }
    private void sendStart(Racer to) throws IOException {
        ByteBuffer p=packet(START,controlId(to),180);
        p.put((byte)serial).put((byte)seats.size());
        for (Racer r:seats) p.putInt(r.id).put((byte)1).put(r.name);
        p.putShort((short)17).put(new byte[]{'M','1','L','S'}).putInt(FINGERPRINT).putInt(generation);
        p.put(new byte[]{4,1,0,0,1}); // English, normal race, course select, normal difficulty
        send(p,to.address);
    }
    private void remove(Racer r) throws IOException {
        if (r==seats.get(0)) {
            // The arcade elects the first cabinet as its master for this race.
            // End this generation while every client still recognizes its control ID.
            for (Racer peer:seats) if (peer!=r && !peer.gone) send(packet(LEAVE,controlId(peer),15),peer.address);
            reset();
            return;
        }
        if (playing) r.gone=true; else seats.remove(r);
        revision++; nextService=0; describe();
    }
    private void accept(int size,InetSocketAddress from,long now) throws IOException {
        if (size<15 || size>1400) return;
        for (int i=0;i<MAGIC.length;i++) if (buffer[i]!=MAGIC[i]) return;
        ByteBuffer p=ByteBuffer.wrap(buffer,0,size).order(ByteOrder.LITTLE_ENDIAN);
        int kind=p.get(6)&255, id=p.getInt(7), dest=p.getInt(11);
        if (id==0 || id==room || (dest!=room && !(kind==JOIN && dest==0))) return;
        Racer racer=null;
        for (Racer r:seats) {
            if (r.id==id) { if (!r.address.equals(from)) return; racer=r; }
            else if (r.address.equals(from) && !r.gone) return;
        }
        if (kind==JOIN) {
            if (size<27 || buffer[25]!=1) return;
            boolean capable=size==30 && buffer[27]=='R' && buffer[28]=='R' && buffer[29]==1;
            if (racer==null) {
                if (seats.isEmpty() && !capable) {
                    status="Waiting for a room-enabled racer to take seat one";
                    return; // Older guests retry JOIN and can take any remaining seat.
                }
                if (playing || seats.size()>=target) {
                    send(packet(REFUSED,room,16).put((byte)(playing?2:1)),from); return;
                }
                racer=new Racer(id,Arrays.copyOfRange(buffer,15,25),from);
                seats.add(racer); revision++; nextService=0; describe();
            }
            if (!racer.gone) {
                racer.heard=now; racer.status=buffer[26]&255;
                racer.confirmed |= dest==room;
            }
        } else if (racer!=null && !racer.gone) {
            if (kind==LEAVE && size==15) { remove(racer); return; }
            if (kind!=BLOCK || !playing || size<19 || size>1043 || (buffer[15]&255)!=serial ||
                (p.getShort(17)&65535)!=size-19) return;
            racer.heard=now; racer.started=true; racer.status=buffer[16]&255;
            // Preserve original cabinet ID, generation, sequence and every link-RAM byte.
            for (Racer peer:seats) if (peer!=racer && !peer.gone) send(buffer,size,peer.address);
        }
    }
    private void service(long now) throws IOException {
        if (now>=nextService) {
            for (int i=seats.size()-1;i>=0;i--) {
                Racer r=seats.get(i);
                if (!r.gone && now-r.heard>5000) remove(r);
            }
            if (playing && seats.stream().filter(r->!r.gone).count()<2) {
                for (Racer r:seats) if (!r.gone) send(packet(LEAVE,controlId(r),15),r.address);
                reset(); return;
            }
            boolean ready=!playing && seats.size()>=2 && seats.stream().allMatch(r->r.status==1 && r.confirmed);
            readyRoom=ready ? room : 0;
            boolean requested=startRequest.getAndSet(0)==room;
            if (ready && (seats.size()==target || requested)) {
                readyRoom=0;
                playing=true; serial=(serial+1)&255; generation=newId(); describe();
            }
            for (Racer r:seats) if (!r.gone) {
                sendList(r);
                if (playing && !r.started) sendStart(r);
            }
            nextService=now+250;
        }
        if (now>=nextBeacon) {
            ByteBuffer p=packet(BEACON,room,32).put(roomName).put((byte)seats.size()).put((byte)seats.size()).put((byte)(playing?1:0));
            // Direct IP also works on interfaces that disallow broadcast.
            try { send(p,broadcast); } catch (IOException ignored) { }
            send(p,loopback); nextBeacon=now+500;
        }
    }
    public void run() throws IOException {
        while (!socket.isClosed()) {
            int size=0;
            incoming.setLength(buffer.length);
            try { socket.receive(incoming); size=incoming.getLength(); }
            catch (SocketTimeoutException idle) { }
            catch (SocketException stopped) { if (socket.isClosed()) return; throw stopped; }
            long now=System.nanoTime()/1000000L;
            if (size>0) accept(size,(InetSocketAddress)incoming.getSocketAddress(),now);
            service(now);
        }
    }
}
