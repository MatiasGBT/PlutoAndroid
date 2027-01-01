package io.github.matiasgbt.plutoandroid;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.os.Process;
import android.util.Log;
import android.widget.Toast;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

/**
 * Saves the progress and the settings of the player in a file, or brings them back. Android deletes
 * both when the app is uninstalled. The player chooses the file in the picker of the system, which is
 * the only part that needs Java, and needs no permission.
 *
 * It runs in a process of its own: to bring data back, the one of the game has to end first.
 */
public class DataActivity extends Activity {
    static final String SAVE = "save", SETTINGS = "settings.txt", MARK = "hades-port.txt";
    static final long LARGEST = 256L << 20;
    static final int CHOOSE = 1;

    private boolean importing, spanish;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        importing = getIntent().getBooleanExtra("import", false);
        spanish = getIntent().getBooleanExtra("spanish", false);
        if (state != null) return;  // the picker is already open
        Intent intent = new Intent(importing ? Intent.ACTION_OPEN_DOCUMENT : Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        if (importing) {
            intent.setType("*/*");
            // Some file apps do not know what a zip is.
            intent.putExtra(Intent.EXTRA_MIME_TYPES, new String[] {"application/zip", "application/x-zip-compressed",
                                                                    "application/octet-stream"});
        } else {
            intent.setType("application/zip");
            String day = new SimpleDateFormat("yyyy-MM-dd HH.mm", Locale.ROOT).format(new Date());
            intent.putExtra(Intent.EXTRA_TITLE, "Hades " + day + ".zip");
        }
        try {
            startActivityForResult(intent, CHOOSE);
        } catch (RuntimeException e) {
            fail(e);
        }
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (result != RESULT_OK || data == null || data.getData() == null) {
            finish();
            return;
        }
        Uri file = data.getData();
        try {
            if (importing) {
                read(file);
                confirm();
            } else {
                write(file);
                say(spanish ? "Datos exportados" : "Data exported");
                finish();
            }
        } catch (IOException | RuntimeException e) {
            fail(e);
        }
    }

    private void write(Uri file) throws IOException {
        // What the game confirmed last. If it was stopped half way through replacing it, it is in next.
        File next = new File(getFilesDir(), SAVE + "/next");
        File saved = next.isDirectory() ? next : new File(getFilesDir(), SAVE + "/committed");
        if (!saved.isDirectory()) throw new IOException("there is nothing saved");
        try (OutputStream out = getContentResolver().openOutputStream(file, "wt");
             ZipOutputStream zip = new ZipOutputStream(out)) {
            zip.putNextEntry(new ZipEntry(MARK));
            zip.write("1\n".getBytes());
            zip.closeEntry();
            add(zip, saved, SAVE);
            File settings = new File(getFilesDir(), SETTINGS);
            if (settings.isFile()) add(zip, settings, SETTINGS);
        }
    }

    private static void add(ZipOutputStream zip, File file, String name) throws IOException {
        if (file.isDirectory()) {
            zip.putNextEntry(new ZipEntry(name + "/"));
            zip.closeEntry();
            File[] files = file.listFiles();
            if (files == null) throw new IOException("cannot list " + name);
            for (File inside : files) add(zip, inside, name + "/" + inside.getName());
            return;
        }
        zip.putNextEntry(new ZipEntry(name));
        try (InputStream in = new FileInputStream(file)) {
            copy(in, zip, LARGEST);
        }
        zip.closeEntry();
    }

    private static long copy(InputStream in, OutputStream out, long most) throws IOException {
        byte[] block = new byte[1 << 16];
        long done = 0;
        for (int n; (n = in.read(block)) > 0; out.write(block, 0, n))
            if ((done += n) > most) throw new IOException("too large");
        return done;
    }

    private File incoming() {
        return new File(getFilesDir(), "import");
    }

    /** Leaves it aside, complete, before touching what there is. */
    private void read(Uri file) throws IOException {
        File folder = incoming();
        delete(folder);
        File root = folder.getCanonicalFile();
        boolean marked = false, saved = false;
        long left = LARGEST;
        try (InputStream in = getContentResolver().openInputStream(file); ZipInputStream zip = new ZipInputStream(in)) {
            for (ZipEntry entry; (entry = zip.getNextEntry()) != null; ) {
                String name = entry.getName();
                if (name.equals(MARK)) marked = true;
                boolean ofSave = name.startsWith(SAVE + "/");
                if (!ofSave && !name.equals(SETTINGS)) continue;
                File target = new File(folder, name).getCanonicalFile();
                if (!target.getPath().startsWith(root.getPath() + "/")) throw new IOException("a name out of place");
                File parent = entry.isDirectory() ? target : target.getParentFile();
                if (!parent.isDirectory() && !parent.mkdirs()) throw new IOException("cannot make " + name);
                if (entry.isDirectory()) continue;
                try (FileOutputStream out = new FileOutputStream(target)) {
                    left -= copy(zip, out, left);
                    out.getFD().sync();
                }
                saved |= ofSave;
            }
        }
        if (!marked || !saved) throw new IOException("not a file of this app");
    }

    private void confirm() {
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(spanish ? "¿Importar los datos?" : "Import the data?")
                .setMessage(spanish ? "Las partidas y los ajustes de este teléfono se reemplazan por los del archivo, y el juego vuelve a empezar."
                                    : "The saves and settings on this phone are replaced by those in the file, and the game restarts.")
                .setPositiveButton(spanish ? "Importar" : "Import", (dialog, button) -> replace())
                .setNegativeButton(spanish ? "Cancelar" : "Cancel", (dialog, button) -> cancel())
                .setOnCancelListener(dialog -> cancel())
                .show();
    }

    private void cancel() {
        delete(incoming());
        finish();
    }

    private void replace() {
        // The game keeps its progress in memory, and would write it over the new one.
        int game = getIntent().getIntExtra("process", 0);
        if (game > 0) Process.killProcess(game);
        File files = getFilesDir(), save = new File(files, SAVE), old = new File(files, SAVE + ".old");
        try {
            for (int i = 0; game > 0 && new File("/proc/" + game).exists(); i++) {
                if (i == 100) throw new IOException("the game does not end");
                Thread.sleep(20);
            }
            // What there was stays in save.old until the next import.
            delete(old);
            if (save.exists() && !save.renameTo(old)) throw new IOException("cannot move the current save");
            if (!save.mkdirs() || !new File(incoming(), SAVE).renameTo(new File(save, "committed"))) {
                delete(save);
                old.renameTo(save);
                throw new IOException("cannot move the new save");
            }
            File settings = new File(incoming(), SETTINGS);
            if (settings.isFile() && !settings.renameTo(new File(files, SETTINGS))) Log.w("plutoandroid", "data: the settings stay");
            delete(incoming());
            say(spanish ? "Datos importados" : "Data imported");
        } catch (IOException | InterruptedException | RuntimeException e) {
            fail(e);
        }
        startActivity(Intent.makeRestartActivityTask(getPackageManager().getLaunchIntentForPackage(getPackageName()).getComponent()));
        finish();
    }

    private static void delete(File file) {
        File[] files = file.listFiles();
        if (files != null) for (File inside : files) delete(inside);
        file.delete();
    }

    private void say(String text) {
        Toast.makeText(getApplicationContext(), text, Toast.LENGTH_LONG).show();
    }

    private void fail(Exception e) {
        Log.e("plutoandroid", "data: " + e);
        delete(incoming());
        say(importing ? (spanish ? "No se pudo importar: el archivo no sirve o no se puede leer" : "Import failed: the file is not valid or cannot be read")
                      : (spanish ? "No se pudieron exportar los datos" : "The data could not be exported"));
        finish();
    }
}
