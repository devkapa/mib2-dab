package mib2dab;

import java.io.*;
import java.lang.reflect.*;
import java.net.*;
import java.util.*;
import org.dsi.ifc.audio.*;
import org.dsi.ifc.base.DSIListener;
import org.dsi.ifc.radio.*;
import org.osgi.framework.*;

/** The service between a pretend dabd (a socket) and a pretend HMI (a listener and a small service registry). */
public final class DabRadioTest {
    static int bad, n; static final List heard = Collections.synchronizedList(new ArrayList()), orders = Collections.synchronizedList(new ArrayList());
    static volatile Object service; static volatile Dictionary props; static volatile DSIAudioManagementListener amp; static volatile OutputStream dabd; static volatile Socket conn;
    static void ok(boolean y, String w) { n++; if (!y) { bad++; System.out.println("FAIL " + w + "\n  heard " + heard + "\n  orders " + orders); } }
    static boolean wait(List l, String s, int ms) throws Exception { for (int k = 0; k < ms / 10; k++) { synchronized (l) { if (l.contains(s)) return true; } Thread.sleep(10); } return false; }
    static void say(String l) throws Exception { dabd.write((l + "\n").getBytes("ISO-8859-1")); dabd.flush(); }
    static void clear() throws Exception { Thread.sleep(80); heard.clear(); orders.clear(); }
    static Object proxy(Class c, InvocationHandler h) { return java.lang.reflect.Proxy.newProxyInstance(DabRadioTest.class.getClassLoader(), new Class[] {c}, h); }
    static String text(Object o) {
        if (o == null) return "null"; if (o instanceof Object[]) { StringBuffer b = new StringBuffer("["); Object[] a = (Object[]) o; for (int k = 0; k < a.length; k++) b.append(k == 0 ? "" : ",").append(text(a[k])); return b + "]"; }
        if (o instanceof ServiceInfo) return Long.toHexString(((ServiceInfo) o).sID); if (o instanceof EnsembleInfo) return Integer.toHexString(((EnsembleInfo) o).getEnsID()); if (o instanceof FrequencyInfo) return "" + ((FrequencyInfo) o).getFrequency();
        return o instanceof Number || o instanceof Boolean || o instanceof String ? "" + o : o.getClass().getName().replaceAll(".*\\.", "");
    }

    public static void main(String[] a) throws Exception {
        File on = new File(a[0], "wcarhmi.dab"), off = new File(a[0], "wcarhmi.nodab"); on.delete(); off.delete();
        DabRadio.ON = new String[] {on.getPath()}; DabRadio.OFF = new String[] {off.getPath()}; DabRadio.LOG = new File(a[0], "log").getPath();
        // the switch
        ok(DabRadio.coded(47) == -1 && DabRadio.coded(48) == -1, "no marker: the real coding"); new FileOutputStream(on).close(); new FileOutputStream(off).close(); ok(DabRadio.coded(47) == -1, "off wins");
        Field inst = DabRadio.class.getDeclaredField("inst"); inst.setAccessible(true); ok(inst.get(null) == null, "nothing started while off"); off.delete();
        String[] names = {"5A", "5D", "9A", "9D", "10A", "12D", "13A", "13D", "13F", ""}; int[] f = {174928, 180064, 202928, 208064, 209936, 229072, 230784, 235776, 239200, 100000}; for (int k = 0; k < f.length; k++) ok(DabRadio.block(f[k]).equals(names[k]), "channel " + f[k]);

        final ServerSocket ss = new ServerSocket(0, 5, InetAddress.getByName("127.0.0.1")); DabRadio.PORT = ss.getLocalPort();
        final Object listener = proxy(DSIDABTunerListener.class, new InvocationHandler() { public Object invoke(Object p, Method m, Object[] x) {
            if (m.getDeclaringClass() == Object.class) return m.getName().equals("equals") ? (Object) Boolean.valueOf(p == x[0]) : m.getName().equals("hashCode") ? (Object) Integer.valueOf(1) : "l";
            StringBuffer b = new StringBuffer(m.getName()); for (int k = 0; k < x.length; k++) b.append(' ').append(text(x[k])); heard.add(b.toString()); return null; } });
        final Object audio = proxy(DSIAudioManagement.class, new InvocationHandler() { public Object invoke(Object p, Method m, Object[] x) { if (m.getName().equals("setNotification")) amp = (DSIAudioManagementListener) x[x.length - 1]; return null; } });
        final ServiceReference rl = ref("org.dsi.ifc.radio.DSIDABTunerListener"), other = ref("org.dsi.ifc.radio.DSIAMFMTunerListener"), ra = ref("x");
        de.vw.mib.asl.framework.internal.framework.ServiceManager.bundleContext = (BundleContext) proxy(BundleContext.class, new InvocationHandler() { public Object invoke(Object p, Method m, Object[] x) {
            String s = m.getName(); if (s.equals("registerService")) { service = x[1]; props = (Dictionary) x[2]; return null; } if (s.equals("getServiceReferences")) return new ServiceReference[] {other, rl}; if (s.equals("getServiceReference")) return ra;
            if (s.equals("getService")) return x[0] == ra ? audio : x[0] == rl ? listener : "wrong one"; return s.equals("ungetService") ? Boolean.TRUE : null; } });
        ok(DabRadio.coded(47) == 2 && DabRadio.coded(48) == 0 && DabRadio.coded(58) == -1, "Band III, no L band, others real"); accept(ss);
        for (int k = 0; k < 300 && (service == null || amp == null); k++) Thread.sleep(10);
        ok(service != null && "org.dsi.ifc.radio.DSIDABTuner".equals(props.get("DEVICE_NAME")) && Integer.valueOf(0).equals(props.get("DEVICE_INSTANCE")), "announced like a stock service"); ok(amp != null, "follows the amplifier");
        ok(wait(orders, "mute 1", 500) && wait(orders, "list", 500), "silent at first, asks for the list");
        DSIDABTuner t = (DSIDABTuner) service; DSIListener l = (DSIListener) listener; t.setNotification(l); ok(wait(heard, "updateAvailability 2 1", 2000) && wait(heard, "updateServiceList [] 1", 500) && wait(heard, "updateSyncStatus 1 1", 500), "first values"); clear();
        // a scan: told at its end, in order of frequency
        say("scan 202928"); say("ensemble 202928 1003 e1 Second"); say("station 202928 1301 72 Three"); say("ensemble 201072 1001 e1 First Mux"); say("station 201072 1201 88 Station One"); say("station 201072 1202 64 Two"); Thread.sleep(80); ok(heard.isEmpty(), "quiet during a scan");
        say("scan done"); ok(wait(heard, "updateServiceList [1201,1202,1301] 1", 1000) && wait(heard, "updateEnsembleList [1001,1003] 1", 500) && wait(heard, "updateFrequencyList [201072,202928] 1", 500), "lists after the scan"); clear();
        // choose, step, tune, failure, cancel
        t.selectService(DSIDABTuner.SELECTSERVICEMODE_SID_AND_FREQUENCY, 0x1202, 0, 0, 0, 0, 201072); ok(wait(orders, "play 201072 1202", 500) && wait(heard, "selectServiceStatus 1", 500), "select"); say("sync 0 201072"); say("playing 201072 1202");
        ok(wait(heard, "selectServiceStatus 3", 500) && heard.contains("updateSelectedService 1202 1") && heard.contains("updateSyncStatus 4 1") && !heard.contains("updateSyncStatus 1 1"), "selected, no loss shown on the way");
        ok(heard.indexOf("updateSelectedService 1202 1") < heard.indexOf("selectServiceStatus 3"), "station before status"); clear();
        t.seekService(DSIDABTuner.SEEKSERVICEMODE_ABORT + 1); ok(wait(heard, "seekServiceStatus 1", 500), "seek"); Thread.sleep(50); ok(orders.contains("play 202928 1301") || orders.contains("play 201072 1201"), "a neighbour"); String o = (String) orders.get(0); say("failed " + o.substring(5)); ok(wait(heard, "seekServiceStatus 4", 500), "seek failed"); clear();
        t.selectService(DSIDABTuner.SELECTSERVICEMODE_INDEX, 0, 0, 0, 0, 99, 0); ok(wait(heard, "selectServiceStatus 7", 500) && orders.isEmpty(), "index out of range"); t.selectService(DSIDABTuner.SELECTSERVICEMODE_SID_AND_FREQUENCY, 0x9999, 0, 0, 0, 0, 1); ok(wait(heard, "selectServiceStatus 4", 500), "unknown station"); clear();
        t.tuneEnsemble(DSIDABTuner.TUNEENSEMBLEMODE_ENSID, 0x1003, 0, 0); ok(wait(orders, "tune 202928", 500), "tune by id"); say("sync 1 202928"); ok(wait(heard, "tuneEnsembleStatus 3", 500), "tuned"); clear();
        t.selectService(DSIDABTuner.SELECTSERVICEMODE_INDEX, 0, 0, 0, 0, 0, 0); t.selectService(DSIDABTuner.SELECTSERVICEMODE_INDEX, 0, 0, 0, 0, 1, 0); ok(wait(heard, "selectServiceStatus 2", 500), "the newer request replaces the older"); clear();
        ok(wait(heard, "selectServiceStatus 5", 8500), "no answer: given up after 7 s"); clear();
        // a request during a scan waits for its end
        t.forceLMUpdate(1); ok(wait(orders, "scan", 500) && wait(heard, "forceLMUpdateStatus 1", 500), "update"); say("scan 174928"); Thread.sleep(50); t.selectService(DSIDABTuner.SELECTSERVICEMODE_INDEX, 0, 0, 0, 0, 0, 0); Thread.sleep(50); ok(!orders.contains("play 201072 1201"), "held back"); say("scan done"); ok(wait(orders, "play 201072 1201", 500) && wait(heard, "forceLMUpdateStatus 2", 500), "then done"); say("playing 201072 1201"); clear();
        // the amplifier
        amp.updateActiveEntertainmentConnection(26, 0, 1); amp.updateActiveConnection(26, 0, 1); ok(wait(orders, "mute 0", 500), "heard on DAB"); clear(); amp.updateActiveConnection(155, 0, 1); Thread.sleep(50); ok(orders.isEmpty(), "a spoken direction does not mute");
        amp.updateActiveConnection(70, 0, 1); ok(wait(orders, "mute 1", 500), "silent in a call"); amp.updateActiveConnection(26, 0, 1); ok(wait(orders, "mute 0", 500), "back"); clear(); amp.updateActiveEntertainmentConnection(1, 0, 1); ok(wait(orders, "mute 1", 500), "silent on FM"); clear();
        // broken lines, a receiver that dies and comes back
        say(""); say("station"); say("station x y z"); say("playing 1 zz"); say("ensemble 201072 zz e1 Bad"); say("\u00ff\u00fe garbage"); say("sound 44100 1 88"); ok(wait(heard, "updateAudioStatus AudioStatus 1", 500), "survives nonsense"); clear();
        conn.close(); ok(wait(heard, "updateSyncStatus 1 1", 1000), "reception lost when dabd is gone"); t.selectService(DSIDABTuner.SELECTSERVICEMODE_INDEX, 0, 0, 0, 0, 1, 0); ok(wait(heard, "selectServiceStatus 5", 500), "refused at once without dabd"); service = null; clear(); accept(ss); ok(wait(orders, "list", 3000), "asks again"); Thread.sleep(100); ok(service == null, "announced only once"); clear();
        t.clearNotification(l); say("sound 48000 0 64"); Thread.sleep(80); ok(heard.isEmpty(), "no updates after leaving");
        System.out.println(n + " checks, " + bad + " failed"); System.exit(bad == 0 ? 0 : 1);
    }
    static ServiceReference ref(final String name) { return (ServiceReference) proxy(ServiceReference.class, new InvocationHandler() { public Object invoke(Object p, Method m, Object[] x) { return m.getName().equals("getProperty") ? x[0].equals("DEVICE_NAME") ? (Object) name : Integer.valueOf(0) : null; } }); }
    static void accept(ServerSocket ss) throws Exception {
        conn = ss.accept(); final BufferedReader r = new BufferedReader(new InputStreamReader(conn.getInputStream(), "ISO-8859-1")); dabd = conn.getOutputStream();
        Thread t = new Thread() { public void run() { try { String l; while ((l = r.readLine()) != null) orders.add(l); } catch (IOException e) { } } }; t.setDaemon(true); t.start();
    }
}
