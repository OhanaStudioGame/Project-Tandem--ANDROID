package com.ethannicholas.mkdd;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.content.res.ColorStateList;
import android.net.Uri;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.widget.Button;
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
import java.util.Locale;

public final class LauncherActivity extends Activity {
    private static final int PICK_GAME = 1;
    private static final int PICK_ISO = 2;
    private static final int SAVE_LOG = 3;
    private static final String DISC = "GM4P01";

    private TextView gameState;
    private TextView isoState;
    private TextView message;
    private Button play;
    private Button log;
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

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(24), dp(24), dp(24), dp(24));

        TextView title = label(26, Color.WHITE);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setText("Tandem Europe");
        page.addView(title);

        page.addView(button(text("1. Choose the game file (.jeu)", "1. Choisir le fichier du jeu (.jeu)"), false, view -> pick(PICK_GAME)), row(20));
        gameState = label(15, Color.rgb(190, 205, 222));
        page.addView(gameState, row(6));

        page.addView(button(text("2. Choose your PAL ISO", "2. Choisir ton ISO PAL"), false, view -> pick(PICK_ISO)), row(18));
        isoState = label(15, Color.rgb(190, 205, 222));
        page.addView(isoState, row(6));

        play = button(text("Play", "Jouer"), true, view -> startActivity(new Intent(this, TandemActivity.class)));
        page.addView(play, row(26));

        log = button(text("Save the log", "Enregistrer le journal"), false, view -> saveLog());
        page.addView(log, row(14));

        message = label(15, Color.rgb(255, 196, 120));
        page.addView(message, row(14));

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackgroundColor(Color.rgb(3, 21, 47));
        scroll.addView(page);
        scroll.setOnApplyWindowInsetsListener((view, insets) -> {
            view.setPadding(insets.getSystemWindowInsetLeft(), insets.getSystemWindowInsetTop(),
                    insets.getSystemWindowInsetRight(), insets.getSystemWindowInsetBottom());
            return insets;
        });
        setContentView(scroll);
        getWindow().getDecorView().setBackgroundColor(Color.rgb(3, 21, 47));
    }

    @Override
    protected void onResume() {
        super.onResume();
        refresh();
        String error = readError();
        if (error != null) {
            message.setText(text("Last start failed: ", "Le dernier lancement a échoué : ") + error);
        }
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

    private Button button(String name, boolean primary, View.OnClickListener action) {
        Button view = new Button(this);
        view.setText(name);
        view.setAllCaps(false);
        view.setTextSize(17);
        view.setGravity(Gravity.CENTER);
        view.setMinHeight(dp(56));
        view.setTextColor(new ColorStateList(new int[][] {{-android.R.attr.state_enabled}, {}},
                new int[] {Color.rgb(120, 136, 156), primary ? Color.rgb(3, 21, 47) : Color.WHITE}));
        GradientDrawable shape = new GradientDrawable();
        shape.setCornerRadius(dp(14));
        shape.setColor(new ColorStateList(new int[][] {{-android.R.attr.state_enabled}, {}},
                new int[] {Color.rgb(18, 38, 66), primary ? Color.rgb(255, 205, 66) : Color.rgb(28, 58, 98)}));
        view.setBackground(new RippleDrawable(ColorStateList.valueOf(Color.argb(70, 255, 255, 255)), shape, null));
        view.setStateListAnimator(null);
        view.setOnClickListener(action);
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

    private boolean gameReady() {
        try {
            return game().isFile() && marker(game()).equals(expectedMarker());
        } catch (IOException e) {
            return false;
        }
    }

    private void refresh() {
        boolean ready = gameReady();
        gameState.setText(copying ? text("Copying…", "Copie en cours…")
                : ready ? text("Ready", "Prêt")
                : game().isFile() ? text("Made for another version of this app. Choose the new one.",
                        "Fait pour une autre version de l'appli. Choisis le nouveau.")
                : text("Not chosen yet", "Pas encore choisi"));
        String iso = preferences().getString("iso_name", null);
        boolean hasIso = iso != null && preferences().getString("iso_uri", null) != null;
        isoState.setText(hasIso ? iso : text("Not chosen yet", "Pas encore choisie"));
        play.setEnabled(ready && hasIso && !copying);
        log.setEnabled(new File(getFilesDir(), "journal.txt").isFile());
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
        intent.setType("*/*");
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(intent, request);
    }

    private void saveLog() {
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("text/plain");
        intent.putExtra(Intent.EXTRA_TITLE, "journal-tandem.txt");
        startActivityForResult(intent, SAVE_LOG);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        message.setText("");
        Uri uri = data.getData();
        if (request == PICK_GAME) importGame(uri);
        else if (request == PICK_ISO) selectIso(uri);
        else if (request == SAVE_LOG) exportLog(uri);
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
                if (outcome != null) message.setText(outcome);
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
            message.setText(text("Could not read this file: ", "Impossible de lire ce fichier : ") + e.getMessage());
            return;
        }
        String id = new String(header, 0, 6, StandardCharsets.ISO_8859_1);
        boolean disc = (header[28] & 255) == 0xC2 && (header[29] & 255) == 0x33
                && (header[30] & 255) == 0x9F && (header[31] & 255) == 0x3D;
        if (!disc) {
            message.setText(text("This is not an uncompressed GameCube ISO.", "Ce n'est pas une ISO GameCube non compressée."));
            return;
        }
        if (!id.equals(DISC)) {
            message.setText(text("This ISO is ", "Cette ISO est ") + id + text(". The European one (", ". Il faut l'européenne (")
                    + DISC + text(") is needed.", ")."));
            return;
        }
        try {
            getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException e) {
            message.setText(text("Pick the ISO from the phone's Files app.", "Choisis l'ISO depuis l'appli Fichiers du téléphone."));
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
            message.setText(text("Could not save the log: ", "Impossible d'enregistrer le journal : ") + e.getMessage());
        }
    }
}
