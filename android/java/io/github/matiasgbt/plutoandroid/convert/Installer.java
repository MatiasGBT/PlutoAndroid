package io.github.matiasgbt.plutoandroid.convert;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Copies the game into the app and converts it. It uses nothing of Android,
 * so that the tests run it on the PC too.
 *
 * The packages are copied first, and another thread converts each one while the rest is copied.
 *
 * It can be stopped at any point, and goes on where it was: a file has its name only when it is whole and
 * checked. In `home`:
 *
 *   main, rom/      the game, as it came, but for the textures
 *   original/       packages whose textures are still to be converted
 *   copied          everything was copied, converted or not: the folder it came from is not needed any more
 *   libgame.so, rom/wideNNNN, rom/textures.astc   what is converted
 *   ready           the version of this converter; the last one, android/app.cpp looks for it
 *   source.txt      what was copied, to be able to delete it from where it was
 */
public final class Installer {
    /** To raise when what is converted changes: it is converted again, without copying. The same in android/app.cpp. */
    public static final String VERSION = "1";

    public enum Step { SEARCH, COPY, PROGRAM, INTERFACE, TEXTURES }

    public interface Listener {
        /** The numbers are of bytes, or of pixels. */
        void progress(Step step, long done, long all);

        boolean cancelled();
    }

    public interface TextureConverter {
        /**
         * Writes `to`, whole or not at all. Returns null, or what failed. It has to tell `listener` how it goes.
         * It is called from another thread, for one package at a time.
         */
        String convert(File from, File to, Listener listener, long done, long all);
    }

    private static final String PACKAGES = "Content/Win/Packages/", LIST = "source.txt";
    private static final String[] ENCRYPTED = {".nsp", ".xci", ".nca", ".nsz", ".xcz"};
    private static final long SPARE = 500L << 20;

    private final File home, rom;
    private final Map<String, String> known = new HashMap<>();
    private final Listener listener;

    /** `list` is known_files.txt: see tools/known_files.py. */
    public Installer(File home, InputStream list, Listener listener) throws IOException {
        this.home = home;
        this.listener = listener;
        rom = new File(home, "rom");
        try (BufferedReader in = new BufferedReader(new InputStreamReader(list, StandardCharsets.US_ASCII))) {
            for (String line; (line = in.readLine()) != null; ) known.put(line.substring(0, 16), line.substring(17));
        }
    }

    public boolean isCopied() {
        return new File(home, "copied").exists();
    }

    public boolean isReady() {
        try {
            return new String(Files.readAllBytes(new File(home, "ready").toPath()), StandardCharsets.UTF_8).trim().equals(VERSION);
        } catch (IOException e) {
            return false;
        }
    }

    /**
     * Does what is left. `source` can be null if everything was copied. `textures` is null for a phone that
     * reads the original ones, and matters only when the game is copied.
     */
    public void run(Source source, int width, byte[] hud, TextureConverter textures) throws Problem {
        Packages packages = textures == null ? null : new Packages(textures);
        try {
            if (!isCopied()) copy(source, packages);
            convert(width, hud, packages);
        } catch (IOException | RuntimeException | OutOfMemoryError e) {
            throw new Problem(Problem.Kind.FAILED, 0, e.toString());
        } catch (ConvertException e) {
            throw new Problem(Problem.Kind.FAILED, 0, e.getMessage());
        } finally {
            if (packages != null) packages.stop();  // nothing of it goes on after this
        }
    }

    // ---- The folder of the player

    private static final class Game {
        Source.Node folder, main, romfs;
        String path = "", exefsName, romfsName;  // from the folder the player chose
        int parts;
    }

    private static Source.Node child(List<Source.Node> nodes, String name, boolean folder) {
        for (Source.Node node : nodes) if (node.folder == folder && node.name.equalsIgnoreCase(name)) return node;
        return null;
    }

    /** The extracted game in the folder, or up to two folders inside. */
    private Game find(Source source) throws IOException, Problem {
        List<Game> level = new ArrayList<>();
        Game first = new Game();
        first.folder = source.root();
        level.add(first);
        boolean encrypted = false;
        for (int depth = 0; depth < 3; depth++) {
            List<Game> found = new ArrayList<>(), next = new ArrayList<>();
            for (Game at : level) {
                stopIfCancelled();
                List<Source.Node> inside = source.list(at.folder);
                Source.Node exefs = child(inside, "exefs", true), romfs = child(inside, "romfs", true);
                if (exefs != null) {
                    at.main = child(source.list(exefs), "main", false);
                    at.exefsName = exefs.name;
                }
                if (romfs != null && child(source.list(romfs), "Content", true) != null) {
                    at.romfs = romfs;
                    at.romfsName = romfs.name;
                }
                at.parts = (at.main != null ? 1 : 0) + (at.romfs != null ? 1 : 0);
                if (at.parts > 0) found.add(at);
                for (Source.Node node : inside) {
                    for (String end : ENCRYPTED) encrypted |= !node.folder && node.name.toLowerCase(java.util.Locale.ROOT).endsWith(end);
                    if (!node.folder) continue;
                    Game deeper = new Game();
                    deeper.folder = node;
                    deeper.path = at.path + node.name + "/";
                    next.add(deeper);
                }
            }
            if (found.size() > 1) throw new Problem(Problem.Kind.SEVERAL, found.size(), "");
            if (found.size() == 1) {
                if (found.get(0).parts == 2) return found.get(0);
                throw new Problem(Problem.Kind.NOT_FOUND, 0, found.get(0).main == null ? "exefs/main" : "romfs/Content");
            }
            level = next;
        }
        throw new Problem(encrypted ? Problem.Kind.ENCRYPTED : Problem.Kind.NOT_FOUND, 0, "exefs, romfs");
    }

    private void addFiles(Source source, Source.Node folder, String path, Map<String, Source.Node> files) throws IOException, Problem {
        stopIfCancelled();
        for (Source.Node node : source.list(folder)) {
            if (node.folder) addFiles(source, node, path + node.name + "/", files);
            else files.put(path + node.name, node);
        }
    }

    private void stopIfCancelled() throws Problem {
        if (listener.cancelled()) throw new Problem(Problem.Kind.CANCELLED, 0, "");
    }

    // ---- Copying

    private void copy(Source source, Packages packages) throws IOException, Problem, ConvertException {
        listener.progress(Step.SEARCH, 0, 0);
        if (source == null) throw new Problem(Problem.Kind.NOT_FOUND, 0, "");
        Game game = find(source);
        // Any other version would give thousands of files that are not the ones expected.
        byte[] program = readAll(source, game.main);
        try {
            if (!Recompiler.isKnownVersion(program)) throw new Problem(Problem.Kind.VERSION, 0, "");
        } catch (ConvertException e) {
            throw new Problem(Problem.Kind.VERSION, 0, e.getMessage());
        }
        Map<String, Source.Node> files = new HashMap<>();
        addFiles(source, game.romfs, "", files);
        Map<String, File> targets = new HashMap<>();
        Set<String> copied = new HashSet<>();  // looked at only now: later, the other thread moves the packages
        long all = 0, left = 0, missing = known.size() - 1;
        for (Map.Entry<String, Source.Node> file : files.entrySet()) {
            String name = file.getKey();
            if (!known.containsKey(pathKey("romfs/" + name))) continue;  // not of the game: it stays there
            missing--;
            File target = new File(rom, name);
            boolean there = target.exists();
            if (packages != null && name.startsWith(PACKAGES) && name.endsWith(".pkg") && !there) {
                target = new File(home, "original/" + name);
                there = target.exists();
            }
            all += file.getValue().size;
            if (there) copied.add(name);
            else left += file.getValue().size;
            targets.put(name, target);
        }
        if (missing > 0) throw new Problem(Problem.Kind.INCOMPLETE, missing, "");
        Files.createDirectories(home.toPath());
        if (home.getUsableSpace() < left + SPARE) throw new Problem(Problem.Kind.SPACE, left + SPARE - home.getUsableSpace() >> 20, "");

        List<String> names = new ArrayList<>(targets.keySet());
        Collections.sort(names);
        StringBuilder list = new StringBuilder();
        Source.Node main = game.main;
        list.append(line(game.path + game.exefsName + "/" + main.name, main));
        for (String name : names) list.append(line(game.path + game.romfsName + "/" + name, files.get(name)));
        write(new File(home, LIST), (game.path + "\n" + list).getBytes(StandardCharsets.UTF_8));

        if (!hex(sha256().digest(program), 32).equals(known.get(pathKey("exefs/main")))) throw new Problem(Problem.Kind.DAMAGED, 1, "exefs/main");
        write(new File(home, "main"), program);
        if (packages != null) {
            packages.start();
            // First what has to be converted, and of it the large ones.
            names.sort(Comparator.comparingLong(name -> isOriginal(targets.get(name)) ? -files.get(name).size : 1));
        }
        long done = 0;
        for (String name : names) {
            stopIfCancelled();
            if (packages != null) packages.check();
            listener.progress(Step.COPY, done, all);
            Source.Node node = files.get(name);
            File target = targets.get(name);
            if (!copied.contains(name)) {
                copy(source, node, target, "romfs/" + name, done, all);
                if (isOriginal(target)) packages.add(name);
            }
            done += node.size;
        }
        write(new File(home, "copied"), new byte[0]);
    }

    private boolean isOriginal(File target) {
        return target.toPath().startsWith(new File(home, "original").toPath());
    }

    private static String line(String path, Source.Node node) {
        return node.size + "\t" + node.time + "\t" + path + "\n";
    }

    private void copy(Source source, Source.Node node, File target, String name, long done, long all) throws IOException, Problem {
        Files.createDirectories(target.getParentFile().toPath());
        File part = new File(target.getPath() + ".part");
        MessageDigest digest = sha256();
        byte[] block = new byte[1 << 20];
        try (InputStream in = source.open(node); FileOutputStream out = new FileOutputStream(part)) {
            for (int n; (n = in.read(block)) > 0; ) {
                stopIfCancelled();
                out.write(block, 0, n);
                digest.update(block, 0, n);
                listener.progress(Step.COPY, done += n, all);
            }
            out.getFD().sync();
        }
        if (!hex(digest.digest(), 32).equals(known.get(pathKey(name)))) {
            part.delete();
            throw new Problem(Problem.Kind.DAMAGED, 1, name);
        }
        move(part, target);
    }

    private static byte[] readAll(Source source, Source.Node node) throws IOException {
        java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
        byte[] block = new byte[1 << 16];
        try (InputStream in = source.open(node)) {
            for (int n; (n = in.read(block)) > 0; out.write(block, 0, n))
                if (out.size() > 64 << 20) throw new IOException("main is too large");
        }
        return out.toByteArray();
    }

    private static void write(File file, byte[] data) throws IOException {
        File part = new File(file.getPath() + ".part");
        try (FileOutputStream out = new FileOutputStream(part)) {
            out.write(data);
            out.getFD().sync();
        }
        move(part, file);
    }

    private static void move(File from, File to) throws IOException {
        Files.move(from.toPath(), to.toPath(), StandardCopyOption.REPLACE_EXISTING, StandardCopyOption.ATOMIC_MOVE);
    }

    private static MessageDigest sha256() {
        try {
            return MessageDigest.getInstance("SHA-256");
        } catch (NoSuchAlgorithmException e) {
            throw new IllegalStateException(e);
        }
    }

    private static String hex(byte[] hash, int digits) {
        StringBuilder out = new StringBuilder();
        for (int i = 0; i < digits / 2; i++) out.append(String.format("%02x", hash[i]));
        return out.toString();
    }

    private static String pathKey(String path) {
        return hex(sha256().digest(path.getBytes(StandardCharsets.UTF_8)), 16);
    }

    // ---- Converting

    private void convert(int width, byte[] hud, Packages packages) throws IOException, Problem, ConvertException {
        new File(home, "ready").delete();
        stopIfCancelled();
        listener.progress(Step.PROGRAM, 0, 0);
        write(new File(home, "libgame.so"), Recompiler.recompile(Files.readAllBytes(new File(home, "main").toPath()), "libgame.so", width));
        stopIfCancelled();
        listener.progress(Step.INTERFACE, 0, 0);
        File[] old = rom.listFiles((folder, name) -> name.startsWith("wide"));
        if (old != null) for (File folder : old) delete(folder);
        if (width != 1920) Interface.convert(rom, new File(rom, "wide" + width), width, hud);

        File original = new File(home, "original");
        if (original.exists()) {
            if (packages == null) throw new IOException("the textures have to be converted");
            packages.start();
            packages.finish();
            write(new File(rom, "textures.astc"), new byte[0]);
            delete(original);
        }
        write(new File(home, "ready"), VERSION.getBytes(StandardCharsets.UTF_8));
    }

    /** Converts packages in a thread of its own, in the order they are added. Only that thread touches them once they are added. */
    private final class Packages implements Listener {
        private final TextureConverter textures;
        private final File original = new File(home, "original");
        private final ArrayDeque<String> waiting = new ArrayDeque<>();
        private Thread thread;
        private boolean last;
        private long all;     // bytes added; only the thread that adds them uses it
        private long before;  // bytes of the packages that are done; only for the one that converts
        private volatile long done;
        private volatile boolean stopped;
        private volatile String failed;

        Packages(TextureConverter textures) {
            this.textures = textures;
        }

        /** With what was left from another time. It does nothing if it had started. */
        void start() throws IOException {
            if (thread != null) return;
            if (original.exists()) {
                List<String> names = new ArrayList<>();
                addPackages(original, "", names);
                // The large ones first: the time left is easier to tell.
                names.sort((a, b) -> Long.compare(new File(original, b).length(), new File(original, a).length()));
                for (String name : names) add(name);
            }
            thread = new Thread(this::work, "packages");
            thread.start();
        }

        synchronized void add(String name) {
            waiting.add(name);
            all += new File(original, name).length();
            notifyAll();
        }

        void check() throws IOException, Problem {
            if (failed == null) return;
            stopIfCancelled();  // which may be why
            throw new IOException(failed);
        }

        /** Waits until everything is converted. */
        void finish() throws IOException, Problem {
            synchronized (this) {
                last = true;
                notifyAll();
            }
            do {
                listener.progress(Step.TEXTURES, done, all);
                stopIfCancelled();
            } while (!ended(500));
            stopIfCancelled();
            check();
            if (stopped) throw new IOException("interrupted");  // some may be left
        }

        void stop() {
            stopped = true;
            synchronized (this) {
                notifyAll();
            }
            while (thread != null && !ended(0)) { }
        }

        private boolean ended(long milliseconds) {
            try {
                thread.join(milliseconds);
            } catch (InterruptedException e) {
                stopped = true;
            }
            return !thread.isAlive();
        }

        private synchronized String next() throws InterruptedException {
            while (waiting.isEmpty() && !last && !stopped) wait();
            return stopped ? null : waiting.poll();
        }

        private void work() {
            String name = "";
            try {
                while ((name = next()) != null) {
                    File from = new File(original, name), to = new File(rom, name);
                    long size = from.length();
                    if (!to.exists()) {  // if it is there, only deleting the other one was left
                        Files.createDirectories(to.getParentFile().toPath());
                        String problem = textures.convert(from, to, this, before, before + size);
                        if (problem != null) throw new IOException(problem);
                    }
                    if (!from.delete()) throw new IOException("it cannot be deleted");
                    done = before += size;
                }
            } catch (Exception | OutOfMemoryError e) {
                failed = name + ": " + (e instanceof IOException ? e.getMessage() : e.toString());
            }
        }

        // What the converter of textures is told and asks. The player sees it once everything is copied.

        @Override public void progress(Step step, long done, long all) {
            this.done = Math.min(done, all);
        }

        @Override public boolean cancelled() {
            return stopped || listener.cancelled();
        }
    }

    private static void addPackages(File folder, String path, List<String> out) throws IOException {
        File[] all = folder.listFiles();
        if (all == null) throw new IOException(folder + " cannot be read");
        for (File file : all) {
            if (file.isDirectory()) addPackages(file, path + file.getName() + "/", out);
            else if (file.getName().endsWith(".part")) file.delete();
            else out.add(path + file.getName());
        }
    }

    private static void delete(File file) {
        File[] all = file.listFiles();
        if (all != null) for (File inside : all) delete(inside);
        file.delete();
    }

    // ---- Deleting what the player does not need any more

    /** Whether there is still something to offer to delete. */
    public boolean canClean() {
        return isReady() && new File(home, LIST).exists();
    }

    public void forgetSource() {
        new File(home, LIST).delete();
    }

    /**
     * Deletes the game from the folder it was copied from, and returns how many other things were found, which
     * stay. A file goes only if it is one of those copied, with the size and the date it had then, or one of
     * those that any extracted game has besides them. A folder goes only if everything in it does.
     */
    public int clean(Source source) throws IOException {
        if (!canClean()) throw new IOException("there is nothing to delete");
        List<String> lines = Files.readAllLines(new File(home, LIST).toPath(), StandardCharsets.UTF_8);
        String path = lines.get(0);
        Set<String> copied = new HashSet<>(lines.subList(1, lines.size()));
        Source.Node root = source.root(), folder = root;
        for (String name : path.split("/")) {
            if (name.isEmpty()) continue;
            folder = child(source.list(folder), name, true);
            if (folder == null) throw new IOException("the folder is not there any more");
        }
        int[] others = {0};
        List<Source.Node> goes = new ArrayList<>();
        boolean all = collect(source, folder, path, "", copied, goes, others);
        for (Source.Node node : goes) source.delete(node);
        // The folder the player chose can also hold what this did not see: only if it is empty now.
        if (all && source.list(folder).isEmpty()) {
            try {
                source.delete(folder);
            } catch (IOException e) {
                // Android may not let go of the folder that was chosen. It is empty.
            }
        }
        forgetSource();
        return others[0];
    }

    /** Adds to `goes` what can be deleted in the folder, and returns whether it is everything. `inside` is its path in the game. */
    private static boolean collect(Source source, Source.Node folder, String path, String inside, Set<String> copied,
                                   List<Source.Node> goes, int[] others) throws IOException {
        List<Source.Node> nodes = source.list(folder);
        boolean all = !nodes.isEmpty();  // an empty one is not of the game
        for (Source.Node node : nodes) {
            String name = inside + node.name;
            if (node.folder) {
                List<Source.Node> deeper = new ArrayList<>();
                if (collect(source, node, path, name + "/", copied, deeper, others)) {
                    goes.add(node);
                } else {
                    goes.addAll(deeper);
                    all = false;
                }
            } else if (copied.contains(line(path + name, node).trim()) || isExtra(name)) {
                goes.add(node);
            } else {
                others[0]++;
                all = false;
            }
        }
        return all;
    }

    private static boolean isExtra(String name) {
        return name.matches("(?i)exefs/(main\\.npdm|rtld|sdk|subsdk\\d)|control\\.nacp|control/(control\\.nacp|icon_\\w+\\.dat)");
    }
}
