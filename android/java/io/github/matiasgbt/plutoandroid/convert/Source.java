package io.github.matiasgbt.plutoandroid.convert;

import java.io.IOException;
import java.io.InputStream;
import java.util.List;

/** The folder the player chose. Android gives access to it, but not as files. */
public interface Source {
    final class Node {
        public final String id, name;
        public final boolean folder;
        public final long size, time;

        public Node(String id, String name, boolean folder, long size, long time) {
            this.id = id;
            this.name = name;
            this.folder = folder;
            this.size = size;
            this.time = time;
        }
    }

    Node root() throws IOException;

    List<Node> list(Node folder) throws IOException;

    InputStream open(Node file) throws IOException;

    /** Of a folder, with everything in it. */
    void delete(Node node) throws IOException;
}
