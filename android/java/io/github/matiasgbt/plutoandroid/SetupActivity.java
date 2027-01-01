package io.github.matiasgbt.plutoandroid;

import android.Manifest;
import android.app.Activity;
import android.app.NotificationManager;
import android.content.ComponentName;
import android.content.Intent;
import android.content.UriPermission;
import android.graphics.Color;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.DocumentsContract;
import android.util.Log;
import android.view.Gravity;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.IOException;

import io.github.matiasgbt.plutoandroid.convert.Installer;
import io.github.matiasgbt.plutoandroid.convert.Problem;

/**
 * Opened instead of the game when there is no game: asks for the folder with the extracted one, shows how
 * its preparation goes, and at the end offers to delete that folder. InstallService does the work.
 */
public class SetupActivity extends Activity {
    private static final int CHOOSE = 1;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable again = this::refresh;
    private boolean spanish, cleaning;
    private TextView title, text;
    private ProgressBar bar;
    private LinearLayout buttons;
    private String shown = "";  // what the buttons are for: they are made again only when it changes

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        spanish = InstallService.spanish();  // the game chooses its language later, so this one is that of the phone
        int margin = dp(24);
        title = new TextView(this);
        title.setTextSize(24);
        title.setTextColor(Color.WHITE);
        text = new TextView(this);
        text.setTextSize(16);
        text.setTextColor(Color.LTGRAY);
        text.setPadding(0, dp(12), 0, dp(12));
        bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        buttons = new LinearLayout(this);
        buttons.setGravity(Gravity.END);
        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setPadding(margin * 2, margin, margin * 2, margin);
        for (android.view.View view : new android.view.View[] {title, text, bar, buttons})
            column.addView(view, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        ScrollView all = new ScrollView(this);
        all.setFillViewport(true);
        all.addView(column);
        all.setBackgroundColor(Color.BLACK);
        setContentView(all);
    }

    @Override
    protected void onResume() {
        super.onResume();
        refresh();
    }

    @Override
    protected void onPause() {
        super.onPause();
        handler.removeCallbacks(again);
    }

    private int dp(int n) {
        return Math.round(n * getResources().getDisplayMetrics().density);
    }

    private String t(String es, String en) {
        return spanish ? es : en;
    }

    private void refresh() {
        handler.removeCallbacks(again);
        boolean working = InstallService.state == InstallService.State.WORKING;
        if (working || cleaning) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        bar.setVisibility(working || cleaning ? android.view.View.VISIBLE : android.view.View.GONE);
        if (cleaning) {
            bar.setIndeterminate(true);
            show("cleaning", t("Borrando la carpeta original", "Deleting the original folder"), "");
        } else if (working) {
            bar.setIndeterminate(InstallService.all == 0);
            bar.setProgress(InstallService.percent());
            String more = InstallService.all == 0 ? "" : InstallService.percent() + " %\n\n";
            if (show("working", InstallService.title(), more + t(
                    "Puede tardar varios minutos. Podés apagar la pantalla o usar otra app: sigue igual. Si se interrumpe, después continúa donde quedó.",
                    "It can take several minutes. You can turn the screen off or use another app: it goes on. If it is interrupted, it continues later where it was.")))
                button(t("Detener", "Stop"), InstallService::cancel);
            handler.postDelayed(again, 500);
        } else {
            showInstaller();
        }
    }

    private void showInstaller() {
        Installer installer;
        try {
            installer = InstallService.installer(this);
        } catch (IOException e) {
            Log.e("plutoandroid", "setup: " + e);
            if (show("broken", t("No se pudo preparar el juego", "The game could not be prepared"), e.toString()))
                button(t("Cerrar", "Close"), this::finish);
            return;
        }
        Problem problem = InstallService.problem;
        if (installer.canClean()) {
            if (show("ready", t("El juego está listo", "The game is ready"), t(
                    "Ya se copió, se revisó y se convirtió. La carpeta de donde salió no hace más falta, y ocupa unos 4 GB. ¿Querés borrarla?\n\n"
                    + "Se borran los archivos del juego (exefs, romfs y control). Cualquier otra cosa que haya en la carpeta queda. No se puede deshacer: "
                    + "si después desinstalás la app, vas a necesitar otra copia.",
                    "It was copied, checked and converted. The folder it came from is not needed any more, and takes about 4 GB. Do you want to delete it?\n\n"
                    + "The files of the game are deleted (exefs, romfs and control). Anything else in the folder stays. It cannot be undone: "
                    + "if you uninstall the app later, you will need another copy."))) {
                button(t("Borrar la carpeta", "Delete the folder"), () -> clean(installer));
                button(t("Conservarla", "Keep it"), () -> {
                    installer.forgetSource();
                    release(null);
                    play();
                });
            }
        } else if (installer.isReady()) {
            play();
        } else if (problem != null && problem.kind != Problem.Kind.CANCELLED) {
            if (show("problem", t("No se pudo preparar el juego", "The game could not be prepared"), explain(problem))) {
                button(t("Reintentar", "Try again"), this::start);
                if (!installer.isCopied()) button(t("Elegir otra carpeta", "Choose another folder"), this::choose);
                button(t("Cerrar", "Close"), this::finish);
            }
        } else if (installer.isCopied() || InstallService.chosen(this) != null) {
            if (show("paused", t("La preparación no terminó", "The preparation did not finish"),
                     t("Continúa donde quedó.", "It continues where it was."))) {
                button(t("Continuar", "Continue"), this::start);
                if (!installer.isCopied()) button(t("Elegir otra carpeta", "Choose another folder"), this::choose);
                button(t("Cerrar", "Close"), this::finish);
            }
        } else if (show("start", t("Falta el juego", "The game is missing"), t(
                "Esta app no trae el juego. Necesita el tuyo, ya extraído y con su actualización (versión 1.0.38233): una carpeta con exefs y romfs adentro. "
                + "Los archivos .nsp y .xci están cifrados y no sirven.\n\n"
                + "Copiá esa carpeta al teléfono y elegila acá. La app la copia, la revisa y la convierte, una sola vez. Hacen falta unos 5 GB libres además de la carpeta.\n\n"
                + "Android no deja elegir la carpeta Descargas: elegí la del juego, adentro de ella.",
                "This app does not bring the game. It needs yours, already extracted and with its update (version 1.0.38233): a folder with exefs and romfs in it. "
                + ".nsp and .xci files are encrypted, and are of no use.\n\n"
                + "Copy that folder to the phone and choose it here. The app copies it, checks it and converts it, only once. It needs about 5 GB free besides the folder.\n\n"
                + "Android does not allow choosing the Download folder: choose that of the game, inside it."))) {
            button(t("Elegir la carpeta", "Choose the folder"), this::choose);
            button(t("Cerrar", "Close"), this::finish);
        }
    }

    private String explain(Problem problem) {
        switch (problem.kind) {
            case NOT_FOUND: return t("En esa carpeta no está el juego extraído. Falta: ", "The extracted game is not in that folder. Missing: ") + problem.detail;
            case SEVERAL: return t("En esa carpeta hay más de un juego extraído. Elegí la carpeta de uno solo, con la actualización ya aplicada.",
                                   "There is more than one extracted game in that folder. Choose the folder of only one, with the update already applied.");
            case ENCRYPTED: return t("Esa carpeta tiene archivos .nsp o .xci, que están cifrados. Hace falta el juego ya extraído: exefs y romfs.",
                                     "That folder has .nsp or .xci files, which are encrypted. The game has to be already extracted: exefs and romfs.");
            case VERSION: return t("No es la versión 1.0.38233. Si es el juego sin su actualización, hay que extraerlo de nuevo con ella.",
                                   "It is not version 1.0.38233. If it is the game without its update, extract it again with it.");
            case INCOMPLETE: return t("Al juego le faltan archivos: ", "The game has files missing: ") + problem.number + ".\n\n"
                    + t("Volvé a copiarlo o a extraerlo, con su actualización.", "Copy it or extract it again, with its update.");
            case DAMAGED: return t("Este archivo está dañado o cambiado:\n", "This file is damaged or changed:\n") + problem.detail + "\n\n"
                    + t("Volvé a copiarlo o a extraerlo.", "Copy it or extract it again.");
            case SPACE: return t("Falta espacio en el teléfono. Hay que liberar otros ", "There is not enough space on the phone. Free another ") + problem.number + " MB.";
            default: return problem.detail;
        }
    }

    /** Returns whether the screen changed, and it needs its buttons. */
    private boolean show(String screen, String title, String text) {
        this.title.setText(title);
        this.text.setText(text);
        if (shown.equals(screen)) return false;
        shown = screen;
        buttons.removeAllViews();
        return true;
    }

    private void button(String label, Runnable action) {
        Button button = new Button(this, null, android.R.attr.borderlessButtonStyle);
        button.setText(label);
        button.setAllCaps(false);
        button.setTextColor(Color.rgb(0xF0, 0xB0, 0x50));
        button.setOnClickListener(view -> action.run());
        buttons.addView(button);
    }

    private void choose() {
        try {
            startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                    | Intent.FLAG_GRANT_WRITE_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION)
                    .putExtra(DocumentsContract.EXTRA_INITIAL_URI, DocumentsContract.buildDocumentUri(
                            "com.android.externalstorage.documents", "primary:Download")), CHOOSE);  // the most likely place
        } catch (RuntimeException e) {
            say(t("No se pudo abrir el selector de carpetas", "The folder picker could not be opened"));
        }
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request != CHOOSE || result != RESULT_OK || data == null || data.getData() == null) return;
        Uri folder = data.getData();
        try {
            // It has to last until the end, also if the app is closed; writing is only to delete it if the player wants.
            getContentResolver().takePersistableUriPermission(folder, Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
        } catch (SecurityException e) {
            say(t("Android no dio permiso para esa carpeta", "Android gave no permission for that folder"));
            return;
        }
        release(folder);
        if (Build.VERSION.SDK_INT >= 33) requestPermissions(new String[] {Manifest.permission.POST_NOTIFICATIONS}, 0);  // to say that it ended
        start();
    }

    /** Lets go of the folders chosen before, except that one. */
    private void release(Uri except) {
        for (UriPermission old : getContentResolver().getPersistedUriPermissions())
            if (!old.getUri().equals(except)) getContentResolver().releasePersistableUriPermission(old.getUri(),
                    Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
    }

    private void start() {
        InstallService.start(this);
        refresh();
    }

    private void clean(Installer installer) {
        Uri folder = InstallService.chosen(this);
        cleaning = true;
        refresh();
        new Thread(() -> {
            String end;
            try {
                if (folder == null) throw new IOException("there is no permission for the folder");
                int others = installer.clean(new TreeSource(getContentResolver(), folder));
                end = others == 0 ? t("Se borró la carpeta original", "The original folder was deleted")
                        : t("Se borró el juego. Quedaron otros archivos: ", "The game was deleted. Other files stayed: ") + others;
            } catch (IOException e) {
                Log.w("plutoandroid", "setup: " + e);
                installer.forgetSource();  // not to ask every time
                end = t("No se pudo borrar todo. Podés borrar la carpeta desde la app de archivos.",
                        "Not everything could be deleted. You can delete the folder in the files app.");
            }
            String message = end;
            handler.post(() -> {
                cleaning = false;
                say(message);
                release(null);
                play();
            });
        }).start();
    }

    private void say(String text) {
        Toast.makeText(getApplicationContext(), text, Toast.LENGTH_LONG).show();
    }

    private void play() {
        getSystemService(NotificationManager.class).cancel(2);
        InstallService.state = InstallService.State.IDLE;
        ComponentName game = getPackageManager().getLaunchIntentForPackage(getPackageName()).getComponent();
        startActivity(Intent.makeRestartActivityTask(game));
        finish();
    }
}
