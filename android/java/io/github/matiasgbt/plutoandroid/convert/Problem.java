package io.github.matiasgbt.plutoandroid.convert;

/** Why the game cannot be prepared, for the player: the screen has the words. */
public final class Problem extends Exception {
    public enum Kind { NOT_FOUND, SEVERAL, ENCRYPTED, VERSION, INCOMPLETE, DAMAGED, SPACE, CANCELLED, FAILED }

    public final Kind kind;
    /** Of files missing, or megabytes needed. */
    public final long number;
    /** What the player can use: a file, or a technical reason. */
    public final String detail;

    Problem(Kind kind, long number, String detail) {
        super(kind + " " + number + " " + detail);
        this.kind = kind;
        this.number = number;
        this.detail = detail;
    }

    public static Problem of(Exception e) {
        return new Problem(Kind.FAILED, 0, e.toString());
    }
}
