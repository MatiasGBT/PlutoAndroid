package io.github.matiasgbt.plutoandroid;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.UriPermission;
import android.hardware.display.DisplayManager;
import android.net.Uri;
import android.os.IBinder;
import android.os.PowerManager;
import android.os.SystemClock;
import android.util.Log;
import android.view.Display;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;

import io.github.matiasgbt.plutoandroid.convert.Installer;
import io.github.matiasgbt.plutoandroid.convert.Problem;
import io.github.matiasgbt.plutoandroid.convert.Recompiler;

/** Copies and converts the game. It is a service so that it goes on with the screen off, or with another app open. */
public class InstallService extends Service {
    static final String LOG = "setup.txt";  // for LogActivity
    private static final String CHANNEL = "setup";

    enum State { IDLE, WORKING, READY, FAILED }

    // For SetupActivity, which is in the same process and looks at them now and then.
    static volatile State state = State.IDLE;
    static volatile Installer.Step step = Installer.Step.SEARCH;
    static volatile long done, all;
    static volatile Problem problem;
    private static volatile boolean cancelled;
    private static final long[] times = new long[Installer.Step.values().length];  // of each step, in milliseconds
    private static long since;

    static void start(Context context) {
        state = State.WORKING;
        step = Installer.Step.SEARCH;
        done = all = 0;
        problem = null;
        cancelled = false;
        Arrays.fill(times, 0);
        since = SystemClock.elapsedRealtime();
        context.startForegroundService(new Intent(context, InstallService.class));
    }

    static void cancel() {
        cancelled = true;
    }

    /** Outside of getFilesDir(), which has the saves. android/app.cpp looks for it there. */
    static File home(Context context) {
        return new File(context.getDataDir(), "game");
    }

    static Installer installer(Context context) throws IOException {
        try (InputStream list = context.getAssets().open("known_files.txt")) {
            return new Installer(home(context), list, new Installer.Listener() {
                private int shown = -1;

                @Override public void progress(Installer.Step now, long bytes, long total) {
                    if (now != step) endStep();
                    step = now;
                    done = bytes;
                    all = total;
                    int percent = percent();
                    if (percent == shown) return;
                    shown = percent;
                    if (context instanceof InstallService) ((InstallService) context).show();
                }

                @Override public boolean cancelled() {
                    return cancelled;
                }
            });
        }
    }

    private static void endStep() {
        long now = SystemClock.elapsedRealtime();
        times[step.ordinal()] += now - since;
        since = now;
    }

    static int percent() {
        return all > 0 ? (int) (100 * done / all) : 0;
    }

    /** The folder the player chose, or null. */
    static Uri chosen(Context context) {
        List<UriPermission> all = context.getContentResolver().getPersistedUriPermissions();
        return all.isEmpty() ? null : all.get(0).getUri();
    }

    static boolean spanish() {
        return Locale.getDefault().getLanguage().equals("es");
    }

    static String title() {
        boolean spanish = spanish();
        switch (step) {
            case SEARCH: return spanish ? "Buscando el juego" : "Looking for the game";
            case COPY: return spanish ? "Copiando y revisando el juego" : "Copying and checking the game";
            case PROGRAM: return spanish ? "Convirtiendo el programa" : "Converting the program";
            case INTERFACE: return spanish ? "Adaptando la interfaz" : "Adapting the interface";
            default: return spanish ? "Convirtiendo las texturas" : "Converting the textures";
        }
    }

    @Override public IBinder onBind(Intent intent) {
        return null;
    }

    @Override public int onStartCommand(Intent intent, int flags, int id) {
        getSystemService(NotificationManager.class).createNotificationChannel(new NotificationChannel(
                CHANNEL, spanish() ? "Preparación del juego" : "Preparing the game", NotificationManager.IMPORTANCE_LOW));
        startForeground(1, notification(title(), true));
        new Thread(this::work).start();
        return START_NOT_STICKY;  // if Android ends it, the player goes on from the app
    }

    private void work() {
        PowerManager.WakeLock awake = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "plutoandroid:setup");
        awake.acquire(3 * 60 * 60 * 1000L);
        State end = State.FAILED;
        long start = System.currentTimeMillis();
        StringBuilder log = new StringBuilder();
        try {
            Uri folder = chosen(this);
            // The size of the panel, which does not depend on how the phone is held.
            Display.Mode screen = getSystemService(DisplayManager.class).getDisplay(Display.DEFAULT_DISPLAY).getMode();
            int width = Recompiler.widthFor(screen.getPhysicalWidth(), screen.getPhysicalHeight());
            boolean original = Textures.readsOriginal();
            log.append("width ").append(width).append(original ? ", original textures\n" : ", ASTC textures\n");
            Installer installer = installer(this);
            // What was copied to be converted has to be converted, whatever the phone reads.
            boolean convert = !original || new File(home(this), "original").exists();
            installer.run(folder == null ? null : new TreeSource(getContentResolver(), folder), width, asset("hud.lua"), convert ? new Textures() : null);
            end = State.READY;
        } catch (Problem e) {
            problem = e;
        } catch (IOException | RuntimeException e) {
            problem = Problem.of(e);
        } finally {
            awake.release();
        }
        endStep();
        for (Installer.Step one : Installer.Step.values())
            log.append(one).append(' ').append(times[one.ordinal()] / 1000).append(" s\n");
        log.append(end).append(problem == null ? "" : ", in " + step + ": " + problem.getMessage()).append(", after ")
           .append((System.currentTimeMillis() - start) / 1000).append(" s\n");
        Log.i("plutoandroid", "setup: " + log);
        try {
            Files.write(new File(getFilesDir(), LOG).toPath(), log.toString().getBytes(StandardCharsets.UTF_8));
        } catch (IOException e) {
            Log.w("plutoandroid", "setup: " + e);
        }
        state = end;
        stopForeground(STOP_FOREGROUND_REMOVE);
        if (problem == null || problem.kind != Problem.Kind.CANCELLED) {
            boolean spanish = spanish();
            getSystemService(NotificationManager.class).notify(2, notification(
                    end == State.READY ? (spanish ? "El juego está listo" : "The game is ready")
                                       : (spanish ? "No se pudo preparar el juego" : "The game could not be prepared"), false));
        }
        stopSelf();
    }

    private byte[] asset(String name) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] block = new byte[1 << 14];
        try (InputStream in = getAssets().open(name)) {
            for (int n; (n = in.read(block)) > 0; ) out.write(block, 0, n);
        }
        return out.toByteArray();
    }

    private void show() {
        getSystemService(NotificationManager.class).notify(1, notification(title(), true));
    }

    private Notification notification(String title, boolean working) {
        PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, SetupActivity.class), PendingIntent.FLAG_IMMUTABLE);
        Notification.Builder out = new Notification.Builder(this, CHANNEL).setContentTitle(title).setContentIntent(open)
                .setSmallIcon(working ? android.R.drawable.stat_sys_download : android.R.drawable.stat_sys_download_done)
                .setOngoing(working).setAutoCancel(!working).setOnlyAlertOnce(true);
        if (working) out.setProgress(100, percent(), all == 0);
        return out.build();
    }
}
