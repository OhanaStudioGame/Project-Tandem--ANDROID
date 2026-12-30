package com.ethannicholas.mkdd;

import android.content.Context;
import android.content.SharedPreferences;
import android.media.AudioAttributes;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.SystemClock;
import android.os.VibrationEffect;
import android.os.Vibrator;

@SuppressWarnings("deprecation")
final class Vibration {
    static final int LEVELS = 4;
    private static final float[] GAIN = {0, .4f, .7f, 1};
    private static final long TICK = 16, LENGTH = 1000, REPORT = 4000;
    private static final AudioAttributes GAME = new AudioAttributes.Builder()
            .setUsage(AudioAttributes.USAGE_GAME)
            .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build();

    interface Motor {
        long time();
        void log(String line);
    }

    private final Motor motor;
    private final int level;
    private HandlerThread thread;
    private Handler handler;

    private Vibrator vibrator;
    private MotorFeel feel;
    private long lastTime, lastTick, reported, asked;
    private int changes;

    Vibration(int level, Motor motor) {
        this.level = level;
        this.motor = motor;
    }

    static int level(SharedPreferences preferences) {
        return Math.max(0, Math.min(LEVELS - 1, preferences.getInt("vibration", 2)));
    }

    static Vibrator phone(Context context) {
        return (Vibrator) context.getSystemService(Context.VIBRATOR_SERVICE);
    }

    static void sample(Context context, int level) {
        Vibrator vibrator = phone(context);
        if (vibrator == null || !vibrator.hasVibrator()) return;
        vibrator.cancel();
        if (level > 0) play(vibrator, 250, 255, level);
    }

    private static void play(Vibrator vibrator, long length, int amplitude, int level) {
        int scaled = vibrator.hasAmplitudeControl()
                ? Math.max(1, Math.min(255, Math.round(amplitude * GAIN[level]))) : VibrationEffect.DEFAULT_AMPLITUDE;
        vibrator.vibrate(VibrationEffect.createOneShot(length, scaled), GAME);
    }

    void start(Vibrator target, String name) {
        stop();
        if (level == 0) return;
        if (target == null || !target.hasVibrator()) {
            motor.log("no vibrator on " + name);
            return;
        }
        vibrator = target;
        feel = new MotorFeel(target.hasAmplitudeControl());
        lastTime = motor.time();
        lastTick = SystemClock.elapsedRealtimeNanos();
        reported = SystemClock.uptimeMillis();
        asked = 0;
        changes = 0;
        motor.log(name + ", level " + level + ", amplitude control " + (target.hasAmplitudeControl() ? "yes" : "no"));
        thread = new HandlerThread("ohana-vibration");
        thread.start();
        handler = new Handler(thread.getLooper());
        handler.post(tick);
    }

    void stop() {
        if (thread == null) return;
        handler.removeCallbacks(tick);
        thread.quit();
        try {
            thread.join(200);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
        thread = null;
        vibrator.cancel();
    }

    private final Runnable tick = new Runnable() {
        @Override public void run() {
            long now = SystemClock.uptimeMillis();
            handler.postAtTime(this, now + TICK);
            long time = motor.time(), clock = SystemClock.elapsedRealtimeNanos();
            long on = Math.max(0, time - lastTime);
            float share = clock > lastTick ? on / (float) (clock - lastTick) : 0;
            lastTime = time;
            lastTick = clock;
            asked += on;
            int amplitude = feel.step(share, now);
            if (amplitude == 0) vibrator.cancel();
            else if (amplitude > 0) play(vibrator, LENGTH, amplitude, level);
            if (amplitude >= 0) changes++;
            if (now - reported >= REPORT) {
                if (asked > 0) motor.log("game asked " + asked / 1000000 + " ms, " + changes + " changes");
                reported = now;
                asked = 0;
                changes = 0;
            }
        }
    };
}
