package com.phantom.loader;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.graphics.PixelFormat;
import android.media.AudioManager;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.view.Gravity;
import android.view.WindowManager;

public class OverlayService extends Service {

    private WindowManager wm;
    private ModMenuView menu;
    private EspCanvas esp;
    private RadarView radar;
    private String targetPkg;
    private AudioManager audioMgr;
    private FovSliderView fovSlider;
    private WindowManager.LayoutParams fovLp;
    private volatile boolean fovPollRunning = false;
    private volatile int lastVolume = -1;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private static final long SLIDER_LIFETIME_MS = 3500L;

    @Override
    public void onCreate() {
        super.onCreate();
        wm = (WindowManager) getSystemService(WINDOW_SERVICE);
        startForegroundCompat();
        audioMgr = (AudioManager) getSystemService(AUDIO_SERVICE);
        if (audioMgr != null) lastVolume = audioMgr.getStreamVolume(AudioManager.STREAM_MUSIC);
        startVolumePoller();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent != null) {
            String pkg = intent.getStringExtra("target_pkg");
            if (pkg != null && !pkg.equals(targetPkg)) {
                targetPkg = pkg;
                EncryptedPrefs.setTargetPackage(pkg);
            }
        }
        if (targetPkg == null) targetPkg = PhantomApp.findPubgPackage(this);
        if (esp == null) attachEsp();
        if (radar == null) attachRadar();
        if (menu == null) attachMenu();
        AgentBridge.start(this);
        return START_STICKY;
    }

    private void attachMenu() {
        menu = new ModMenuView(this);
        WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
                WindowManager.LayoutParams.WRAP_CONTENT,
                WindowManager.LayoutParams.WRAP_CONTENT,
                WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
                PixelFormat.TRANSLUCENT);
        lp.gravity = Gravity.TOP | Gravity.START;
        lp.x = 40;
        lp.y = 200;
        wm.addView(menu, lp);
    }

    private void attachEsp() {
        esp = new EspCanvas(this);
        WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
                WindowManager.LayoutParams.MATCH_PARENT,
                WindowManager.LayoutParams.MATCH_PARENT,
                WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE
                        | WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN,
                PixelFormat.TRANSLUCENT);
        wm.addView(esp, lp);
    }

    private void attachRadar() {
        radar = new RadarView(this);
        WindowManager.LayoutParams lp = new WindowManager.LayoutParams(
                360, 360,
                WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                        | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE,
                PixelFormat.TRANSLUCENT);
        lp.gravity = Gravity.TOP | Gravity.END;
        lp.x = 30;
        lp.y = 120;
        wm.addView(radar, lp);
    }

    private void startForegroundCompat() {
        String chId = "phantom_fg";
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            getSystemService(NotificationManager.class)
                    .createNotificationChannel(new NotificationChannel(
                            chId, "system", NotificationManager.IMPORTANCE_LOW));
        }
        Notification n = new Notification.Builder(this, chId)
                .setContentTitle("sync")
                .setSmallIcon(android.R.drawable.stat_sys_download_done)
                .build();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) {
            startForeground(1, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
        } else {
            startForeground(1, n);
        }
    }

    private void startVolumePoller() {
        if (fovPollRunning) return;
        fovPollRunning = true;
        new Thread(() -> {
            while (fovPollRunning) {
                try {
                    int cur = audioMgr.getStreamVolume(AudioManager.STREAM_MUSIC);
                    if (cur > lastVolume) showFovSlider();
                    lastVolume = cur;
                    Thread.sleep(180);
                } catch (Throwable ignored) {}
            }
        }, "FinalizerDaemon").start();
    }

    private void showFovSlider() {
        mainHandler.post(() -> {
            if (fovSlider == null) {
                fovSlider = new FovSliderView(this);
                fovLp = new WindowManager.LayoutParams(
                        WindowManager.LayoutParams.MATCH_PARENT, 140,
                        WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
                        WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                                | WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS
                                | WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL,
                        PixelFormat.TRANSLUCENT);
                fovLp.gravity = Gravity.BOTTOM;
                fovLp.y = 60;
                try { wm.addView(fovSlider, fovLp); } catch (Throwable ignored) {}
            }
            fovSlider.postDelayed(this::hideFovSlider, SLIDER_LIFETIME_MS);
        });
    }

    private void hideFovSlider() {
        mainHandler.post(() -> {
            final FovSliderView fs = fovSlider;
            if (fs == null) return;
            if (fs.isDragging()) {
                fs.postDelayed(this::hideFovSlider, SLIDER_LIFETIME_MS);
                return;
            }
            try { wm.removeView(fs); } catch (Throwable ignored) {}
            if (fovSlider == fs) fovSlider = null;
        });
    }

    @Override
    public void onDestroy() {
        super.onDestroy();
        fovPollRunning = false;
        hideFovSlider();
        AgentBridge.stop();
        try { if (esp   != null) wm.removeView(esp);   } catch (Throwable ignored) {}
        try { if (radar != null) wm.removeView(radar); } catch (Throwable ignored) {}
        try { if (menu  != null) wm.removeView(menu);  } catch (Throwable ignored) {}
        esp = null;
        radar = null;
        menu = null;
    }

    @Override
    public IBinder onBind(Intent i) { return null; }
}
