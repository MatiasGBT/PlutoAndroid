package io.github.matiasgbt.plutoandroid.convert;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.CountDownLatch;

/** Installer with folders of the PC, for tests/test_convert.py: HOME FOLDER LIST HUD WIDTH ACTION. It says how it ended.
 * stop:N cancels at that byte of the copy, or at the textures from 2^31 - 1 on. held:N too, with a converter that does not end
 * until it is cancelled, and after:N waits there until the first package is converted. */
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

    private static void await(CountDownLatch latch) {
        try {
            if (!latch.await(20, java.util.concurrent.TimeUnit.SECONDS)) throw new IllegalStateException("it did not come");
        } catch (InterruptedException e) {
            throw new IllegalStateException(e);
        }
    }

    private static void awaitEmpty(File folder) {
        try {
            for (int i = 0; i < 2000; i++, Thread.sleep(10))
                try (java.util.stream.Stream<java.nio.file.Path> all = Files.walk(folder.toPath())) {
                    if (all.noneMatch(Files::isRegularFile)) return;
                } catch (IOException | java.io.UncheckedIOException e) {
                    // it changed meanwhile
                }
        } catch (InterruptedException e) {
            throw new IllegalStateException(e);
        }
        throw new IllegalStateException("it was not converted");
    }

    public static void main(String[] args) throws IOException {
        String action = args[5];
        long stopAt = action.matches("(stop|held|after):\\d+") ? Long.parseLong(action.replaceAll(".*:", "")) : Long.MAX_VALUE;
        java.util.concurrent.atomic.AtomicLong reached = new java.util.concurrent.atomic.AtomicLong();
        CountDownLatch started = new CountDownLatch(1);
        Installer.Listener listener = new Installer.Listener() {
            @Override public void progress(Installer.Step step, long done, long all) {
                if (done > all) throw new IllegalStateException(step + " " + done + " of " + all);
                if (step == Installer.Step.COPY && done >= stopAt) {
                    if (action.startsWith("held:")) await(started);
                    if (action.startsWith("after:")) awaitEmpty(new File(args[0], "original"));
                }
                if (step == Installer.Step.COPY) reached.set(done);
                if (step == Installer.Step.TEXTURES) reached.set(Integer.MAX_VALUE + done);
            }

            @Override public boolean cancelled() {
                return reached.get() >= stopAt;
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
                started.countDown();
                if (action.equals("broken")) return "broken";
                while (action.startsWith("held:")) if (l.cancelled()) return "cancelled";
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
