package com.ethannicholas.mkdd;

import android.app.Activity;
import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.ColorStateList;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.os.Bundle;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.TextView;

import java.util.Locale;

public final class ControlsActivity extends Activity {
    private static final int GOLD = Color.rgb(255, 200, 48);
    private static final String[] NAMES = {"A", "B", "X", "Y", "Z", "L", "R", "START", "", Items.button()};

    private TouchButtons buttons;
    private Pad pad;
    private TextView sizeLabel;
    private TextView opacityLabel;
    private SeekBar size;
    private SeekBar opacity;
    private Button style;
    private int selected;

    private static String text(String en, String fr) {
        return Locale.getDefault().getLanguage().equals("fr") ? fr : en;
    }

    private int dp(float value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private SharedPreferences preferences() {
        return getSharedPreferences("tandem", MODE_PRIVATE);
    }

    private final class Pad extends View {
        private final Paint ring = new Paint(Paint.ANTI_ALIAS_FLAG);
        private int finger = -1;
        private float offsetX;
        private float offsetY;

        Pad(Context context) {
            super(context);
            ring.setStyle(Paint.Style.STROKE);
            ring.setStrokeWidth(dp(2));
            ring.setColor(GOLD);
        }

        private float side() {
            return Math.min(getWidth(), getHeight());
        }

        @Override
        protected void onDraw(Canvas canvas) {
            int layer = canvas.saveLayerAlpha(0, 0, getWidth(), getHeight(), Math.round(buttons.opacity * 2.55f));
            for (int i = TouchButtons.COUNT - 1; i >= 0; i--) {
                if (!buttons.visible(i)) continue;
                float x = buttons.x[i] * getWidth();
                float y = buttons.y[i] * getHeight();
                float r = buttons.radius(i) * side();
                TouchButtons.draw(canvas, TouchButtons.art(i), x, y, r, false, buttons.style);
                if (i == TouchButtons.STICK)
                    TouchButtons.draw(canvas, TouchButtons.KNOB, x, y, r * TouchButtons.KNOB_SIZE, false, buttons.style);
            }
            canvas.restoreToCount(layer);
            canvas.drawCircle(buttons.x[selected] * getWidth(), buttons.y[selected] * getHeight(),
                    buttons.radius(selected) * side() * TouchButtons.REACH, ring);
        }

        @Override
        public boolean onTouchEvent(MotionEvent event) {
            int action = event.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN) {
                int best = -1;
                float nearest = Float.MAX_VALUE;
                for (int i = 0; i < TouchButtons.COUNT; i++) {
                    if (!buttons.visible(i)) continue;
                    float dx = event.getX() - buttons.x[i] * getWidth();
                    float dy = event.getY() - buttons.y[i] * getHeight();
                    float distance = (float) Math.hypot(dx, dy);
                    float reach = Math.max(buttons.radius(i) * side() * 1.4f, dp(26));
                    if (distance <= reach && distance / reach < nearest) {
                        nearest = distance / reach;
                        best = i;
                    }
                }
                if (best < 0) return false;
                finger = event.getPointerId(0);
                offsetX = event.getX() - buttons.x[best] * getWidth();
                offsetY = event.getY() - buttons.y[best] * getHeight();
                selected = best;
                show();
                return true;
            }
            if (action == MotionEvent.ACTION_MOVE && finger >= 0) {
                int index = event.findPointerIndex(finger);
                if (index < 0) return true;
                float marginX = buttons.radius(selected) * side() / getWidth();
                float marginY = buttons.radius(selected) * side() / getHeight();
                buttons.x[selected] = TouchButtons.clamp((event.getX(index) - offsetX) / getWidth(), marginX, 1 - marginX);
                buttons.y[selected] = TouchButtons.clamp((event.getY(index) - offsetY) / getHeight(), marginY, 1 - marginY);
                invalidate();
                return true;
            }
            if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) finger = -1;
            return true;
        }
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        buttons = new TouchButtons(preferences());
        WindowManager.LayoutParams window = getWindow().getAttributes();
        window.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(window);

        FrameLayout root = new FrameLayout(this);
        ImageView scene = new ImageView(this);
        scene.setScaleType(ImageView.ScaleType.CENTER_CROP);
        scene.setImageResource(getResources().getIdentifier("launcher_scene", "drawable", getPackageName()));
        root.addView(scene, new FrameLayout.LayoutParams(-1, -1));
        pad = new Pad(this);
        root.addView(pad, new FrameLayout.LayoutParams(-1, -1));

        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(16), dp(10), dp(16), dp(12));
        panel.setClickable(true);
        panel.setBackground(surface(Color.argb(226, 30, 20, 72), 18));
        TextView help = label(14, Color.rgb(214, 206, 236));
        help.setText(text("Drag a button to move it.", "Fais glisser un bouton pour le déplacer."));
        help.setGravity(Gravity.CENTER);
        panel.addView(help, row(0));

        sizeLabel = label(15, Color.WHITE);
        size = slider(150);
        panel.addView(setting(sizeLabel, size), row(6));
        opacityLabel = label(15, Color.WHITE);
        opacity = slider(80);
        panel.addView(setting(opacityLabel, opacity), row(2));
        size.setOnSeekBarChangeListener(new Change() {
            @Override
            void changed(int value) {
                buttons.size[selected] = (value + 50) / 100f;
                refresh();
            }
        });
        opacity.setOnSeekBarChangeListener(new Change() {
            @Override
            void changed(int value) {
                buttons.opacity = value + 20;
                refresh();
            }
        });

        LinearLayout actions = new LinearLayout(this);
        style = button("", view -> {
            buttons.style = (buttons.style + 1) % TouchButtons.STYLES;
            show();
        });
        actions.addView(style, tile(0, 1.4f));
        actions.addView(button(text("Reset", "Réinitialiser"), view -> {
            buttons.reset();
            show();
        }), tile(8, 1.15f));
        Button done = button(text("Done", "Terminé"), view -> finish());
        done.setTextColor(Color.rgb(30, 20, 80));
        done.setBackground(new RippleDrawable(ColorStateList.valueOf(Color.argb(90, 255, 255, 255)), surface(GOLD, 12), null));
        actions.addView(done, tile(8, 1));
        panel.addView(actions, row(8));

        FrameLayout.LayoutParams middle = new FrameLayout.LayoutParams(dp(400), FrameLayout.LayoutParams.WRAP_CONTENT, Gravity.CENTER);
        middle.bottomMargin = dp(16);
        root.addView(panel, middle);
        setContentView(root);
        show();
    }

    private abstract static class Change implements SeekBar.OnSeekBarChangeListener {
        abstract void changed(int value);

        @Override
        public void onProgressChanged(SeekBar bar, int value, boolean user) {
            if (user) changed(value);
        }

        @Override
        public void onStartTrackingTouch(SeekBar bar) {
        }

        @Override
        public void onStopTrackingTouch(SeekBar bar) {
        }
    }

    private void show() {
        size.setProgress(Math.round(buttons.size[selected] * 100) - 50);
        opacity.setProgress(buttons.opacity - 20);
        String[] styles = {text("Kart", "Kart"), text("Neon", "Néon"), text("Subtle", "Discret")};
        style.setText(text("Style: ", "Style : ") + styles[buttons.style]);
        refresh();
    }

    private void refresh() {
        String name = selected == TouchButtons.STICK ? text("Joystick", "Joystick") : NAMES[selected];
        sizeLabel.setText(text("Size of ", "Taille ") + name + " : " + Math.round(buttons.size[selected] * 100) + " %");
        opacityLabel.setText(text("Opacity: ", "Opacité : ") + buttons.opacity + " %");
        pad.invalidate();
    }

    @Override
    protected void onPause() {
        buttons.save(preferences());
        super.onPause();
    }

    @Override
    public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused)
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                    | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }

    private GradientDrawable surface(int color, int radius) {
        GradientDrawable shape = new GradientDrawable();
        shape.setCornerRadius(dp(radius));
        shape.setColor(color);
        return shape;
    }

    private TextView label(int points, int color) {
        TextView view = new TextView(this);
        view.setTextSize(points);
        view.setTextColor(color);
        return view;
    }

    private SeekBar slider(int maximum) {
        SeekBar bar = new SeekBar(this);
        bar.setMax(maximum);
        bar.setProgressTintList(ColorStateList.valueOf(GOLD));
        bar.setThumbTintList(ColorStateList.valueOf(GOLD));
        return bar;
    }

    private LinearLayout setting(TextView name, SeekBar bar) {
        LinearLayout line = new LinearLayout(this);
        line.setGravity(Gravity.CENTER_VERTICAL);
        line.setMinimumHeight(dp(44));
        line.addView(name, new LinearLayout.LayoutParams(dp(158), LinearLayout.LayoutParams.WRAP_CONTENT));
        line.addView(bar, new LinearLayout.LayoutParams(0, dp(44), 1));
        return line;
    }

    private Button button(String name, View.OnClickListener listener) {
        Button view = new Button(this);
        view.setText(name);
        view.setTextSize(14);
        view.setTextColor(Color.WHITE);
        view.setTypeface(Typeface.DEFAULT_BOLD);
        view.setAllCaps(false);
        view.setMinHeight(dp(48));
        view.setPadding(dp(6), 0, dp(6), 0);
        view.setStateListAnimator(null);
        view.setBackground(new RippleDrawable(ColorStateList.valueOf(Color.argb(70, 255, 255, 255)),
                surface(Color.rgb(74, 58, 140), 12), null));
        view.setOnClickListener(listener);
        return view;
    }

    private LinearLayout.LayoutParams row(int top) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, LinearLayout.LayoutParams.WRAP_CONTENT);
        params.topMargin = dp(top);
        return params;
    }

    private LinearLayout.LayoutParams tile(int start, float weight) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, dp(48), weight);
        params.setMarginStart(dp(start));
        return params;
    }
}
