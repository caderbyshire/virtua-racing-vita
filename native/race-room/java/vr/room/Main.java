package vr.room;

public final class Main {
    public static void main(String[] args) throws Exception {
        if (args.length==4 && args[0].equals("gateway")) {
            Gateway.serve(Integer.parseInt(args[1]),new java.net.InetSocketAddress(args[2],Integer.parseInt(args[3])));
            return;
        }
        if (args.length>3) throw new IllegalArgumentException("Usage: java -jar vr-race-room.jar [racers 2-8] [UDP port] [room name]");
        int racers=args.length>0 ? Integer.parseInt(args[0]) : 8;
        int port=args.length>1 ? Integer.parseInt(args[1]) : 19793;
        try (RaceRoom room=new RaceRoom(port,racers,args.length>2 ? args[2] : "RACE ROOM")) {
            Runtime.getRuntime().addShutdownHook(new Thread(room::close));
            System.out.println(room.status());
            Thread keyboard=new Thread(()->{
                java.util.Scanner input=new java.util.Scanner(System.in);
                while (input.hasNextLine()) { input.nextLine(); room.startRace(); }
            });
            keyboard.setDaemon(true); keyboard.start();
            Thread monitor=new Thread(()->{
                String previous=room.status();
                while (!Thread.currentThread().isInterrupted()) {
                    try { Thread.sleep(250); } catch (InterruptedException e) { return; }
                    String current=room.status();
                    if (!current.equals(previous)) { System.out.println(current); previous=current; }
                }
            });
            monitor.setDaemon(true); monitor.start();
            try { room.run(); } finally { monitor.interrupt(); }
        }
    }
}
