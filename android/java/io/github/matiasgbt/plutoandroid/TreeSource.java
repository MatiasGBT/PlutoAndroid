package io.github.matiasgbt.plutoandroid;

import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;

import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;

import io.github.matiasgbt.plutoandroid.convert.Source;

/** A folder chosen in the picker of Android. */
final class TreeSource implements Source {
    private static final String[] COLUMNS = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE,
                                             Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED};
    private final ContentResolver resolver;
    private final Uri tree;

    TreeSource(ContentResolver resolver, Uri tree) {
        this.resolver = resolver;
        this.tree = tree;
    }

    @Override public Node root() {
        return new Node(DocumentsContract.getTreeDocumentId(tree), "", true, 0, 0);
    }

    @Override public List<Node> list(Node folder) throws IOException {
        List<Node> out = new ArrayList<>();
        try (Cursor all = resolver.query(DocumentsContract.buildChildDocumentsUriUsingTree(tree, folder.id), COLUMNS, null, null, null)) {
            if (all == null) throw new IOException("the folder cannot be read");
            while (all.moveToNext())
                out.add(new Node(all.getString(0), all.getString(1), Document.MIME_TYPE_DIR.equals(all.getString(2)), all.getLong(3), all.getLong(4)));
        } catch (RuntimeException e) {  // it was deleted, or the permission was taken away
            throw new IOException(e.toString());
        }
        return out;
    }

    @Override public InputStream open(Node file) throws IOException {
        try {
            InputStream in = resolver.openInputStream(uri(file));
            if (in != null) return in;
        } catch (RuntimeException e) {
            throw new IOException(e.toString());
        }
        throw new IOException(file.name + " cannot be read");
    }

    @Override public void delete(Node node) throws IOException {
        try {
            if (DocumentsContract.deleteDocument(resolver, uri(node))) return;
        } catch (RuntimeException e) {
            throw new IOException(e.toString());
        }
        throw new IOException(node.name + " cannot be deleted");
    }

    private Uri uri(Node node) {
        return DocumentsContract.buildDocumentUriUsingTree(tree, node.id);
    }
}
