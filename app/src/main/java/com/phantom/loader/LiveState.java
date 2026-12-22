package com.phantom.loader;
import java.util.Map;
import java.util.concurrent.ConcurrentHashMap;
public final class LiveState {
    private static final Map<String, Boolean> bools = new ConcurrentHashMap<>();
    private static final Map<String, Integer> ints  = new ConcurrentHashMap<>();
    public static boolean getBool(String key, boolean def) {
        Boolean v = bools.get(key);
        return v != null ? v : EncryptedPrefs.getBool(key, def);
    }
    public static int getInt(String key, int def) {
        Integer v = ints.get(key);
        return v != null ? v : EncryptedPrefs.getInt(key, def);
    }
    public static void setBool(String key, boolean v) { bools.put(key, v); }
    public static void setInt(String key, int v)      { ints.put(key, v); }
    public static void commitBool(String key) { EncryptedPrefs.putBool(key, getBool(key, false)); }
    public static void commitInt(String key)  { EncryptedPrefs.putInt(key, getInt(key, 0)); }
}
