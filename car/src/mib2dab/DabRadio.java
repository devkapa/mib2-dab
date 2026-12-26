package mib2dab;

import de.vw.mib.asl.framework.internal.framework.ServiceManager;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileWriter;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.Socket;
import java.util.ArrayList;
import java.util.Hashtable;
import org.dsi.ifc.audio.DSIAudioManagement;
import org.dsi.ifc.audio.DSIAudioManagementListener;
import org.dsi.ifc.base.DSIListener;
import org.dsi.ifc.radio.AudioStatus;
import org.dsi.ifc.radio.ComponentInfo;
import org.dsi.ifc.radio.DABRadioText;
import org.dsi.ifc.radio.DABRadioTextPlusInfo;
import org.dsi.ifc.radio.DABSlideShowInfo;
import org.dsi.ifc.radio.DSIDABTuner;
import org.dsi.ifc.radio.DSIDABTunerListener;
import org.dsi.ifc.radio.DataServiceInfo;
import org.dsi.ifc.radio.EnsembleInfo;
import org.dsi.ifc.radio.FrequencyInfo;
import org.dsi.ifc.radio.ServiceInfo;
import org.osgi.framework.BundleContext;
import org.osgi.framework.ServiceReference;

/**
 * The unit's digital radio service (DSIDABTuner) for units without a DAB receiver, on top of our receiver program dabd (127.0.0.1:5393,
 * the lines are described in src/dabd.c). The HMI's own DAB pages do the rest.
 *
 * Off unless a marker file exists: wcarhmi.dab in the root of the SD card or next to the jar; wcarhmi.nodab beside either switches it off.
 * Then coded() makes the HMI read the DAB band of its coding as "Band III"; the coding in the unit is not written. The service is
 * announced once dabd answers, with the same properties as the unit's own services. Everything goes out from one thread, as there.
 */
public final class DabRadio implements DSIDABTuner, Runnable {
    static String[] ON = {"/fs/sda0/wcarhmi.dab", "/mnt/app/eso/hmi/lsd/jars/wcarhmi.dab"};
    static String[] OFF = {"/fs/sda0/wcarhmi.nodab", "/mnt/app/eso/hmi/lsd/jars/wcarhmi.nodab"};
    static String LOG = "/dev/shmem/wcardab.log";
    static int PORT = 5393;
    static final int BAND1 = 47, BAND2 = 48;              // coding ids: byte 10, low and high half
    static final int DAB_CONNECTION = 26, PROMPT = 155;   // audio connections: the DAB source, a spoken direction mixed in
    static final long ANSWER_MS = 7000L;
    private static final int[] ATTRS = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 18, 19, 20, 21, 22, 24, 25, 27, 28, 29, 30, 31, 32, 33, 34, 35};
    private static final int[] LISTS = {ATTR_FREQUENCYLIST, ATTR_ENSEMBLELIST, ATTR_SERVICELIST};
    private static final int[] CHANNEL = {ATTR_SELECTEDFREQUENCY, ATTR_SELECTEDENSEMBLE, ATTR_SYNCSTATUS, ATTR_QUALITY};
    private static final int[] STATION = {ATTR_SELECTEDFREQUENCY, ATTR_SELECTEDENSEMBLE, ATTR_SELECTEDSERVICE, ATTR_SELECTEDCOMPONENT, ATTR_SYNCSTATUS, ATTR_QUALITY, ATTR_AUDIOSTATUS, ATTR_RADIOTEXT};
    private static final int SELECT = 1, SEEK = 2, TUNE = 3, PREPARE = 4, UPDATE = 5;   // which status an answer is

    private static DabRadio inst;
    private static int lines;

    // ---- the switch, asked by the coding's reader
    static boolean any(String[] p) { for (int k = 0; k < p.length; k++) if (new File(p[k]).exists()) return true; return false; }
    /** The value the HMI must read for a coding id, or -1: the real one. Must not throw: called while the HMI starts. */
    public static int coded(int id) {
        if (id != BAND1 && id != BAND2) return -1;
        try {
            if (!any(ON) || any(OFF)) return -1;
            start();
            return id == BAND1 ? 2 : 0;                   // Europe/Australia Band III, no L band
        } catch (Throwable t) { return -1; }
    }
    static synchronized void start() {
        if (inst != null) return;
        inst = new DabRadio(); Thread t = new Thread(inst, "WcarDab"); t.setDaemon(true); t.setPriority(Thread.MIN_PRIORITY + 1); t.start();
        Thread w = new Thread(new Runnable() { public void run() { inst.deliver(); } }, "WcarDab-out"); w.setDaemon(true); w.start();
    }
    static synchronized void log(String s) {
        if (++lines > 2000) return;
        try { FileWriter w = new FileWriter(LOG, lines > 1); w.write((System.currentTimeMillis() / 1000L) + " " + s + "\n"); w.close(); } catch (IOException e) { }
    }

    // ---- what is known
    static final class Ens { int khz, id, ecc; String name = ""; final ArrayList list = new ArrayList(); }
    static final class Stn { Ens e; long sid; int kbps; String name = ""; }
    private final ArrayList all = new ArrayList();        // Ens, by frequency
    private OutputStream out; private Ens on; private Stn stn;
    private boolean sync, scanning, stereo = true, audible, forced, registered; private int rate = 48000, linking = 0, ent = -1, act = -1;
    private String wait, late; private int answer, turn;  // the one request that is still open, and which status answers it
    private BundleContext ctx;

    private static final int[] RASTER = {174928, 176640, 178352, 180064, 181936, 183648, 185360, 187072, 188928, 190640, 192352, 194064, 195936, 197648, 199360, 201072, 202928, 204640, 206352, 208064,
        209936, 211648, 213360, 215072, 216928, 218640, 220352, 222064, 223936, 225648, 227360, 229072, 230784, 232496, 234208, 235776, 237488, 239200};
    /** The channel's name: 5A to 12D, then 13A to 13F. */
    static String block(int khz) { for (int k = 0; k < RASTER.length; k++) if (RASTER[k] == khz) return k < 32 ? (5 + k / 4) + "ABCD".substring(k % 4, k % 4 + 1) : 13 + "ABCDEF".substring(k - 32, k - 31); return ""; }
    private Ens ens(int khz, boolean make) {
        int at = 0; for (int k = 0; k < all.size(); k++) { Ens e = (Ens) all.get(k); if (e.khz == khz) return e; if (e.khz < khz) at = k + 1; }
        if (!make) return null; Ens e = new Ens(); e.khz = khz; all.add(at, e); return e;
    }
    private static Stn stn(Ens e, long sid) { for (int k = 0; e != null && k < e.list.size(); k++) { Stn s = (Stn) e.list.get(k); if (s.sid == sid) return s; } return null; }
    private ArrayList every() { ArrayList r = new ArrayList(); for (int k = 0; k < all.size(); k++) r.addAll(((Ens) all.get(k)).list); return r; }

    // ---- dabd
    private void tell(String l) { try { if (out != null) { out.write((l + "\n").getBytes("ISO-8859-1")); out.flush(); } } catch (IOException e) { } }
    public void run() {
        log("switched on");
        for (;;) {
            try {
                Socket s = new Socket("127.0.0.1", PORT); BufferedReader in = new BufferedReader(new InputStreamReader(s.getInputStream(), "ISO-8859-1")); String l;
                try {
                    synchronized (this) { out = s.getOutputStream(); tell(audible ? "mute 0" : "mute 1"); tell("list"); } log("receiver connected"); register();
                    while ((l = in.readLine()) != null) try { synchronized (this) { hear(l); } } catch (RuntimeException e) { log("line " + l + ": " + e); }
                } finally { try { s.close(); } catch (IOException e) { } }
            } catch (IOException e) { } catch (Throwable t) { log("stopped: " + t); return; }
            synchronized (this) { if (out != null) { log("receiver gone"); out = null; sync = false; now(CHANNEL); } }
            try { Thread.sleep(2000L); } catch (InterruptedException e) { return; }
        }
    }
    private void register() throws InterruptedException {
        if (registered) return; while ((ctx = ServiceManager.bundleContext) == null) Thread.sleep(200L);
        Hashtable p = new Hashtable(); p.put("DEVICE_NAME", "org.dsi.ifc.radio.DSIDABTuner"); p.put("DEVICE_INSTANCE", new Integer(0));
        ctx.registerService("org.dsi.ifc.radio.DSIDABTuner", this, p); registered = true; log("service registered");
        Thread t = new Thread(new Runnable() { public void run() { listen(); } }, "WcarDab-audio"); t.setDaemon(true); t.start();
    }
    private static int number(String s) { try { return Integer.parseInt(s); } catch (NumberFormatException e) { return 0; } }
    void hear(String l) {
        String[] f = new String[5]; int n = 0, b; String r = l; while (n < 4 && (b = r.indexOf(' ')) >= 0) { f[n++] = r.substring(0, b); r = r.substring(b + 1); }
        f[n++] = r; String w = f[0]; int khz = n > 1 ? number(f[1]) : 0;
        if (w.equals("ensemble") && n > 3) {
            Ens e = ens(khz, true); e.id = Integer.parseInt(f[2], 16); e.ecc = Integer.parseInt(f[3], 16); e.name = n > 4 ? f[4].trim() : ""; if (!scanning) now(LISTS);
        } else if (w.equals("station") && n > 3) {
            Ens e = ens(khz, true); long sid = Long.parseLong(f[2], 16); Stn s = stn(e, sid); if (s == null) { s = new Stn(); s.e = e; s.sid = sid; e.list.add(s); }
            s.kbps = number(f[3]); s.name = n > 4 ? f[4].trim() : ""; if (!scanning) now(LISTS);
        } else if (w.equals("scan") && n > 1) {
            if (!f[1].equals("done")) { if (!scanning) log("scan"); scanning = true; return; }
            if (!scanning) return; scanning = false; log("scan done: " + all.size() + " ensembles, " + every().size() + " stations"); now(LISTS);
            if (forced) { forced = false; status(UPDATE, 2); if (late == null && stn != null) tell("play " + stn.e.khz + " " + Long.toHexString(stn.sid)); }
            if (late != null) { String q = late; late = null; tell(q); clock(); }
        } else if (w.equals("sync") && n > 1) {
            boolean y = f[1].equals("1"); if (!y && wait != null) return;   // a change of channel is no loss of reception
            sync = y; if (sync && n > 2) { Ens e = ens(number(f[2]), false); if (e != null) on = e; }
            if (wait == null || !wait.startsWith("P")) now(CHANNEL); if (sync && on != null) done("T " + on.khz, 3);
        } else if (w.equals("playing") && n > 2) {
            Stn s = stn(ens(khz, false), Long.parseLong(f[2], 16)); if (s == null) return; stn = s; on = s.e; sync = true; now(STATION); done("P " + khz + " " + f[2], 3);
        } else if (w.equals("failed") && n > 2) done("P " + khz + " " + f[2], 0);
        else if (w.equals("sound") && n > 2) { rate = khz; stereo = f[2].equals("1"); now(new int[] {ATTR_AUDIOSTATUS}); }
        else if (w.equals("source") && n > 1) { log("signal source " + f[1]); if (f[1].equals("0")) { sync = false; now(CHANNEL); } }
        else if (w.equals("gap") && n > 1) log("gap " + f[1]);
    }

    // ---- one request at a time stays open until dabd has done it, or for 7 s
    private void done(String what, int s) { if (wait == null || !wait.equals(what)) return; int a = answer; wait = null; status(a, s != 0 ? s : a == SELECT ? 5 : a == SEEK ? 4 : 6); }
    private void ask(String what, int a, String order) {
        if (wait != null) { int b = answer; wait = null; status(b, 2); } wait = what; answer = a; status(a, 1);
        if (out == null) { done(what, 0); return; } if (scanning) late = order; else { tell(order); clock(); }
    }
    private void clock() {
        final int mine = ++turn; Thread t = new Thread("WcarDab-wait") { public void run() { try { Thread.sleep(ANSWER_MS); } catch (InterruptedException e) { return; } synchronized (DabRadio.this) { if (mine == turn && wait != null) done(wait, 0); } } }; t.setDaemon(true); t.start();
    }
    private void play(Stn s, int a) { String q = s.e.khz + " " + Long.toHexString(s.sid); ask("P " + q, a, "play " + q); }
    private void tune(int khz, int a) { ask("T " + khz, a, "tune " + khz); }

    // ---- the amplifier: we play while DAB is the source and nothing but a spoken direction lies over it
    private void listen() {
        for (int k = 0; k < 600; k++) try {
            ServiceReference r = ctx.getServiceReference("org.dsi.ifc.audio.DSIAudioManagement");
            if (r != null) { DSIAudioManagement a = (DSIAudioManagement) ctx.getService(r); a.setNotification(new int[] {2, 3}, new Amp()); log("follows the amplifier"); return; }
            Thread.sleep(500L);
        } catch (InterruptedException e) { return; } catch (Throwable t) { log("amplifier: " + t); return; }
        log("no amplifier service");
    }
    private final class Amp implements DSIAudioManagementListener {
        public void updateActiveConnection(int c, int t, int valid) { if (valid == 1) heard(c, -1); }
        public void updateActiveEntertainmentConnection(int c, int t, int valid) { if (valid == 1) heard(-1, c); }
        public void asyncException(int a, String b, int c) { log("amplifier: " + a + " " + b); }
        public void errorConnection(int a, int b, int c) { } public void fadedIn(int a, int b) { } public void pauseConnection(int a, int b) { } public void startConnection(int a, int b) { }
        public void stopConnection(int a, int b) { } public void updateAMAvailable(int a, int b, int c) { } public void responseVolumelock(int a, int b, boolean c) { }
    }
    synchronized void heard(int active, int source) {
        if (active >= 0) act = active; if (source >= 0) ent = source; boolean y = ent == DAB_CONNECTION && (act == DAB_CONNECTION || act == PROMPT); if (y == audible) return;
        audible = y; log((y ? "heard" : "silent") + ": source " + ent + ", active " + act); tell(y ? "mute 0" : "mute 1");
    }

    // ---- what the HMI asks for
    public synchronized void selectService(int m, long sid, int ensId, int ecc, int comp, int index, long khz) {
        if (m == SELECTSERVICEMODE_ABORT) { wait = null; late = null; status(SELECT, 2); return; }
        ArrayList l = every(); Stn s = null; if (m == SELECTSERVICEMODE_INDEX) { if (index >= 0 && index < l.size()) s = (Stn) l.get(index); }
        else for (int k = 0; k < l.size(); k++) {
            Stn q = (Stn) l.get(k); if (q.sid != sid) continue; boolean here = m == SELECTSERVICEMODE_SID_AND_FREQUENCY ? q.e.khz == khz : m == SELECTSERVICEMODE_SID_AND_ENSID ? q.e.id == ensId : q.e == on;
            if (s == null || here) s = q; if (here) break;
        }
        if (s == null) status(SELECT, m == SELECTSERVICEMODE_INDEX ? 7 : 4); else play(s, SELECT);
    }
    public synchronized void seekService(int m) {
        if (m == SEEKSERVICEMODE_ABORT) { wait = null; late = null; status(SEEK, 2); return; } boolean down = m == 2 || m == 7 || m == 9 || m == 11;
        if (all.isEmpty()) { status(SEEK, 4); return; }
        if (m >= SEEKSERVICEMODE_ENSEMBLE_UP) {
            int k = on == null ? 0 : all.indexOf(on) + (down ? all.size() - 1 : 1); Ens e = (Ens) all.get(k % all.size());
            if (m < 8 && !e.list.isEmpty()) play((Stn) e.list.get(0), SEEK); else tune(e.khz, SEEK); return;
        }
        ArrayList l = every(); if (l.isEmpty()) { status(SEEK, 4); return; } int k = stn == null ? 0 : l.indexOf(stn) + (down ? l.size() - 1 : 1); play((Stn) l.get(k % l.size()), SEEK);
    }
    public synchronized void tuneEnsemble(int m, int ensId, int ecc, long f) {
        if (m == TUNEENSEMBLEMODE_ABORT) { wait = null; late = null; status(TUNE, 2); return; } int khz = (int) f;
        if (m == TUNEENSEMBLEMODE_ENSID) { khz = 0; for (int k = 0; k < all.size(); k++) if (((Ens) all.get(k)).id == ensId) khz = ((Ens) all.get(k)).khz; }
        if (khz <= 0) { status(TUNE, 6); return; }
        if (sync && on != null && on.khz == khz && !scanning) { status(TUNE, 1); now(CHANNEL); status(TUNE, 3); return; } tune(khz, TUNE);
    }
    public synchronized void prepareTuning(int a, long b, int c, int d, int e, int f) { status(PREPARE, 1); status(PREPARE, 2); }
    public synchronized void forceLMUpdate(int m) {
        if (m == 1) { status(UPDATE, 1); if (out == null) { status(UPDATE, 3); return; } forced = true; if (!scanning) tell("scan"); return; }
        if (m == 3) { all.clear(); now(LISTS); } forced = false; status(UPDATE, m == 3 ? 2 : 3);
    }
    public synchronized void switchLinkingDeviceUsage(int m) { linking = m; now(new int[] {ATTR_LINKINGUSAGESTATUS}); }
    public void selectDataService(int a, int b, long c, int d) { } public void switchDRC(boolean a) { } public void switchLinking(int a) { } public void switchFrequencyTable(int a) { }
    public void reset(int a) { } public void enableRadioTextPlus(int[] a) { } public void setEpgMode(int a) { } public void setSlideShowMode(int a) { } public void setIntellitextMode(int a) { }
    public void getEPGDetailData(int a, int b, long c, int d) { } public void profileChange(int a) { } public void profileCopy(int a, int b) { } public void profileReset(int a) { } public void profileResetAll() { }

    // ---- what it is told
    private final Hashtable subs = new Hashtable();       // attribute -> ArrayList of listeners
    private final ArrayList queue = new ArrayList();
    private void post(Runnable r) { synchronized (queue) { queue.add(r); queue.notify(); } }
    void deliver() {
        for (;;) {
            Runnable r; synchronized (queue) { while (queue.isEmpty()) try { queue.wait(); } catch (InterruptedException e) { return; } r = (Runnable) queue.remove(0); }
            try { r.run(); } catch (Throwable t) { log("answer: " + t); }
        }
    }
    public void setNotification(int[] a, DSIListener l) { for (int k = 0; a != null && k < a.length; k++) setNotification(a[k], l); }
    public void setNotification(DSIListener l) { setNotification(ATTRS, l); }
    public void setNotification(final int a, final DSIListener l) {
        if (!(l instanceof DSIDABTunerListener)) return;
        synchronized (subs) { ArrayList s = (ArrayList) subs.get(new Integer(a)); if (s == null) subs.put(new Integer(a), s = new ArrayList()); if (!s.contains(l)) s.add(l); }
        post(new Runnable() { public void run() { update(a, new Object[] {l}); } });
    }
    public void clearNotification(int[] a, DSIListener l) { for (int k = 0; a != null && k < a.length; k++) clearNotification(a[k], l); }
    public void clearNotification(DSIListener l) { clearNotification(ATTRS, l); }
    public void clearNotification(int a, DSIListener l) { synchronized (subs) { ArrayList s = (ArrayList) subs.get(new Integer(a)); if (s != null) s.remove(l); } }
    private void now(int[] a) {
        for (int k = 0; k < a.length; k++) { final int at = a[k]; post(new Runnable() { public void run() { Object[] w; synchronized (subs) { ArrayList s = (ArrayList) subs.get(new Integer(at)); w = s == null ? new Object[0] : s.toArray(); } update(at, w); } }); }
    }
    private void status(final int which, final int s) {
        post(new Runnable() { public void run() {
            try {
                ServiceReference[] r = ctx == null ? null : ctx.getServiceReferences("org.dsi.ifc.base.DSIListener", null);
                for (int k = 0; r != null && k < r.length; k++) {
                    if (!"org.dsi.ifc.radio.DSIDABTunerListener".equals(r[k].getProperty("DEVICE_NAME")) || !new Integer(0).equals(r[k].getProperty("DEVICE_INSTANCE"))) continue;
                    Object o = ctx.getService(r[k]); if (o instanceof DSIDABTunerListener) answer((DSIDABTunerListener) o, which, s); ctx.ungetService(r[k]);
                }
            } catch (Exception e) { log("status: " + e); }
        } });
    }
    static void answer(DSIDABTunerListener l, int which, int s) {
        if (which == SELECT) l.selectServiceStatus(s); else if (which == SEEK) l.seekServiceStatus(s); else if (which == TUNE) l.tuneEnsembleStatus(s); else if (which == PREPARE) l.prepareTuningStatus(s); else l.forceLMUpdateStatus(s);
    }
    private static EnsembleInfo info(Ens e) { return e == null ? new EnsembleInfo() : new EnsembleInfo(e.id, e.ecc, e.name, e.name, block(e.khz), e.khz, false, true); }
    private static ServiceInfo info(Stn s) { return s == null ? new ServiceInfo() : new ServiceInfo(s.e.id, s.e.ecc, s.sid, s.name, s.name, new byte[] {10}, false, false); }
    private static FrequencyInfo freq(Ens e) { return e == null ? new FrequencyInfo() : new FrequencyInfo(e.khz, block(e.khz)); }

    /** One attribute's present value, told to these listeners. The value is taken under the lock, the listeners are called without it. */
    private void update(int a, Object[] w) {
        Object v = null; int n = 0;
        synchronized (this) {
            Ens e = on != null ? on : all.isEmpty() ? null : (Ens) all.get(0); Stn s = stn;
            switch (a) {
                case ATTR_SELECTEDENSEMBLE: v = info(e); break;
                case ATTR_SELECTEDSERVICE: v = info(s); break;
                case ATTR_SELECTEDCOMPONENT: v = s == null ? new ComponentInfo() : new ComponentInfo(s.e.id, s.e.ecc, s.sid, 0, s.name, s.name, true, true); break;
                case ATTR_SELECTEDFREQUENCY: v = freq(e); break;
                case ATTR_ENSEMBLELIST: { EnsembleInfo[] i = new EnsembleInfo[all.size()]; for (int k = 0; k < i.length; k++) i[k] = info((Ens) all.get(k)); v = i; break; }
                case ATTR_SERVICELIST: { ArrayList l = every(); ServiceInfo[] i = new ServiceInfo[l.size()]; for (int k = 0; k < i.length; k++) i[k] = info((Stn) l.get(k)); v = i; break; }
                case ATTR_FREQUENCYLIST: { FrequencyInfo[] i = new FrequencyInfo[all.size()]; for (int k = 0; k < i.length; k++) i[k] = freq((Ens) all.get(k)); v = i; break; }
                case ATTR_RADIOTEXT: v = s == null ? new DABRadioText() : new DABRadioText(s.e.id, s.e.ecc, (int) s.sid, 0, ""); break;   // not decoded yet
                case ATTR_SYNCSTATUS: n = sync ? SYNCSTATUS_MUTE_OFF : SYNCSTATUS_SYNC_LOST; break;
                case ATTR_QUALITY: n = sync ? 100 : 0; break;
                case ATTR_LINKINGUSAGESTATUS: n = linking; break;
                case ATTR_AUDIOSTATUS: v = s == null ? new AudioStatus() : new AudioStatus(s.sid, 0, 1, 1, stereo ? 1 : 4, 2, s.kbps, 1, 0, rate); break;
                default: break;
            }
        }
        for (int k = 0; k < w.length; k++) try { give((DSIDABTunerListener) w[k], a, v, n); } catch (Throwable t) { log("update " + a + ": " + t); }
    }
    private static void give(DSIDABTunerListener l, int a, Object v, int n) {
        switch (a) {
            case ATTR_SELECTEDENSEMBLE: l.updateSelectedEnsemble((EnsembleInfo) v, 1); break;
            case ATTR_SELECTEDSERVICE: l.updateSelectedService((ServiceInfo) v, 1); break;
            case ATTR_SELECTEDCOMPONENT: l.updateSelectedComponent((ComponentInfo) v, 1); break;
            case ATTR_SELECTEDFREQUENCY: l.updateSelectedFrequency((FrequencyInfo) v, 1); break;
            case ATTR_ENSEMBLELIST: l.updateEnsembleList((EnsembleInfo[]) v, 1); break;
            case ATTR_SERVICELIST: l.updateServiceList((ServiceInfo[]) v, 1); break;
            case ATTR_COMPONENTLIST: l.updateComponentList(new ComponentInfo[0], 1); break;
            case ATTR_DATASERVICELIST: l.updateDataServiceList(new DataServiceInfo[0], 1); break;
            case ATTR_FREQUENCYLIST: l.updateFrequencyList((FrequencyInfo[]) v, 1); break;
            case ATTR_RADIOTEXT: l.updateRadioText((DABRadioText) v, 1); break;
            case ATTR_SYNCSTATUS: l.updateSyncStatus(n, 1); break;
            case ATTR_QUALITY: l.updateQuality((short) n, 1); break;
            case ATTR_DRCSWITCHSTATUS: l.updateDRCSwitchStatus(false, 1); break;
            case ATTR_LINKINGSWITCHSTATUS: l.updateLinkingSwitchStatus(LINKINGMODE_OFF, 1); break;
            case ATTR_FREQUENCYTABLESWITCHSTATUS: l.updateFrequencyTableSwitchStatus(FREQUENCYTABLE_AUTO_LBAND_OFF, 1); break;
            case ATTR_LINKINGSTATUS: l.updateLinkingStatus(LINKINGSTATUS_OFF, 1); break;
            case ATTR_LINKINGUSAGESTATUS: l.updateLinkingUsageStatus(n, 1); break;
            case ATTR_AUDIOSTATUS: l.updateAudioStatus((AudioStatus) v, 1); break;
            case ATTR_DETECTEDDEVICE: l.updateDetectedDevice(3, 1); break;
            case ATTR_AVAILABILITY: l.updateAvailability(2, 1); break;
            case ATTR_QUALITYINFO: l.updateQualityInfo("", 1); break;
            case ATTR_SLIDESHOWINFO: l.updateSlideShowInfo(new DABSlideShowInfo(), 1); break;
            case ATTR_RADIOTEXTPLUSINFO: l.updateRadioTextPlusInfo(new DABRadioTextPlusInfo(), 1); break;
            case ATTR_EPGMODE: l.updateEPGMode(EPGMODE_OFF, 1); break;
            default: break;                               // programme guide, profiles: nothing to tell
        }
    }
}
