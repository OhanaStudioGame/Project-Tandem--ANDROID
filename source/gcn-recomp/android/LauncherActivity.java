package com.ethannicholas.mkdd;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.graphics.ImageDecoder;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.text.TextUtils;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.Space;
import android.net.Uri;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.ArrayDeque;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

public final class LauncherActivity extends Activity {
    private static final int PICK_GAME = 1;
    private static final int PICK_ISO = 2;
    private static final int SAVE_LOG = 3;
    private static final int PICK_BACKGROUND = 4;
    private static final int PICK_PACK_ZIP = 5;
    private static final int PICK_PACK_FOLDER = 6;
    private static final int ASK_NETWORK = 7;
    private static final int BACKGROUND_SIDE = 3200;
    private static final String DISC = "GM4P01";

    private static final int INK = Color.rgb(30, 20, 80);
    private static final int GOLD = Color.rgb(255, 200, 48);
    private static final int MINT = Color.rgb(112, 232, 176);

    private Step gameStep;
    private Step isoStep;
    private TextView message;
    private TextView play;
    private TextView multiplayer;
    private Setting sharpness;
    private Setting fill;
    private Setting unlock;
    private Setting vibration, split;
    private Setting item;
    private Setting endless;
    private Setting speed;
    private Setting turbo;
    private Setting invincible;
    private Setting rivals;
    private Setting course;
    private Setting textures;
    private static boolean importing;
    private static int imported;
    private static int packSize = -1;
    private Setting background;
    private Setting restore;
    private Setting log;
    private boolean settings;
    private ImageView scene;
    private Bitmap wallpaper;
    private int wallpaperRequest;
    private String notice = "";
    private boolean copying;

    private static boolean french() {
        return Locale.getDefault().getLanguage().equals("fr");
    }

    private static String text(String en, String fr) {
        return french() ? fr : en;
    }

    private int dp(float value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    private final class Step {
        final LinearLayout view = new LinearLayout(LauncherActivity.this);
        final TextView mark = label(20, INK);
        final TextView state = label(14, Color.rgb(214, 206, 236));
        final TextView action = label(14, GOLD);

        Step(String name, View.OnClickListener listener) {
            view.setGravity(Gravity.CENTER_VERTICAL);
            view.setPadding(dp(14), dp(10), dp(16), dp(10));
            view.setMinimumHeight(dp(64));
            view.setBackground(surface(Color.argb(214, 30, 20, 72), 18, Color.argb(60, 255, 255, 255)));
            view.setOnClickListener(listener);
            mark.setGravity(Gravity.CENTER);
            mark.setTypeface(Typeface.DEFAULT_BOLD);
            view.addView(mark, new LinearLayout.LayoutParams(dp(38), dp(38)));
            LinearLayout texts = new LinearLayout(LauncherActivity.this);
            texts.setOrientation(LinearLayout.VERTICAL);
            TextView title = label(17, Color.WHITE);
            title.setTypeface(Typeface.DEFAULT_BOLD);
            title.setText(name);
            texts.addView(title);
            state.setMaxLines(2);
            state.setEllipsize(TextUtils.TruncateAt.END);
            texts.addView(state);
            LinearLayout.LayoutParams middle = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1);
            middle.setMarginStart(dp(12));
            middle.setMarginEnd(dp(10));
            view.addView(texts, middle);
            action.setTypeface(Typeface.DEFAULT_BOLD);
            view.addView(action);
        }

        void show(boolean done, String number, String detail) {
            mark.setText(done ? "\u2713" : number);
            GradientDrawable circle = new GradientDrawable();
            circle.setShape(GradientDrawable.OVAL);
            circle.setColor(done ? MINT : GOLD);
            mark.setBackground(circle);
            state.setText(detail);
            action.setText(done ? text("Change", "Changer") : text("Choose", "Choisir"));
        }
    }

    private final class Setting {
        final LinearLayout view = new LinearLayout(LauncherActivity.this);
        final TextView value = label(14, GOLD);

        Setting(String name, View.OnClickListener listener) {
            view.setOrientation(LinearLayout.VERTICAL);
            view.setGravity(Gravity.CENTER_VERTICAL);
            view.setPadding(dp(18), dp(8), dp(18), dp(8));
            view.setMinimumHeight(dp(64));
            view.setAccessibilityDelegate(new ButtonRole());
            view.setBackground(new RippleDrawable(ColorStateList.valueOf(Color.argb(70, 255, 255, 255)),
                    surface(Color.argb(214, 30, 20, 72), 18, Color.argb(60, 255, 255, 255)), null));
            view.setOnClickListener(listener);
            TextView title = label(17, Color.WHITE);
            title.setTypeface(Typeface.DEFAULT_BOLD);
            title.setText(name);
            view.addView(title);
            view.addView(value);
        }
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        settings = state != null && state.getBoolean("settings");
        build();
        loadWallpaper();
    }

    @Override
    public void onConfigurationChanged(Configuration configuration) {
        super.onConfigurationChanged(configuration);
        build();
        refresh();
    }

    @Override
    protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        state.putBoolean("settings", settings);
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        if (settings) open(false);
        else super.onBackPressed();
    }

    private void open(boolean showSettings) {
        settings = showSettings;
        notice = "";
        build();
        refresh();
    }

    private void build() {
        boolean wide = getResources().getConfiguration().orientation == Configuration.ORIENTATION_LANDSCAPE;
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(INK);
        scene = new ImageView(this);
        scene.setScaleType(ImageView.ScaleType.CENTER_CROP);
        scene.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        root.addView(scene, new FrameLayout.LayoutParams(-1, -1));

        ImageView logo = new ImageView(this);
        logo.setImageResource(drawable("launcher_logo"));
        logo.setAdjustViewBounds(true);
        logo.setContentDescription("Ohana Turbo");

        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        gameStep = new Step(text("Game file", "Fichier du jeu"), view -> pick(PICK_GAME));
        if (!settings) panel.addView(gameStep.view, row(0));
        isoStep = new Step(text("PAL disc", "Disque PAL"), view -> pick(PICK_ISO));
        if (!settings) panel.addView(isoStep.view, row(10));
        message = label(15, Color.WHITE);
        message.setPadding(dp(14), dp(10), dp(14), dp(10));
        message.setBackground(surface(Color.rgb(176, 34, 66), 14, 0));
        if (settings) panel.addView(settingsTitle(), row(0));
        panel.addView(message, row(10));
        notice(notice);

        play = label(24, INK);
        play.setText(text("PLAY", "JOUER"));
        play.setTypeface(Typeface.create("sans-serif-black", Typeface.BOLD_ITALIC));
        play.setLetterSpacing(.06f);
        play.setGravity(Gravity.CENTER);
        play.setMinHeight(dp(66));
        play.setClickable(true);
        play.setFocusable(true);
        play.setAccessibilityDelegate(new ButtonRole());
        play.setOnClickListener(view -> startActivity(new Intent(this, TandemActivity.class)));
        if (!settings) panel.addView(play, row(14));

        if (settings) buildSettings(panel, wide);
        else {
            multiplayer = tool(text("Multiplayer (Wi-Fi)", "Jouer à plusieurs (Wi-Fi)"), view -> startMultiplayer());
            multiplayer.setTextColor(GOLD);
            multiplayer.setTypeface(Typeface.DEFAULT_BOLD);
            TextView options = tool(text("Settings", "Réglages"), view -> open(true));
            LinearLayout line = new LinearLayout(this);
            line.addView(multiplayer, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1.7f));
            LinearLayout.LayoutParams right = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.MATCH_PARENT, 1);
            right.setMarginStart(dp(10));
            line.addView(options, right);
            panel.addView(line, row(12));
        }
        showWallpaper();

        LinearLayout page = new LinearLayout(this);
        page.setPadding(dp(20), dp(wide ? 12 : 28), dp(20), dp(12));
        if (wide) {
            page.setGravity(Gravity.CENTER_VERTICAL);
            LinearLayout.LayoutParams left = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1.1f);
            left.gravity = Gravity.TOP;
            left.setMarginEnd(dp(28));
            if (!settings) page.addView(logo, left);
            page.addView(panel, new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1));
        } else {
            page.setOrientation(LinearLayout.VERTICAL);
            LinearLayout.LayoutParams top = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            if (!settings) {
                page.addView(logo, top);
                Space space = new Space(this);
                page.addView(space, new LinearLayout.LayoutParams(1, 0, 1));
            }
            page.addView(panel, row(settings ? 0 : 16));
        }
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setVerticalScrollBarEnabled(false);
        scroll.addView(page);
        scroll.setOnApplyWindowInsetsListener((view, insets) -> {
            int left = insets.getSystemWindowInsetLeft();
            int top = insets.getSystemWindowInsetTop();
            int right = insets.getSystemWindowInsetRight();
            if (insets.getDisplayCutout() != null) {
                left = Math.max(left, insets.getDisplayCutout().getSafeInsetLeft());
                top = Math.max(top, insets.getDisplayCutout().getSafeInsetTop());
                right = Math.max(right, insets.getDisplayCutout().getSafeInsetRight());
            }
            view.setPadding(left, top, right, insets.getSystemWindowInsetBottom());
            return insets;
        });
        root.addView(scroll, new FrameLayout.LayoutParams(-1, -1));
        setContentView(root);
    }

    private void openMultiplayer() {
        startActivity(new Intent(this, TandemActivity.class).putExtra(TandemActivity.MULTIPLAYER, true));
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request != ASK_NETWORK) return;
        if (TandemActivity.localNetworkAllowed(this)) {
            openMultiplayer();
            return;
        }
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(text("Local network blocked", "Réseau local bloqué"))
                .setMessage(text("Android stops this game from reaching the other phones. In the next screen, open Permissions, then allow Nearby devices.",
                        "Android empêche le jeu de joindre les autres téléphones. Dans l'écran suivant, ouvre Autorisations, puis autorise Appareils à proximité."))
                .setPositiveButton(text("Open", "Ouvrir"), (dialog, which) -> startActivity(new Intent(
                        android.provider.Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", getPackageName(), null))))
                .setNegativeButton(text("Cancel", "Annuler"), null).show();
    }

    private void startMultiplayer() {
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(text("Multiplayer", "Jouer à plusieurs"))
                .setMessage(text("1. Put every phone on the same Wi-Fi, or on the hotspot of one of them.\n\n"
                                + "2. On each phone, tap Start here.\n\n"
                                + "3. On the game's title screen, each player picks the LAN line of the menu.\n\n"
                                + "4. Wait until the game counts everybody, then only one player presses A.\n\n"
                                + "Cheats are off and everything is unlocked. Pick the same choice (50 or 60 Hz) on every phone.",
                        "1. Mets tous les téléphones sur le même Wi-Fi, ou sur le partage de connexion de l'un d'eux.\n\n"
                                + "2. Sur chaque téléphone, appuie ici sur Démarrer.\n\n"
                                + "3. À l'écran titre du jeu, chaque joueur choisit la ligne LAN du menu.\n\n"
                                + "4. Attends que le jeu ait compté tout le monde, puis un seul joueur appuie sur A.\n\n"
                                + "Les triches sont coupées et tout est débloqué. Fais le même choix (50 ou 60 Hz) sur tous les téléphones."))
                .setPositiveButton(text("Start", "Démarrer"), (dialog, which) -> {
                    if (TandemActivity.localNetworkAllowed(this)) openMultiplayer();
                    else requestPermissions(new String[] {TandemActivity.LOCAL_NETWORK}, ASK_NETWORK);
                })
                .setNegativeButton(text("Cancel", "Annuler"), null).show();
    }

    private View settingsTitle() {
        LinearLayout line = new LinearLayout(this);
        line.setGravity(Gravity.CENTER_VERTICAL);
        TextView back = tool(text("\u2039  Back", "\u2039  Retour"), view -> open(false));
        back.setTextColor(GOLD);
        back.setTypeface(Typeface.DEFAULT_BOLD);
        back.setPadding(dp(20), 0, dp(24), 0);
        line.addView(back);
        TextView title = label(24, Color.WHITE);
        title.setTypeface(Typeface.create("sans-serif-black", Typeface.BOLD_ITALIC));
        title.setShadowLayer(dp(4), 0, dp(1), Color.argb(200, 0, 0, 0));
        title.setText(text("Settings", "Réglages"));
        title.setPadding(dp(18), 0, dp(6), 0);
        line.addView(title);
        return line;
    }

    private void buildSettings(LinearLayout panel, boolean wide) {
        sharpness = new Setting(text("Picture", "Image"), view -> {
            preferences().edit().putInt("picture_scale", (preferences().getInt("picture_scale", 1) + 1) % 3).commit();
            showSettings();
        });
        fill = new Setting(text("Game menus", "Menus du jeu"), view -> {
            preferences().edit().putInt("menu_fill", (preferences().getInt("menu_fill", 0) + 1) % 3).commit();
            showSettings();
        });
        unlock = new Setting(text("Unlock everything", "Tout débloquer"), view -> {
            preferences().edit().putBoolean("unlock_all", !preferences().getBoolean("unlock_all", false)).commit();
            showSettings();
        });
        split = new Setting(text("Screen for 2 players", "Écran partagé à 2"), view -> {
            boolean beside = preferences().getInt("split", 0) == 1;
            if (!beside && !gameHasSplit()) {
                new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                        .setTitle(text("Side by side", "Côte à côte"))
                        .setMessage(text("This needs the new game file (.jeu). Import it on the home page, step 1, then come back here.",
                                "Il faut le nouveau fichier de jeu (.jeu). Importe-le sur la page d'accueil, étape 1, puis reviens ici."))
                        .setPositiveButton("OK", null).show();
                return;
            }
            preferences().edit().putInt("split", beside ? 0 : 1).commit();
            showSettings();
        });
        vibration = new Setting(text("Vibration", "Vibrations"), view -> {
            int level = (Vibration.level(preferences()) + 1) % Vibration.LEVELS;
            preferences().edit().putInt("vibration", level).commit();
            Vibration.sample(this, level);
            showSettings();
        });
        item = new Setting(text("Item in the boxes", "Objet dans les boîtes"), view -> chooseItem());
        endless = new Setting(text("Endless items", "Objets illimités"), view -> {
            preferences().edit().putBoolean("cheat_endless", !preferences().getBoolean("cheat_endless", false)).commit();
            showSettings();
        });
        speed = new Setting(text("Your kart's speed", "Vitesse de ton kart"), view -> {
            int now = preferences().getInt("cheat_speed", 100);
            preferences().edit().putInt("cheat_speed", now >= 150 ? 100 : now + 25).commit();
            showSettings();
        });
        turbo = new Setting(text("Mini-turbo", "Mini-turbo"), view -> {
            preferences().edit().putInt("cheat_turbo", (preferences().getInt("cheat_turbo", 0) + 1) % 3).commit();
            showSettings();
        });
        invincible = new Setting(text("Invincible", "Invincible"), view -> {
            preferences().edit().putBoolean("cheat_invincible", !preferences().getBoolean("cheat_invincible", false)).commit();
            showSettings();
        });
        rivals = new Setting(text("Opponents", "Adversaires"), view -> {
            int now = preferences().getInt("cheat_rivals", 100);
            preferences().edit().putInt("cheat_rivals", now >= 120 ? 100 : now + 10).commit();
            showSettings();
        });
        course = new Setting(text("First Grand Prix track", "Premier circuit du Grand Prix"), view -> chooseCourse());
        boolean[] shown = {preferences().getBoolean("frame_counter", true)};
        Setting[] counter = new Setting[1];
        Runnable describe = () -> counter[0].value.setText(shown[0] ? text("Shown", "Affiché") : text("Hidden", "Caché"));
        counter[0] = new Setting(text("FPS counter", "Compteur FPS"), view -> {
            shown[0] = !shown[0];
            preferences().edit().putBoolean("frame_counter", shown[0]).commit();
            describe.run();
        });
        describe.run();
        textures = new Setting(text("HD textures", "Textures HD"), view -> choosePack());
        Setting buttons = new Setting(text("Touch buttons", "Boutons tactiles"),
                view -> startActivity(new Intent(this, ControlsActivity.class)));
        buttons.value.setText(text("Position, size and style", "Position, taille et style"));
        background = new Setting(text("Wallpaper", "Fond d'écran"), view -> pick(PICK_BACKGROUND));
        restore = new Setting(text("Original wallpaper", "Fond d'origine"), view -> restoreWallpaper());
        restore.value.setText(text("Bring it back", "Le remettre"));
        log = new Setting(text("Log", "Journal"), view -> saveLog());
        log.value.setText(text("Save the last game's log", "Enregistrer celui de la dernière partie"));
        addTiles(panel, wide, new Setting[][] {{sharpness, fill}, {counter[0], textures}, {buttons, vibration}, {split, background}, {restore, log}});
        TextView cheats = label(20, Color.WHITE);
        cheats.setTypeface(Typeface.DEFAULT_BOLD);
        cheats.setShadowLayer(dp(4), 0, dp(1), Color.argb(200, 0, 0, 0));
        cheats.setText(text("Cheats", "Triches"));
        panel.addView(cheats, row(22));
        TextView everyone = label(14, Color.WHITE);
        everyone.setShadowLayer(dp(4), 0, dp(1), Color.argb(200, 0, 0, 0));
        everyone.setText(text("For every player on this phone. In a race, each player changes their own item with L1.",
                "Pour tous les joueurs sur ce téléphone. En course, chacun change son objet avec L1."));
        panel.addView(everyone, row(2));
        addTiles(panel, wide, new Setting[][] {{course, unlock}, {item, endless}, {invincible, turbo}, {speed, rivals}});
        showSettings();
    }

    private void addTiles(LinearLayout panel, boolean wide, Setting[][] pairs) {
        for (Setting[] pair : pairs) {
            if (!wide) {
                for (Setting setting : pair) panel.addView(setting.view, row(10));
                continue;
            }
            LinearLayout line = new LinearLayout(this);
            for (int i = 0; i < pair.length; i++) {
                LinearLayout.LayoutParams params = tile(i == 0 ? 0 : 10);
                params.height = LinearLayout.LayoutParams.MATCH_PARENT;
                line.addView(pair[i].view, params);
            }
            panel.addView(line, row(10));
        }
    }

    private static String courseName(int course) {
        String[] names = french() ? new String[] {"Circuit Luigi", "Plage Peach", "Baby Park", "Désert Sec Sec",
                "Pont Champignon", "Circuit Mario", "Paquebot Daisy", "Stade Waluigi",
                "Royaume Sorbet", "Ville Champignon", "Circuit Yoshi", "Montagne DK",
                "Colisée Wario", "Jungle Dino Dino", "Château de Bowser", "Route Arc-en-ciel"}
                : new String[] {"Luigi Circuit", "Peach Beach", "Baby Park", "Dry Dry Desert",
                "Mushroom Bridge", "Mario Circuit", "Daisy Cruiser", "Waluigi Stadium",
                "Sherbet Land", "Mushroom City", "Yoshi Circuit", "DK Mountain",
                "Wario Colosseum", "Dino Dino Jungle", "Bowser's Castle", "Rainbow Road"};
        String[] cups = french() ? new String[] {"Coupe Champignon", "Coupe Fleur", "Coupe Étoile", "Coupe Spéciale"}
                : new String[] {"Mushroom Cup", "Flower Cup", "Star Cup", "Special Cup"};
        if (course < 1 || course > names.length) return text("Normal order", "Ordre normal");
        return names[course - 1] + " (" + cups[(course - 1) / 4] + ")";
    }

    private void chooseCourse() {
        String[] names = new String[17];
        for (int i = 0; i < names.length; i++) names[i] = courseName(i);
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(text("First track of its cup", "Premier circuit de sa coupe"))
                .setSingleChoiceItems(names, preferences().getInt("cheat_course", 0), (dialog, choice) -> {
                    preferences().edit().putInt("cheat_course", choice).commit();
                    showSettings();
                    dialog.dismiss();
                })
                .setNegativeButton(text("Cancel", "Annuler"), null).show();
    }

    private void chooseItem() {
        String[] names = new String[Items.ORDER.length + 1];
        int now = 0;
        for (int i = 0; i < names.length; i++) {
            int kind = i == 0 ? -1 : Items.ORDER[i - 1];
            names[i] = Items.name(kind);
            if (kind == preferences().getInt("cheat_item", -1)) now = i;
        }
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(text("Item in the boxes", "Objet dans les boîtes"))
                .setSingleChoiceItems(names, now, (dialog, choice) -> {
                    preferences().edit().putInt("cheat_item", choice == 0 ? -1 : Items.ORDER[choice - 1]).commit();
                    showSettings();
                    dialog.dismiss();
                })
                .setNegativeButton(text("Cancel", "Annuler"), null).show();
    }

    private TextView tool(String name, View.OnClickListener listener) {
        TextView view = label(15, Color.WHITE);
        view.setText(name);
        view.setGravity(Gravity.CENTER);
        view.setMinHeight(dp(48));
        view.setPadding(dp(6), 0, dp(6), 0);
        view.setAccessibilityDelegate(new ButtonRole());
        view.setBackground(new RippleDrawable(ColorStateList.valueOf(Color.argb(70, 255, 255, 255)),
                surface(Color.argb(190, 30, 20, 72), 14, 0), null));
        view.setOnClickListener(listener);
        return view;
    }

    private LinearLayout.LayoutParams tile(int start) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1);
        params.setMarginStart(dp(start));
        return params;
    }

    private void showSettings() {
        String[] scales = {text("Normal", "Normale"), text("Sharp (x2)", "Nette (x2)"), text("Very sharp (x3)", "Très nette (x3)")};
        sharpness.value.setText(scales[preferences().getInt("picture_scale", 1)]);
        String[] fills = {text("Blurred sides", "Côtés floutés"), text("Stretched", "Image étirée"), text("Black bars", "Bandes noires")};
        fill.value.setText(fills[preferences().getInt("menu_fill", 0)]);
        split.value.setText(preferences().getInt("split", 0) == 1 && gameHasSplit() ? text("Side by side", "Côte à côte")
                : text("One above the other", "L'un au-dessus de l'autre"));
        String[] levels = {text("Off", "Non"), text("Light", "Légères"), text("Medium", "Moyennes"), text("Strong", "Fortes")};
        vibration.value.setText(levels[Vibration.level(preferences())]);
        showPack();
        boolean on = preferences().getBoolean("unlock_all", false);
        unlock.value.setText(on ? text("Yes", "Oui") : text("No", "Non"));
        unlock.value.setTextColor(on ? MINT : GOLD);
        int kind = preferences().getInt("cheat_item", -1);
        item.value.setText(Items.name(kind));
        item.value.setTextColor(kind >= 0 ? MINT : GOLD);
        boolean refill = preferences().getBoolean("cheat_endless", false);
        endless.value.setText(refill ? text("Yes", "Oui") : text("No", "Non"));
        endless.value.setTextColor(refill ? MINT : GOLD);
        int fast = preferences().getInt("cheat_speed", 100);
        speed.value.setText(fast >= 150 ? text("Very fast (+50%)", "Très rapide (+50 %)")
                : fast > 100 ? text("Fast (+25%)", "Rapide (+25 %)") : text("Normal", "Normale"));
        speed.value.setTextColor(fast > 100 ? MINT : GOLD);
        int boost = preferences().getInt("cheat_turbo", 0);
        String[] boosts = {text("Normal", "Normal"), text("Strong (x2)", "Puissant (x2)"), text("Very strong (x3)", "Très puissant (x3)")};
        turbo.value.setText(boosts[boost]);
        turbo.value.setTextColor(boost > 0 ? MINT : GOLD);
        boolean shield = preferences().getBoolean("cheat_invincible", false);
        invincible.value.setText(shield ? text("Yes", "Oui") : text("No", "Non"));
        invincible.value.setTextColor(shield ? MINT : GOLD);
        int others = preferences().getInt("cheat_rivals", 100);
        rivals.value.setText(others >= 120 ? text("Very fast (+20%)", "Très rapides (+20 %)")
                : others > 100 ? text("Fast (+10%)", "Rapides (+10 %)") : text("Normal", "Normaux"));
        rivals.value.setTextColor(others > 100 ? MINT : GOLD);
        int first = preferences().getInt("cheat_course", 0);
        course.value.setText(courseName(first));
        course.value.setTextColor(first > 0 ? MINT : GOLD);
    }

    private File packFolder() {
        return new File(getFilesDir(), "hd-textures");
    }

    private void showPack() {
        if (!settings || textures == null) return;
        if (!importing && packSize < 0) {
            textures.value.setText("\u2026");
            new Thread(() -> {
                String[] files = packFolder().list();
                runOnUiThread(() -> {
                    packSize = files == null ? 0 : files.length;
                    showPack();
                });
            }).start();
            return;
        }
        boolean on = preferences().getBoolean("hd_textures", true);
        textures.value.setTextColor(!importing && packSize > 0 && on ? MINT : GOLD);
        if (importing) textures.value.setText(text("Importing: ", "Import en cours : ") + imported);
        else if (packSize == 0) textures.value.setText(text("No pack", "Aucun pack"));
        else textures.value.setText((on ? text("On", "Activées") : text("Off", "Désactivées")) + " (" + packSize + ")");
    }

    private void choosePack() {
        if (importing || packSize < 0) return;
        boolean on = preferences().getBoolean("hd_textures", true);
        String zip = text("Import a .zip file", "Importer un fichier .zip");
        String folder = text("Import a folder", "Importer un dossier");
        String[] choices = packSize == 0 ? new String[] {zip, folder}
                : new String[] {zip, folder, on ? text("Turn off", "Désactiver") : text("Turn on", "Activer"), text("Delete the pack", "Supprimer le pack")};
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(text("HD textures", "Textures HD"))
                .setItems(choices, (dialog, choice) -> {
                    if (choice == 0) pick(PICK_PACK_ZIP);
                    else if (choice == 1) startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), PICK_PACK_FOLDER);
                    else if (choice == 2) {
                        preferences().edit().putBoolean("hd_textures", !on).commit();
                        showPack();
                    } else deletePack();
                })
                .setNegativeButton(text("Cancel", "Annuler"), null).show();
    }

    private static void deleteFolder(File folder) {
        File[] files = folder.listFiles();
        if (files != null) for (File file : files) deleteFolder(file);
        folder.delete();
    }

    private void deletePack() {
        packSize = -1;
        textures.value.setText("\u2026");
        new Thread(() -> {
            deleteFolder(packFolder());
            runOnUiThread(this::showPack);
        }).start();
    }

    private static String textureName(String path) {
        String name = path.substring(Math.max(path.lastIndexOf('/'), path.lastIndexOf('\\')) + 1).toLowerCase(Locale.ROOT);
        return name.matches("tex1_[a-z0-9_$]+\\.(png|dds)") && !name.contains("_mip") ? name : null;
    }

    private void saveTexture(InputStream input, File folder, String name) throws IOException {
        File target = new File(folder, name);
        if (target.exists()) return;
        if (folder.getUsableSpace() < 300L << 20)
            throw new IOException(text("not enough free space", "plus assez de place sur le téléphone"));
        try (FileOutputStream output = new FileOutputStream(target)) {
            copy(input, output);
        }
        imported++;
        if (imported % 25 == 0) runOnUiThread(this::showPack);
    }

    private void importFolder(Uri tree, File folder) throws IOException {
        ArrayDeque<String> pending = new ArrayDeque<>();
        pending.add(DocumentsContract.getTreeDocumentId(tree));
        String[] columns = {DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE};
        while (!pending.isEmpty()) {
            Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, pending.poll());
            try (Cursor cursor = getContentResolver().query(children, columns, null, null, null)) {
                while (cursor != null && cursor.moveToNext()) {
                    String id = cursor.getString(0);
                    if (DocumentsContract.Document.MIME_TYPE_DIR.equals(cursor.getString(2))) {
                        pending.add(id);
                        continue;
                    }
                    String name = cursor.getString(1) == null ? null : textureName(cursor.getString(1));
                    if (name == null) continue;
                    try (InputStream input = getContentResolver().openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, id))) {
                        if (input != null) saveTexture(input, folder, name);
                    }
                }
            }
        }
    }

    private void importPack(Uri uri, boolean fromFolder) {
        importing = true;
        imported = 0;
        File part = new File(getFilesDir(), "hd-textures.part");
        new Thread(() -> {
            String error = null;
            try {
                deleteFolder(part);
                if (!part.mkdirs()) throw new IOException("mkdirs");
                if (fromFolder) importFolder(uri, part);
                else {
                    int entries = 0;
                    try (InputStream file = getContentResolver().openInputStream(uri);
                         ZipInputStream input = new ZipInputStream(new java.io.BufferedInputStream(file, 1 << 16))) {
                        for (ZipEntry entry; (entry = input.getNextEntry()) != null; entries++) {
                            String name = entry.isDirectory() ? null : textureName(entry.getName());
                            if (name != null) saveTexture(input, part, name);
                        }
                    }
                    if (entries == 0) error = text("This is not a .zip file. For a .7z or .rar, extract it first, then use \u201cImport a folder\u201d.",
                            "Ce n'est pas un fichier .zip. Pour un .7z ou un .rar, décompresse-le d'abord, puis choisis « Importer un dossier ».");
                }
                if (error == null && imported == 0) error = text("No Dolphin texture (tex1_\u2026 .png or .dds) found in there.",
                        "Aucune texture Dolphin (tex1_\u2026 en .png ou .dds) trouvée là-dedans.");
                if (error == null) {
                    deleteFolder(packFolder());
                    if (!part.renameTo(packFolder())) throw new IOException("renameTo");
                }
            } catch (IOException | RuntimeException e) {
                error = text("Import failed: ", "L'import a échoué : ") + e.getMessage();
            }
            deleteFolder(part);
            String outcome = error;
            runOnUiThread(() -> {
                importing = false;
                packSize = -1;
                if (outcome == null) preferences().edit().putBoolean("hd_textures", true).commit();
                else if (!isDestroyed()) notice(outcome);
                showPack();
            });
        }).start();
        showPack();
    }

    private File wallpaperFile() {
        return new File(getFilesDir(), "launcher-background.jpg");
    }

    private void showWallpaper() {
        if (wallpaper == null) scene.setImageResource(drawable("launcher_scene"));
        else scene.setImageBitmap(wallpaper);
        if (!settings) return;
        background.value.setText(wallpaper == null ? text("Original", "D'origine") : text("Your picture", "Ton image"));
        restore.view.setVisibility(wallpaper == null ? View.GONE : View.VISIBLE);
    }

    private void loadWallpaper() {
        File file = wallpaperFile();
        if (!file.isFile()) return;
        int request = ++wallpaperRequest;
        new Thread(() -> {
            Bitmap bitmap = BitmapFactory.decodeFile(file.getPath());
            runOnUiThread(() -> {
                if (isDestroyed() || request != wallpaperRequest || bitmap == null) return;
                wallpaper = bitmap;
                showWallpaper();
            });
        }).start();
    }

    private void restoreWallpaper() {
        wallpaperRequest++;
        wallpaperFile().delete();
        wallpaper = null;
        notice("");
        showWallpaper();
    }

    private void saveWallpaper(Uri uri) {
        int request = ++wallpaperRequest;
        new Thread(() -> {
            Bitmap bitmap = null;
            File part = new File(getFilesDir(), "launcher-background-" + request + ".part");
            try {
                bitmap = ImageDecoder.decodeBitmap(ImageDecoder.createSource(getContentResolver(), uri), (decoder, info, source) -> {
                    decoder.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE);
                    int side = Math.max(info.getSize().getWidth(), info.getSize().getHeight());
                    if (side > BACKGROUND_SIDE) {
                        float scale = BACKGROUND_SIDE / (float) side;
                        decoder.setTargetSize(Math.max(1, Math.round(info.getSize().getWidth() * scale)),
                                Math.max(1, Math.round(info.getSize().getHeight() * scale)));
                    }
                });
                try (FileOutputStream output = new FileOutputStream(part)) {
                    if (!bitmap.compress(Bitmap.CompressFormat.JPEG, 92, output)) throw new IOException("compress");
                }
            } catch (IOException | RuntimeException | OutOfMemoryError e) {
                android.util.Log.w("OhanaTurbo", "wallpaper", e);
                bitmap = null;
            }
            Bitmap result = bitmap;
            runOnUiThread(() -> {
                boolean current = !isDestroyed() && request == wallpaperRequest;
                boolean saved = current && result != null && part.renameTo(wallpaperFile());
                part.delete();
                if (!current) return;
                if (saved) {
                    wallpaper = result;
                    showWallpaper();
                } else {
                    notice(text("This picture could not be used. Try another one.",
                            "Impossible d'utiliser cette image. Essaie avec une autre."));
                }
            });
        }).start();
    }

    private static final class ButtonRole extends View.AccessibilityDelegate {
        @Override
        public void onInitializeAccessibilityNodeInfo(View host, AccessibilityNodeInfo info) {
            super.onInitializeAccessibilityNodeInfo(host, info);
            info.setClassName("android.widget.Button");
        }
    }

    private int drawable(String name) {
        return getResources().getIdentifier(name, "drawable", getPackageName());
    }

    private GradientDrawable surface(int color, int radius, int border) {
        GradientDrawable shape = new GradientDrawable();
        shape.setCornerRadius(dp(radius));
        shape.setColor(color);
        if (border != 0) shape.setStroke(dp(1), border);
        return shape;
    }

    private void notice(String value) {
        notice = value;
        message.setText(value);
        message.setVisibility(value.isEmpty() ? View.GONE : View.VISIBLE);
    }

    private void enablePlay(boolean enabled) {
        play.setEnabled(enabled);
        play.setTextColor(enabled ? INK : Color.rgb(190, 182, 214));
        if (multiplayer != null) {
            multiplayer.setEnabled(enabled);
            multiplayer.setTextColor(enabled ? GOLD : Color.rgb(190, 182, 214));
        }
        GradientDrawable shape = enabled
                ? new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                        new int[] {Color.rgb(255, 233, 110), Color.rgb(255, 158, 32)})
                : surface(Color.argb(214, 52, 42, 92), 20, 0);
        shape.setCornerRadius(dp(20));
        if (enabled) shape.setStroke(dp(3), Color.WHITE);
        play.setBackground(new RippleDrawable(ColorStateList.valueOf(Color.argb(90, 255, 255, 255)), shape, null));
    }

    @Override
    protected void onResume() {
        super.onResume();
        refresh();
        String error = readError();
        if (error != null) notice(text("Last start failed: ", "Le dernier lancement a échoué : ") + error);
    }

    private LinearLayout.LayoutParams row(int top) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        params.topMargin = dp(top);
        return params;
    }

    private TextView label(int size, int color) {
        TextView view = new TextView(this);
        view.setTextSize(size);
        view.setTextColor(color);
        return view;
    }

    private SharedPreferences preferences() {
        return getSharedPreferences("tandem", MODE_PRIVATE);
    }

    private File game() {
        return new File(getFilesDir(), "game.so");
    }

    private String expectedMarker() {
        try {
            ApplicationInfo info = getPackageManager().getApplicationInfo(getPackageName(), PackageManager.GET_META_DATA);
            return "TANDEM:" + info.metaData.getString("tandem.abi") + "\n";
        } catch (PackageManager.NameNotFoundException e) {
            return "";
        }
    }

    private static String marker(File file) throws IOException {
        try (RandomAccessFile input = new RandomAccessFile(file, "r")) {
            byte[] tail = new byte[(int) Math.min(31, input.length())];
            input.seek(input.length() - tail.length);
            input.readFully(tail);
            return new String(tail, StandardCharsets.ISO_8859_1);
        }
    }

    // Game files made since two players can play side by side say so just before their marker.
    private boolean gameHasSplit() {
        byte[] word = new byte[6];
        try (RandomAccessFile input = new RandomAccessFile(game(), "r")) {
            if (input.length() < 37) return false;
            input.seek(input.length() - 37);
            input.readFully(word);
            return "SPLIT1".equals(new String(word, StandardCharsets.ISO_8859_1));
        } catch (IOException e) {
            return false;
        }
    }

    private boolean gameReady() {
        try {
            return game().isFile() && marker(game()).equals(expectedMarker());
        } catch (IOException e) {
            return false;
        }
    }

    private void refresh() {
        boolean ready = gameReady();
        gameStep.show(ready && !copying, "1", copying ? text("Copying\u2026", "Copie en cours\u2026")
                : ready ? text("Ready", "Prêt")
                : game().isFile() ? text("Made for another version of this app", "Fait pour une autre version de l'appli")
                : "tandem-europe.jeu");
        String iso = preferences().getString("iso_name", null);
        boolean hasIso = iso != null && preferences().getString("iso_uri", null) != null;
        isoStep.show(hasIso, "2", hasIso ? iso : text("Your .iso file", "Ton fichier .iso"));
        enablePlay(ready && hasIso && !copying);
        if (settings) log.view.setVisibility(new File(getFilesDir(), "journal.txt").isFile() ? View.VISIBLE : View.GONE);
    }

    private String readError() {
        File file = new File(getFilesDir(), "error.txt");
        if (!file.isFile()) return null;
        try (FileInputStream input = new FileInputStream(file)) {
            byte[] bytes = new byte[2000];
            int count = input.read(bytes);
            return count > 0 ? new String(bytes, 0, count, StandardCharsets.UTF_8) : null;
        } catch (IOException e) {
            return null;
        } finally {
            file.delete();
        }
    }

    private void pick(int request) {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType(request == PICK_BACKGROUND ? "image/*" : "*/*");
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(intent, request);
    }

    private void saveLog() {
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("text/plain");
        intent.putExtra(Intent.EXTRA_TITLE, "journal-ohana-turbo.txt");
        startActivityForResult(intent, SAVE_LOG);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        notice("");
        Uri uri = data.getData();
        if (request == PICK_GAME) importGame(uri);
        else if (request == PICK_ISO) selectIso(uri);
        else if (request == SAVE_LOG) exportLog(uri);
        else if (request == PICK_BACKGROUND) saveWallpaper(uri);
        else if (request == PICK_PACK_ZIP || request == PICK_PACK_FOLDER) importPack(uri, request == PICK_PACK_FOLDER);
        refresh();
    }

    private static void copy(InputStream input, OutputStream output) throws IOException {
        byte[] block = new byte[1 << 16];
        for (int count; (count = input.read(block)) > 0; ) output.write(block, 0, count);
    }

    private void importGame(Uri uri) {
        if (copying) return;
        copying = true;
        File part = new File(getFilesDir(), "game.part");
        String expected = expectedMarker();
        new Thread(() -> {
            String error = null;
            try {
                part.delete();
                try (InputStream input = getContentResolver().openInputStream(uri);
                     FileOutputStream output = new FileOutputStream(part)) {
                    if (input == null) throw new IOException("openInputStream");
                    copy(input, output);
                    output.getFD().sync();
                }
                String found = marker(part);
                if (!found.startsWith("TANDEM:")) {
                    error = text("This is not a game file (.jeu).", "Ce n'est pas un fichier de jeu (.jeu).");
                } else if (!found.equals(expected)) {
                    error = text("This game file is for another version of the app.",
                            "Ce fichier de jeu est prévu pour une autre version de l'appli.");
                } else {
                    part.setReadOnly();
                    game().delete();
                    if (!part.renameTo(game())) throw new IOException("renameTo");
                }
            } catch (IOException | SecurityException e) {
                error = text("Copy failed: ", "La copie a échoué : ") + e.getMessage();
            }
            part.delete();
            String outcome = error;
            runOnUiThread(() -> {
                copying = false;
                if (outcome != null) notice(outcome);
                refresh();
            });
        }).start();
    }

    private void selectIso(Uri uri) {
        byte[] header = new byte[32];
        try (ParcelFileDescriptor file = getContentResolver().openFileDescriptor(uri, "r");
             FileInputStream input = new FileInputStream(file.getFileDescriptor())) {
            int count = 0;
            while (count < header.length) {
                int read = input.read(header, count, header.length - count);
                if (read < 0) break;
                count += read;
            }
        } catch (IOException | RuntimeException e) {
            notice(text("Could not read this file: ", "Impossible de lire ce fichier : ") + e.getMessage());
            return;
        }
        String id = new String(header, 0, 6, StandardCharsets.ISO_8859_1);
        boolean disc = (header[28] & 255) == 0xC2 && (header[29] & 255) == 0x33
                && (header[30] & 255) == 0x9F && (header[31] & 255) == 0x3D;
        if (!disc) {
            notice(text("This is not an uncompressed GameCube ISO.", "Ce n'est pas une ISO GameCube non compressée."));
            return;
        }
        if (!id.equals(DISC)) {
            notice(text("This ISO is ", "Cette ISO est ") + id + text(". The European one (", ". Il faut l'européenne (")
                    + DISC + text(") is needed.", ")."));
            return;
        }
        try {
            getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException e) {
            notice(text("Pick the ISO from the phone's Files app.", "Choisis l'ISO depuis l'appli Fichiers du téléphone."));
            return;
        }
        String name = "ISO";
        try (Cursor cursor = getContentResolver().query(uri, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) name = cursor.getString(0);
        } catch (RuntimeException e) {
            name = "ISO";
        }
        preferences().edit().putString("iso_uri", uri.toString()).putString("iso_name", name).commit();
    }

    private void exportLog(Uri uri) {
        try (OutputStream output = getContentResolver().openOutputStream(uri)) {
            for (String name : new String[] {"journal.txt", "panic.txt"}) {
                File file = new File(getFilesDir(), name);
                if (!file.isFile()) continue;
                output.write(("=== " + name + "\n").getBytes(StandardCharsets.UTF_8));
                try (FileInputStream input = new FileInputStream(file)) {
                    copy(input, output);
                }
            }
            Toast.makeText(this, text("Log saved", "Journal enregistré"), Toast.LENGTH_LONG).show();
        } catch (IOException | RuntimeException e) {
            notice(text("Could not save the log: ", "Impossible d'enregistrer le journal : ") + e.getMessage());
        }
    }
}
