package io.github.matiasgbt.plutoandroid;

import android.database.Cursor;
import android.database.MatrixCursor;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract.Document;
import android.provider.DocumentsContract.Root;
import android.provider.DocumentsProvider;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;

/**
 * Shows the saves in the files app of Android, to look at them and copy them. They cannot be changed
 * from there: the game keeps its own copy while it is open, and would write it over. DataActivity brings
 * saves back.
 *
 * A document is named by its path: SAVES or BEFORE, and what follows inside that folder.
 */
public class SavesProvider extends DocumentsProvider {
    private static final String TOP = "top", SAVES = "saves", BEFORE = "before";
    private static final String[] ROOT = {Root.COLUMN_ROOT_ID, Root.COLUMN_DOCUMENT_ID, Root.COLUMN_TITLE, Root.COLUMN_SUMMARY,
                                          Root.COLUMN_FLAGS, Root.COLUMN_ICON};
    private static final String[] DOCUMENT = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE,
                                              Document.COLUMN_FLAGS, Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED};

    @Override public boolean onCreate() {
        return true;
    }

    @Override public Cursor queryRoots(String[] columns) {
        MatrixCursor out = new MatrixCursor(columns == null ? ROOT : columns);
        out.newRow().add(Root.COLUMN_ROOT_ID, TOP).add(Root.COLUMN_DOCUMENT_ID, TOP).add(Root.COLUMN_TITLE, "Hades")
                .add(Root.COLUMN_SUMMARY, name(SAVES)).add(Root.COLUMN_FLAGS, Root.FLAG_LOCAL_ONLY | Root.FLAG_SUPPORTS_IS_CHILD)
                .add(Root.COLUMN_ICON, getContext().getApplicationInfo().icon);
        return out;
    }

    @Override public Cursor queryDocument(String id, String[] columns) throws FileNotFoundException {
        MatrixCursor out = new MatrixCursor(columns == null ? DOCUMENT : columns);
        add(out, id);
        return out;
    }

    @Override public Cursor queryChildDocuments(String id, String[] columns, String order) throws FileNotFoundException {
        MatrixCursor out = new MatrixCursor(columns == null ? DOCUMENT : columns);
        if (id.equals(TOP)) {
            for (String place : new String[] {SAVES, BEFORE}) if (folder(place).isDirectory()) add(out, place);
            return out;
        }
        String[] names = file(id).list();
        if (names == null) throw new FileNotFoundException(id);
        for (String name : names) {
            try {
                add(out, id + "/" + name);
            } catch (FileNotFoundException e) {
                // The game replaced its saves meanwhile.
            }
        }
        return out;
    }

    @Override public boolean isChildDocument(String parent, String id) {
        return parent.equals(TOP) || id.startsWith(parent + "/");
    }

    @Override public ParcelFileDescriptor openDocument(String id, String mode, CancellationSignal signal) throws FileNotFoundException {
        if (!mode.equals("r")) throw new FileNotFoundException("the saves are only to be read");
        File file = id.equals(TOP) ? null : file(id);
        if (file == null || !file.isFile()) throw new FileNotFoundException(id);
        return ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY);
    }

    private void add(MatrixCursor out, String id) throws FileNotFoundException {
        File file = id.equals(TOP) ? null : file(id);
        boolean folder = file == null || file.isDirectory();
        MatrixCursor.RowBuilder row = out.newRow().add(Document.COLUMN_DOCUMENT_ID, id).add(Document.COLUMN_FLAGS, 0)
                .add(Document.COLUMN_DISPLAY_NAME, id.indexOf('/') < 0 ? name(id) : file.getName())
                .add(Document.COLUMN_MIME_TYPE, folder ? Document.MIME_TYPE_DIR : "application/octet-stream");
        if (file != null) row.add(Document.COLUMN_LAST_MODIFIED, file.lastModified());
        if (!folder) row.add(Document.COLUMN_SIZE, file.length());
    }

    private static String name(String place) {
        boolean spanish = InstallService.spanish();
        switch (place) {
            case SAVES: return spanish ? "Partidas" : "Saves";
            case BEFORE: return spanish ? "Antes de importar" : "Before importing";
            default: return "Hades";
        }
    }

    /** What the game confirmed last, or what there was before the last import: see DataActivity. */
    private File folder(String place) throws FileNotFoundException {
        if (!place.equals(SAVES) && !place.equals(BEFORE)) throw new FileNotFoundException(place);
        File save = new File(getContext().getFilesDir(), DataActivity.SAVE + (place.equals(BEFORE) ? ".old" : ""));
        File next = new File(save, "next");  // it was stopped half way through replacing the other
        return next.isDirectory() ? next : new File(save, "committed");
    }

    private File file(String id) throws FileNotFoundException {
        int end = id.indexOf('/');
        File top = folder(end < 0 ? id : id.substring(0, end));
        File file = end < 0 ? top : new File(top, id.substring(end + 1));
        try {
            String inside = file.getCanonicalPath(), all = top.getCanonicalPath();
            if (file.exists() && (inside.equals(all) || inside.startsWith(all + "/"))) return file;
        } catch (IOException e) {
            // Not there either.
        }
        throw new FileNotFoundException(id);
    }
}
