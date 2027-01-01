package io.github.matiasgbt.plutoandroid.convert;

/** What was given cannot be converted. The message is for the log, in English. */
public class ConvertException extends Exception {
    public ConvertException(String message) {
        super(message);
    }
}
