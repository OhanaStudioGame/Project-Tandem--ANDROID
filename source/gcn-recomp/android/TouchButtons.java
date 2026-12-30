package com.ethannicholas.mkdd;

import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.Locale;

final class TouchButtons {
    static final int STICK = 8;
    static final int ITEM = 9;
    static final int COUNT = 10;
    static final int KNOB = 9;
    static final int ITEM_ART = 10;
    static final int STYLES = 3;
    static final int CELL = 288;
    static final int COLUMNS = 5;
    static final int ROWS = 5;
    static final int NAME_WIDTH = 480;
    static final int NAME_HEIGHT = 96;
    static final int NAME_COLUMNS = 3;
    static final int NAME_ROWS = 8;
    static final float REACH = 1.42f;
    static final float KNOB_SIZE = .46f;

    private static final String[] LABELS = {"A", "B", "X", "Y", "Z", "L", "R", "START", "", "", Items.button()};
    private static final float[][] DEFAULTS = {
            {.860f, .760f, .0845f}, {.7827f, .760f, .065f}, {.855f, .450f, .065f}, {.200f, .120f, .055f},
            {.820f, .120f, .050f}, {.090f, .120f, .062f}, {.910f, .120f, .062f}, {.500f, .870f, .050f},
            {.180f, .760f, .128f}, {.300f, .120f, .050f}};
    private static final int[] COLORS = {
            Color.rgb(34, 190, 108), Color.rgb(232, 54, 72), Color.rgb(255, 160, 30), Color.rgb(36, 152, 246),
            Color.rgb(132, 82, 236), Color.rgb(96, 112, 160), Color.rgb(96, 112, 160), Color.rgb(236, 92, 164),
            Color.rgb(44, 34, 96), Color.rgb(255, 196, 44), Color.rgb(16, 170, 180)};

    final float[] x = new float[COUNT];
    final float[] y = new float[COUNT];
    final float[] size = new float[COUNT];
    int opacity;
    int style;
    final boolean item;

    TouchButtons(SharedPreferences preferences) {
        item = preferences.getInt("cheat_item", -1) >= 0 || preferences.getBoolean("cheat_endless", false);
        reset();
        String saved = preferences.getString("touch_layout", null);
        if (saved != null) {
            try {
                String[] items = saved.split(";");
                if (items.length >= ITEM && items.length <= COUNT)
                    for (int i = 0; i < items.length; i++) {
                        String[] parts = items[i].split(",");
                        x[i] = clamp(Float.parseFloat(parts[0]), 0, 1);
                        y[i] = clamp(Float.parseFloat(parts[1]), 0, 1);
                        size[i] = clamp(Float.parseFloat(parts[2]), .5f, 2);
                    }
            } catch (RuntimeException e) {
                reset();
            }
        }
        opacity = Math.max(20, Math.min(100, preferences.getInt("touch_opacity", 80)));
        style = Math.max(0, Math.min(STYLES - 1, preferences.getInt("touch_style", 0)));
    }

    static float clamp(float value, float low, float high) {
        return Math.max(low, Math.min(high, value));
    }

    void reset() {
        for (int i = 0; i < COUNT; i++) {
            x[i] = DEFAULTS[i][0];
            y[i] = DEFAULTS[i][1];
            size[i] = 1;
        }
        opacity = 80;
    }

    float radius(int id) {
        return DEFAULTS[id][2] * size[id];
    }

    void save(SharedPreferences preferences) {
        StringBuilder layout = new StringBuilder();
        for (int i = 0; i < COUNT; i++)
            layout.append(i == 0 ? "" : ";").append(String.format(Locale.ROOT, "%.4f,%.4f,%.3f", x[i], y[i], size[i]));
        preferences.edit().putString("touch_layout", layout.toString())
                .putInt("touch_opacity", opacity).putInt("touch_style", style).commit();
    }

    String nativeLayout() {
        StringBuilder layout = new StringBuilder();
        layout.append(String.format(Locale.ROOT, "%.3f", opacity / 100f));
        for (int i = 0; i < COUNT; i++)
            layout.append(String.format(Locale.ROOT, " %.4f %.4f %.4f", x[i], y[i], radius(i)));
        return layout.toString();
    }

    void writeAtlas(File file) throws IOException {
        Bitmap bitmap = Bitmap.createBitmap(CELL * COLUMNS, CELL * ROWS + NAME_HEIGHT * NAME_ROWS, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(bitmap);
        for (int i = 0; i < 22; i++) {
            boolean down = i < 20 ? i > KNOB : i == 21;
            draw(canvas, i < 20 ? i % 10 : ITEM_ART, (i % COLUMNS + .5f) * CELL, (i / COLUMNS + .5f) * CELL,
                    CELL / 2f / REACH, down, style);
        }
        for (int kind : Items.ORDER)
            name(canvas, Items.name(kind), (kind % NAME_COLUMNS + .5f) * NAME_WIDTH,
                    CELL * ROWS + (kind / NAME_COLUMNS + .5f) * NAME_HEIGHT);
        ByteBuffer pixels = ByteBuffer.allocate(bitmap.getByteCount());
        bitmap.copyPixelsToBuffer(pixels);
        bitmap.recycle();
        try (FileOutputStream output = new FileOutputStream(file)) {
            output.write(pixels.array());
        }
    }

    boolean visible(int id) {
        return id != ITEM || item;
    }

    static int art(int id) {
        return id == ITEM ? ITEM_ART : id;
    }

    private static void name(Canvas canvas, String text, float cx, float cy) {
        Paint paint = fill(Color.WHITE);
        paint.setTypeface(Typeface.create("sans-serif-black", Typeface.BOLD));
        paint.setTextAlign(Paint.Align.CENTER);
        float size = 44;
        paint.setTextSize(size);
        float width = paint.measureText(text);
        if (width > NAME_WIDTH - 72) {
            size *= (NAME_WIDTH - 72) / width;
            paint.setTextSize(size);
            width = NAME_WIDTH - 72;
        }
        float half = width / 2 + 28;
        float high = NAME_HEIGHT / 2f - 10;
        RectF box = new RectF(cx - half, cy - high, cx + half, cy + high);
        Path pill = new Path();
        pill.addRoundRect(box, high, high, Path.Direction.CW);
        canvas.drawPath(pill, fill(Color.rgb(26, 18, 66)));
        canvas.drawPath(pill, line(Color.rgb(255, 200, 48), 4));
        canvas.drawText(text, cx, cy + size * .355f, paint);
    }

    private static int mix(int from, int to, float amount) {
        return Color.rgb(Math.round(Color.red(from) + (Color.red(to) - Color.red(from)) * amount),
                Math.round(Color.green(from) + (Color.green(to) - Color.green(from)) * amount),
                Math.round(Color.blue(from) + (Color.blue(to) - Color.blue(from)) * amount));
    }

    private static int fade(int color, int alpha) {
        return Color.argb(alpha, Color.red(color), Color.green(color), Color.blue(color));
    }

    private static Path shape(int id, float cx, float cy, float r) {
        float width = 1;
        float height = 1;
        if (id == 5 || id == 6) {
            width = 1.28f;
            height = .80f;
        } else if (id == 4) {
            width = 1.24f;
            height = .74f;
        } else if (id == 7 || id == ITEM_ART) {
            width = 1.30f;
            height = .62f;
        }
        RectF box = new RectF(cx - r * width, cy - r * height, cx + r * width, cy + r * height);
        Path path = new Path();
        path.addRoundRect(box, r * height, r * height, Path.Direction.CW);
        return path;
    }

    private static Paint fill(int color) {
        Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(color);
        return paint;
    }

    private static Paint line(int color, float width) {
        Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(width);
        paint.setStrokeJoin(Paint.Join.ROUND);
        paint.setColor(color);
        return paint;
    }

    private static void label(Canvas canvas, int id, float cx, float cy, float r, int color, int outline) {
        if (LABELS[id].isEmpty()) return;
        float text = r * (id == 7 || id == ITEM_ART ? .56f : id == 4 || id == 5 || id == 6 ? .95f : 1.12f);
        Paint paint = fill(color);
        paint.setTypeface(Typeface.create("sans-serif-black", Typeface.BOLD));
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTextSize(text);
        float base = cy + text * .355f;
        if (outline != 0) {
            Paint border = line(outline, text * .20f);
            border.setTypeface(paint.getTypeface());
            border.setTextAlign(Paint.Align.CENTER);
            border.setTextSize(text);
            canvas.drawText(LABELS[id], cx, base, border);
        }
        canvas.drawText(LABELS[id], cx, base, paint);
    }

    private static void arrows(Canvas canvas, float cx, float cy, float r, int color) {
        Paint paint = fill(color);
        for (int side = 0; side < 4; side++) {
            float dx = side == 0 ? 1 : side == 2 ? -1 : 0;
            float dy = side == 1 ? 1 : side == 3 ? -1 : 0;
            Path arrow = new Path();
            arrow.moveTo(cx + dx * r * .88f, cy + dy * r * .88f);
            arrow.lineTo(cx + dx * r * .74f - dy * r * .12f, cy + dy * r * .74f + dx * r * .12f);
            arrow.lineTo(cx + dx * r * .74f + dy * r * .12f, cy + dy * r * .74f - dx * r * .12f);
            arrow.close();
            canvas.drawPath(arrow, paint);
        }
    }

    static void draw(Canvas canvas, int id, float cx, float cy, float radius, boolean down, int style) {
        float r = down && id != STICK ? radius * .93f : radius;
        int color = COLORS[id];
        Path body = shape(id, cx, cy, r);
        if (style == 0) {
            if (id == STICK) {
                canvas.drawPath(body, fill(Color.argb(168, 26, 18, 66)));
                canvas.drawPath(shape(id, cx, cy, r * .97f), line(Color.argb(235, 255, 255, 255), r * .06f));
                arrows(canvas, cx, cy, r, Color.argb(225, 255, 206, 70));
                return;
            }
            canvas.drawPath(shape(id, cx, cy + r * .10f, r), fill(Color.argb(110, 0, 0, 0)));
            Paint paint = fill(color);
            int top = mix(color, Color.WHITE, down ? .60f : .34f);
            int bottom = mix(color, Color.BLACK, down ? .02f : .20f);
            paint.setShader(new LinearGradient(cx, cy - r, cx, cy + r, top, bottom, Shader.TileMode.CLAMP));
            canvas.drawPath(body, paint);
            canvas.drawPath(shape(id, cx, cy, r * .95f), line(Color.WHITE, r * .10f));
            boolean wide = id >= 4 && id <= 7 || id == ITEM_ART;
            float half = r * (wide ? .80f : .56f);
            float high = r * (id == 7 || id == ITEM_ART ? .46f : wide ? .58f : .74f);
            RectF shine = new RectF(cx - half, cy - high, cx + half, cy - high + r * (wide ? .26f : .40f));
            canvas.drawOval(shine, fill(Color.argb(82, 255, 255, 255)));
            label(canvas, id, cx, cy, r, Color.WHITE, fade(mix(color, Color.BLACK, .62f), 235));
        } else if (style == 1) {
            int glow = id == STICK ? Color.rgb(64, 214, 255) : id == 5 || id == 6 ? Color.rgb(150, 190, 255) : mix(color, Color.WHITE, .22f);
            for (int ring = 4; ring > 0; ring--)
                canvas.drawPath(shape(id, cx, cy, r * .93f), line(fade(glow, down ? 52 : 30), r * (.07f + ring * .075f)));
            canvas.drawPath(shape(id, cx, cy, r * .93f), fill(down ? fade(glow, 150) : Color.argb(120, 8, 6, 26)));
            canvas.drawPath(shape(id, cx, cy, r * .93f), line(mix(glow, Color.WHITE, .25f), r * .065f));
            if (id == STICK) arrows(canvas, cx, cy, r * .95f, fade(glow, 210));
            label(canvas, id, cx, cy, r * .92f, down ? Color.WHITE : mix(glow, Color.WHITE, .45f), 0);
        } else {
            canvas.drawPath(shape(id, cx, cy, r * .95f), line(Color.argb(90, 0, 0, 0), r * .11f));
            canvas.drawPath(shape(id, cx, cy, r * .95f), fill(Color.argb(down ? 130 : id == KNOB ? 90 : 26, 255, 255, 255)));
            canvas.drawPath(shape(id, cx, cy, r * .95f), line(Color.argb(225, 255, 255, 255), r * .055f));
            label(canvas, id, cx, cy, r * .86f, Color.WHITE, Color.argb(110, 0, 0, 0));
        }
    }
}
