package dev.cts;

/** Only the ART callback declaration lives in DEX; its behavior is native C++. */
public final class NativeCallback implements Runnable {
    public java.lang.reflect.Method backup;
    public int kind;
    public native Object dispatch(Object[] arguments);
    @Override public void run() { dispatch(new Object[0]); }
}
