package dev.cts;

/** Only the ART callback declaration lives in DEX; its behavior is native C++. */
public final class NativeCallback {
    public java.lang.reflect.Method backup;
    public int kind;
    public native Object dispatch(Object[] arguments);
}
