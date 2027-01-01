package io.github.matiasgbt.plutoandroid;

import java.io.File;

import io.github.matiasgbt.plutoandroid.convert.Installer;

/** The converter of textures, in C++: android/convert. */
final class Textures implements Installer.TextureConverter {
    static {
        System.loadLibrary("convert");
    }

    static native boolean readsOriginal();

    private static native String convert(String from, String to, int threads);

    private static native long done();

    private static native void cancel();

    @Override
    public String convert(File from, File to, Installer.Listener listener, long done, long all) {
        String[] failed = {null};
        Thread thread = new Thread(() -> failed[0] = convert(from.getPath(), to.getPath(), Runtime.getRuntime().availableProcessors()));
        thread.start();
        while (thread.isAlive()) {
            try {
                thread.join(500);
            } catch (InterruptedException e) {
                cancel();
            }
            if (listener.cancelled()) cancel();
            listener.progress(Installer.Step.TEXTURES, done + done(), all);
        }
        return failed[0];
    }
}
