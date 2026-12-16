package com.xfio.menu;

import android.app.Activity;
import android.graphics.Color;
import android.graphics.PixelFormat;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.TextView;

public final class Menu {
    private static boolean started = false;
    private static SurfaceView sv;
    private static FrameLayout root;
    private static Activity act;

    public static native void nativeSetSurface(android.view.Surface s);
    public static native void nativeOnTouch(int a, float x, float y);
    public static native void nativeSetFeatures(String csv, String title, String pkg, String offsets);
    public static native boolean nativeShouldClose();
    public static native void nativeDestroy();

    private static int dp(int v) {
        return (int) (v * act.getResources().getDisplayMetrics().density);
    }

    public static void Start(Activity a) {
        if (started || a == null) return;
        started = true;
        act = a;
        try {
            System.loadLibrary("xfio");
            final FrameLayout r = new FrameLayout(a);
            r.setLayoutParams(new ViewGroup.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

            final FrameLayout b = new FrameLayout(a);
            GradientDrawable g = new GradientDrawable();
            g.setShape(GradientDrawable.OVAL);
            g.setColor(Color.parseColor("#E11D2E"));
            b.setBackground(g);

            TextView tv = new TextView(a);
            tv.setText("XF");
            tv.setTextColor(Color.WHITE);
            tv.setTextSize(15);
            tv.setGravity(Gravity.CENTER);
            b.addView(tv, new FrameLayout.LayoutParams(dp(52), dp(52)));

            FrameLayout.LayoutParams blp = new FrameLayout.LayoutParams(dp(52), dp(52));
            blp.gravity = Gravity.TOP | Gravity.START;
            blp.leftMargin = dp(10);
            blp.topMargin = dp(170);
            r.addView(b, blp);

            b.setOnTouchListener(new View.OnTouchListener() {
                float dx, dy; int sx, sy; boolean moved;
                @Override public boolean onTouch(View v, MotionEvent e) {
                    switch (e.getActionMasked()) {
                        case MotionEvent.ACTION_DOWN:
                            dx = e.getRawX() - b.getLeft();
                            dy = e.getRawY() - b.getTop();
                            sx = (int) e.getRawX();
                            sy = (int) e.getRawY();
                            moved = false;
                            return true;
                        case MotionEvent.ACTION_MOVE:
                            b.setLeft((int) (e.getRawX() - dx));
                            b.setTop((int) (e.getRawY() - dy));
                            if (Math.abs(e.getRawX() - sx) > dp(8)
                                    || Math.abs(e.getRawY() - sy) > dp(8)) moved = true;
                            return true;
                        case MotionEvent.ACTION_UP:
                            if (!moved) openMenu(a);
                            return true;
                    }
                    return false;
                }
            });

            a.addContentView(r, new ViewGroup.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            root = r;
        } catch (Throwable t) {
        }
    }

    private static void openMenu(Activity a) {
        if (sv != null) return;
        try {
            SurfaceView s = new SurfaceView(a);
            s.setZOrderOnTop(true);
            s.getHolder().setFormat(PixelFormat.TRANSLUCENT);
            s.getHolder().addCallback(new android.view.SurfaceHolder.Callback() {
                @Override public void surfaceCreated(android.view.SurfaceHolder h) { nativeSetSurface(h.getSurface()); }
                @Override public void surfaceChanged(android.view.SurfaceHolder h, int f, int w, int hh) {}
                @Override public void surfaceDestroyed(android.view.SurfaceHolder h) {}
            });
            s.setOnTouchListener(new View.OnTouchListener() {
                @Override public boolean onTouch(View v, MotionEvent e) {
                    nativeOnTouch(e.getActionMasked(), e.getX(), e.getY());
                    return true;
                }
            });

            FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(dp(420), dp(640));
            lp.gravity = Gravity.TOP | Gravity.START;
            lp.leftMargin = dp(8);
            lp.topMargin = dp(90);
            root.addView(s, lp);
            sv = s;

            String pkg = a.getPackageName();
            String title = pkg;
            try {
                title = a.getPackageManager().getApplicationLabel(
                        a.getPackageManager().getApplicationInfo(pkg, 0)).toString();
                title += " " + a.getPackageManager()
                        .getPackageInfo(pkg, 0).versionName;
            } catch (Throwable t) {}

            String offsets = "";
            try {
                java.io.InputStream is = a.getAssets().open("xfio_offsets.txt");
                java.io.ByteArrayOutputStream bo = new java.io.ByteArrayOutputStream();
                byte[] buf = new byte[4096];
                int n;
                while ((n = is.read(buf)) > 0) bo.write(buf, 0, n);
                is.close();
                offsets = bo.toString("UTF-8");
            } catch (Throwable t) {}

            nativeSetFeatures("Unlock Purchases,Unlimited Coins,Unlimited Lives,God Mode,Speed Hack",
                    title, pkg, offsets);

            Handler h = new Handler(Looper.getMainLooper());
            h.postDelayed(new Runnable() {
                @Override public void run() {
                    if (sv != null && nativeShouldClose()) closeMenu();
                    h.postDelayed(this, 200);
                }
            }, 200);
        } catch (Throwable t) {
        }
    }

    private static void closeMenu() {
        try {
            if (sv != null && root != null) {
                root.removeView(sv);
                sv = null;
                nativeDestroy();
            }
        } catch (Throwable t) {
        }
    }
}
