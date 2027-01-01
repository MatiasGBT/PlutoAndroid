package io.github.matiasgbt.plutoandroid.convert;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/** Installer with folders of the PC, for tests/test_convert.py: HOME FOLDER LIST HUD WIDTH ACTION. It says how it ended. */
public final class InstallerTest {
    static final class Folder implements Source {
        final File root;
        int opened;

        Folder(File root) {
            this.root = root;
        }

        private static Node node(File file) {
            return new Node(file.getPath(), file.getName(), file.isDirectory(), file.length(), file.lastModified());
        }

        @Override public Node root() {
            return node(root);
        }

        @Override public List<Node> list(Node folder) throws IOException {
            File[] files = new File(folder.id).listFiles();
            if (files == null) throw new IOException("not a folder: " + folder.id);
            Arrays.sort(files);
            List<Node> out = new ArrayList<>();
            for (File file : files) out.add(node(file));
            return out;
        }

        @Override public InputStream open(Node file) throws IOException {
            opened++;
            return Files.newInputStream(new File(file.id).toPath());
        }

        @Override public void delete(Node node) throws IOException {
            File[] files = new File(node.id).listFiles();
            if (files != null) for (File file : files) delete(node(file));
            Files.delete(new File(node.id).toPath());
        }
    }

    public static void main(String[] args) throws IOException {
        String action = args[5];
        long stopAt = action.startsWith("stop:") ? Long.parseLong(action.substring(5)) : Long.MAX_VALUE;
        long[] reached = {0};
        Installer.Listener listener = new Installer.Listener() {
            @Override public void progress(Installer.Step step, long done, long all) {
                if (done > all) throw new IllegalStateException(step + " " + done + " of " + all);
                if (step == Installer.Step.COPY) reached[0] = done;
                if (step == Installer.Step.TEXTURES) reached[0] = Integer.MAX_VALUE + done;
            }

            @Override public boolean cancelled() {
                return reached[0] >= stopAt;
            }
        };
        Folder folder = new Folder(new File(args[1]));
        Installer installer = new Installer(new File(args[0]), new ByteArrayInputStream(Files.readAllBytes(new File(args[2]).toPath())), listener);
        try {
            if (action.equals("clean")) {
                System.out.println("others " + installer.clean(folder));
                return;
            }
            installer.run(action.equals("again") ? null : folder, Integer.parseInt(args[4]), Files.readAllBytes(new File(args[3]).toPath()),
                          action.equals("bc7") ? null : (from, to, l, done, all) -> {
                try {
                    byte[] data = Files.readAllBytes(from.toPath());
                    data[data.length - 1] ^= 1;  // converted once, and only once
                    Files.write(to.toPath(), data);
                    return null;
                } catch (IOException e) {
                    return e.toString();
                }
            });
            System.out.println("ready " + installer.isReady() + " opened " + folder.opened);
        } catch (Problem e) {
            System.out.println(e.getMessage());
        } catch (IOException e) {
            System.out.println("IOException " + e.getMessage());
        }
    }
}
