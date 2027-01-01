package io.github.matiasgbt.plutoandroid;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.widget.Toast;

import java.io.File;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/**
 * Saves in a file, which the player chooses, what helps to find a problem: the phone, how the app ended
 * the last times, the settings and the log of the last runs (runtime/src/log_file.cpp).
 *
 * It is opened from the settings of the game, and by holding the icon of the app, without the game. It
 * must not write anything that says who the player is: no accounts, serial numbers or saves.
 */
public class LogActivity extends Activity {
    static final int CHOOSE = 1;

    private boolean spanish;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        spanish = getIntent().getBooleanExtra("spanish", Locale.getDefault().getLanguage().equals("es"));
        if (state != null) return;  // the picker is already open
        String day = new SimpleDateFormat("yyyy-MM-dd HH.mm", Locale.ROOT).format(new Date());
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE)
                .setType("text/plain").putExtra(Intent.EXTRA_TITLE, "Hades log " + day + ".txt");
        try {
            startActivityForResult(intent, CHOOSE);
        } catch (RuntimeException e) {
            fail(e);
        }
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (result == RESULT_OK && data != null && data.getData() != null) {
            try (OutputStream out = getContentResolver().openOutputStream(data.getData(), "wt")) {
                out.write((phone() + ends()).getBytes(StandardCharsets.UTF_8));
                for (String name : new String[] {"settings.txt", InstallService.LOG, "log.2.txt", "log.1.txt", "log.txt"}) {
                    File file = new File(getFilesDir(), name);
                    if (!file.isFile()) continue;
                    out.write(("\n== " + name + "\n").getBytes(StandardCharsets.UTF_8));
                    Files.copy(file.toPath(), out);
                }
                say(spanish ? "Registro guardado" : "Log saved");
            } catch (IOException | RuntimeException e) {
                fail(e);
                return;
            }
        }
        finish();
    }

    private String phone() {
        ActivityManager.MemoryInfo memory = new ActivityManager.MemoryInfo();
        getSystemService(ActivityManager.class).getMemoryInfo(memory);
        String chip = Build.VERSION.SDK_INT >= 31 ? Build.SOC_MANUFACTURER + " " + Build.SOC_MODEL : Build.HARDWARE;
        String app = "?";
        try {
            PackageInfo info = getPackageManager().getPackageInfo(getPackageName(), 0);
            app = info.versionName + ", installed on " + date(info.lastUpdateTime);
        } catch (PackageManager.NameNotFoundException e) {
            Log.w("plutoandroid", "log: " + e);
        }
        return "== phone\n" + Build.MANUFACTURER + " " + Build.MODEL + ", " + chip
                + "\nAndroid " + Build.VERSION.RELEASE + " (" + Build.VERSION.SDK_INT + ")"
                + "\nmemory: " + (memory.totalMem >> 20) + " MiB, " + (memory.availMem >> 20) + " free"
                + "\nspace: " + (getFilesDir().getUsableSpace() >> 20) + " MiB free"
                + "\napp: " + app + "\n";
    }

    /** What the log cannot say: Android ended it, for its memory or because it did not answer. */
    private String ends() {
        if (Build.VERSION.SDK_INT < 30) return "";
        StringBuilder text = new StringBuilder("\n== how the game ended, last one first\n");
        for (ApplicationExitInfo end : getSystemService(ActivityManager.class).getHistoricalProcessExitReasons(null, 0, 16)) {
            if (!end.getProcessName().equals(getPackageName())) continue;  // this one is not the game
            text.append(date(end.getTimestamp())).append(": ").append(reason(end.getReason())).append(", status ")
                    .append(end.getStatus()).append(", ").append(end.getRss() >> 10).append(" MiB");
            if (end.getDescription() != null && !end.getDescription().isEmpty()) text.append(", ").append(end.getDescription());
            text.append('\n');
        }
        return text.toString();
    }

    private static String reason(int reason) {
        switch (reason) {
            case ApplicationExitInfo.REASON_EXIT_SELF: return "closed by itself";
            case ApplicationExitInfo.REASON_SIGNALED: return "ended by a signal";
            case ApplicationExitInfo.REASON_LOW_MEMORY: return "ended by Android, low memory";
            case ApplicationExitInfo.REASON_CRASH: return "crash in Java";
            case ApplicationExitInfo.REASON_CRASH_NATIVE: return "crash";
            case ApplicationExitInfo.REASON_ANR: return "it did not answer";
            case ApplicationExitInfo.REASON_EXCESSIVE_RESOURCE_USAGE: return "ended by Android, too many resources";
            case ApplicationExitInfo.REASON_USER_REQUESTED: return "ended by the user";
            default: return "reason " + reason;
        }
    }

    private static String date(long time) {
        return new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.ROOT).format(new Date(time));
    }

    private void say(String text) {
        Toast.makeText(getApplicationContext(), text, Toast.LENGTH_LONG).show();
    }

    private void fail(Exception e) {
        Log.e("plutoandroid", "log: " + e);
        say(spanish ? "No se pudo guardar el registro" : "The log could not be saved");
        finish();
    }
}
