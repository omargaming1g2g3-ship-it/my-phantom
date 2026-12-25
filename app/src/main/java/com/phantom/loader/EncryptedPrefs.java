package com.phantom.loader;
import android.content.Context;
import android.content.SharedPreferences;
import android.util.Base64;
import android.util.Log;
import java.nio.charset.StandardCharsets;
import java.security.SecureRandom;
import javax.crypto.Cipher;
import javax.crypto.SecretKey;
import javax.crypto.spec.IvParameterSpec;
import javax.crypto.spec.SecretKeySpec;

public final class EncryptedPrefs {
    private static final String TAG = "pf_prefs";
    private static final String SP = "app_prefs";
    private static final String KEY_NAME = "k1";
    private static SecretKey sKey;
    private static SharedPreferences sPrefs;
    private static String sTargetPkg = "default";

    public static void init(Context ctx) {
        sPrefs = ctx.getApplicationContext().getSharedPreferences(SP, Context.MODE_PRIVATE);
        String raw = sPrefs.getString(KEY_NAME, null);
        if (raw != null) {
            try {
                sKey = new SecretKeySpec(Base64.decode(raw, Base64.NO_WRAP), "AES");
            } catch (Throwable t) {
                sKey = null;
            }
        }
        if (sKey == null) {
            byte[] key = new byte[16];
            new SecureRandom().nextBytes(key);
            sKey = new SecretKeySpec(key, "AES");
            sPrefs.edit().putString(KEY_NAME, Base64.encodeToString(key, Base64.NO_WRAP)).apply();
        }
    }

    public static void setTargetPackage(String pkg) { sTargetPkg = pkg == null ? "default" : pkg; }

    private static String spKey(String key) {
        String combined = sTargetPkg + "." + key;
        long h = 0x811c9dc5L;
        for (int i = 0; i < combined.length(); i++) {
            h ^= combined.charAt(i);
            h *= 0x01000193L;
        }
        return String.format("p%08x", (int) h);
    }

    public static void putBool(String key, boolean v) {
        try { sPrefs.edit().putString(spKey(key), enc(v ? "1" : "0")).apply(); }
        catch (Exception e) { Log.e(TAG, "putBool", e); }
    }

    public static boolean getBool(String key, boolean def) {
        String raw = sPrefs.getString(spKey(key), null);
        if (raw == null) return def;
        try { return "1".equals(dec(raw)); } catch (Exception e) { return def; }
    }

    public static void putInt(String key, int v) {
        try { sPrefs.edit().putString(spKey(key), enc(String.valueOf(v))).apply(); }
        catch (Exception e) { Log.e(TAG, "putInt", e); }
    }

    public static int getInt(String key, int def) {
        String raw = sPrefs.getString(spKey(key), null);
        if (raw == null) return def;
        try { return Integer.parseInt(dec(raw)); } catch (Exception e) { return def; }
    }

    private static String enc(String p) throws Exception {
        byte[] iv = new byte[16]; new SecureRandom().nextBytes(iv);
        Cipher c = Cipher.getInstance("AES/CBC/PKCS5Padding");
        c.init(Cipher.ENCRYPT_MODE, sKey, new IvParameterSpec(iv));
        byte[] ct = c.doFinal(p.getBytes(StandardCharsets.UTF_8));
        byte[] out = new byte[iv.length + ct.length];
        System.arraycopy(iv, 0, out, 0, 16);
        System.arraycopy(ct, 0, out, 16, ct.length);
        return Base64.encodeToString(out, Base64.NO_WRAP);
    }

    private static String dec(String e) throws Exception {
        byte[] all = Base64.decode(e, Base64.NO_WRAP);
        byte[] iv = new byte[16], ct = new byte[all.length - 16];
        System.arraycopy(all, 0, iv, 0, 16);
        System.arraycopy(all, 16, ct, 0, ct.length);
        Cipher c = Cipher.getInstance("AES/CBC/PKCS5Padding");
        c.init(Cipher.DECRYPT_MODE, sKey, new IvParameterSpec(iv));
        return new String(c.doFinal(ct), StandardCharsets.UTF_8);
    }
}
