package com.ethannicholas.mkdd;

import android.app.NativeActivity;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.net.Uri;
import android.net.wifi.WifiManager;
import android.hardware.input.InputManager;
import android.os.Handler;
import android.os.Looper;
import android.view.InputDevice;
import android.os.Bundle;
import android.os.Build;
import android.os.Environment;
import android.os.ParcelFileDescriptor;
import android.provider.MediaStore;
import android.provider.Settings;

public class TandemActivity extends NativeActivity {
    static {
        System.loadLibrary("mkdd");
    }

    private static final int ISO_REQUEST = 18001;
    private static final int EOS_CONFIG_REQUEST = 18002;

    static final String MULTIPLAYER = "multiplayer";
    static final String LOCAL_NETWORK = "android.permission.ACCESS_LOCAL_NETWORK";

    static boolean localNetworkAllowed(android.content.Context context) {
        return Build.VERSION.SDK_INT < 37 ||
                context.checkSelfPermission(LOCAL_NETWORK) == android.content.pm.PackageManager.PERMISSION_GRANTED;
    }

    private InputManager inputManager;
    private boolean multiplayer;
    private WifiManager.WifiLock wifi;
    private WifiManager.MulticastLock multicast;
    private final Handler messages = new Handler(Looper.getMainLooper());
    private String shown = "";
    private final Runnable network = new Runnable() {
        @Override public void run() {
            String state = nativeLanState();
            if (!state.equals(shown) && !state.equals("-1")) {
                shown = state;
                android.widget.Toast.makeText(TandemActivity.this, describe(state), android.widget.Toast.LENGTH_LONG).show();
            }
            messages.postDelayed(this, 1000);
        }
    };
    private final Vibration[] vibrations = new Vibration[4];
    private final int[] players = {-1, -1, -1, -1};
    private final Runnable watchPlayers = new Runnable() {
        @Override public void run() {
            if (!focused) return;
            if (playersMoved()) startVibration();
            messages.postDelayed(this, 1000);
        }
    };
    private boolean focused;
    private final InputManager.InputDeviceListener controllers = new InputManager.InputDeviceListener() {
        @Override public void onInputDeviceAdded(int id) { publishControllerPresence(); }
        @Override public void onInputDeviceChanged(int id) { controllerChanged(id); }
        @Override public void onInputDeviceRemoved(int id) { controllerChanged(id); }
    };

    @Override
    protected void onCreate(Bundle state) {
        if (getPackageName().endsWith(".turniptest"))
            setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        try {
            android.system.Os.setenv("GCN_LANGUAGE", languageCode(), true);
            android.system.Os.setenv("OHANA_MENU_FILL",
                    String.valueOf(getSharedPreferences("tandem", MODE_PRIVATE).getInt("menu_fill", 0)), true);
            android.system.Os.setenv("OHANA_SCALE",
                    String.valueOf(getSharedPreferences("tandem", MODE_PRIVATE).getInt("picture_scale", 1) + 1), true);
            android.content.SharedPreferences chosen = getSharedPreferences("tandem", MODE_PRIVATE);
            android.system.Os.setenv("OHANA_COUNTER", chosen.getBoolean("frame_counter", true) ? "1" : "0", true);
            multiplayer = getIntent().getBooleanExtra(MULTIPLAYER, false);
            boolean cheats = !multiplayer;
            android.system.Os.setenv("OHANA_SPLIT", !multiplayer && chosen.getInt("split", 0) == 1 ? "1" : "0", true);
            android.system.Os.setenv("OHANA_LAN", multiplayer ? "1" : "0", true);
            android.system.Os.setenv("OHANA_LAN_MAC", address(chosen), true);
            android.system.Os.setenv("OHANA_LAN_NAME", Build.MODEL == null ? "" : Build.MODEL, true);
            android.system.Os.setenv("OHANA_LAN_ACCESS", Build.VERSION.SDK_INT + (localNetworkAllowed(this) ? " allowed" : " refused"), true);
            android.system.Os.setenv("OHANA_UNLOCK", multiplayer || chosen.getBoolean("unlock_all", false) ? "1" : "0", true);
            android.system.Os.setenv("OHANA_ITEM", String.valueOf(cheats ? chosen.getInt("cheat_item", -1) : -1), true);
            android.system.Os.setenv("OHANA_ENDLESS", cheats && chosen.getBoolean("cheat_endless", false) ? "1" : "0", true);
            android.system.Os.setenv("OHANA_SPEED", String.valueOf(cheats ? chosen.getInt("cheat_speed", 100) : 100), true);
            android.system.Os.setenv("OHANA_TURBO", String.valueOf(cheats ? chosen.getInt("cheat_turbo", 0) : 0), true);
            android.system.Os.setenv("OHANA_INVINCIBLE", cheats && chosen.getBoolean("cheat_invincible", false) ? "1" : "0", true);
            android.system.Os.setenv("OHANA_RIVALS", String.valueOf(cheats ? chosen.getInt("cheat_rivals", 100) : 100), true);
            android.system.Os.setenv("OHANA_COURSE", String.valueOf(cheats ? chosen.getInt("cheat_course", 0) : 0), true);
            java.io.File textures = new java.io.File(getFilesDir(), "hd-textures");
            boolean hd = textures.isDirectory() && getSharedPreferences("tandem", MODE_PRIVATE).getBoolean("hd_textures", true);
            android.system.Os.setenv("MKDD_HD_DIR", textures.getPath(), true);
            android.system.Os.setenv("MKDD_DOLPHIN_HD", hd ? "1" : "0", true);
            TouchButtons buttons = new TouchButtons(getSharedPreferences("tandem", MODE_PRIVATE));
            android.system.Os.setenv("OHANA_TOUCH", buttons.nativeLayout(), true);
            buttons.writeAtlas(new java.io.File(getFilesDir(), "touch-buttons.rgba"));
        } catch (android.system.ErrnoException | java.io.IOException e) {
            android.util.Log.w("OhanaTurbo", "start", e);
        }
        for (int i = 0; i < vibrations.length; ++i) {
            final int port = i;
            vibrations[i] = new Vibration(Vibration.level(getSharedPreferences("tandem", MODE_PRIVATE)), new Vibration.Motor() {
                @Override public long time() { return nativeMotorTime(port); }
                @Override public void log(String line) { nativeVibrationLog("player " + (port + 1) + ": " + line); }
            });
        }
        super.onCreate(state);
        inputManager = (InputManager) getSystemService(INPUT_SERVICE);
        inputManager.registerInputDeviceListener(controllers, new Handler(Looper.getMainLooper()));
        publishControllerPresence();
    }

    private static String address(android.content.SharedPreferences preferences) {
        String saved = preferences.getString("lan_address", null);
        if (saved != null) return saved;
        byte[] part = new byte[3];
        new java.security.SecureRandom().nextBytes(part);
        String address = String.format(java.util.Locale.ROOT, "00:09:bf:%02x:%02x:%02x", part[0] & 0xFF, part[1] & 0xFF, part[2] & 0xFF);
        preferences.edit().putString("lan_address", address).commit();
        return address;
    }

    private static String describe(String state) {
        boolean french = java.util.Locale.getDefault().getLanguage().equals("fr");
        if (state.equals("blocked")) return french ? "Android bloque le réseau pour ce jeu : vérifie ses autorisations"
                : "Android blocks the network for this game: check its permissions";
        String[] parts = state.split(" ", 2);
        if (parts.length < 2) return french ? "Pas de Wi-Fi ni de partage de connexion" : "No Wi-Fi or hotspot";
        int others = Integer.parseInt(parts[0]);
        String count = others == 0 ? (french ? "Aucun autre téléphone pour l'instant" : "No other phone yet")
                : others == 1 ? (french ? "1 autre téléphone trouvé" : "1 other phone found")
                : others + (french ? " autres téléphones trouvés" : " other phones found");
        return count + "\n" + (french ? "Ce téléphone : " : "This phone: ") + parts[1];
    }

    private void holdWifi() {
        if (!multiplayer) return;
        messages.removeCallbacks(network);
        messages.postDelayed(network, 1500);
        try {
            WifiManager manager = (WifiManager) getApplicationContext().getSystemService(WIFI_SERVICE);
            if (wifi == null) {
                wifi = manager.createWifiLock(Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q
                        ? WifiManager.WIFI_MODE_FULL_LOW_LATENCY : WifiManager.WIFI_MODE_FULL_HIGH_PERF, "ohana-turbo");
                wifi.setReferenceCounted(false);
                multicast = manager.createMulticastLock("ohana-turbo");
                multicast.setReferenceCounted(false);
            }
            wifi.acquire();
            multicast.acquire();
        } catch (RuntimeException e) {
            android.util.Log.w("OhanaTurbo", "wifi", e);
        }
    }

    private void releaseWifi() {
        messages.removeCallbacks(network);
        if (wifi != null && wifi.isHeld()) wifi.release();
        if (multicast != null && multicast.isHeld()) multicast.release();
    }

    private static String languageCode() {
        switch (java.util.Locale.getDefault().getLanguage()) {
            case "de": return "1";
            case "fr": return "2";
            case "es": return "3";
            case "it": return "4";
            default: return "0";
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        holdWifi();
        publishControllerPresence();
    }

    @Override
    protected void onPause() {
        stopVibration();
        releaseWifi();
        super.onPause();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        focused = hasFocus;
        if (hasFocus) startVibration();
        else stopVibration();
    }

    private boolean playersMoved() {
        boolean moved = false;
        for (int port = 0; port < players.length; ++port) {
            int device = nativePlayer(port);
            moved |= device != players[port];
            players[port] = device;
        }
        return moved;
    }

    private void stopVibration() {
        messages.removeCallbacks(watchPlayers);
        for (Vibration vibration : vibrations) vibration.stop();
    }

    private void startVibration() {
        stopVibration();
        playersMoved();
        for (int port = 0; port < vibrations.length; ++port) {
            InputDevice controller = players[port] >= 0 ? InputDevice.getDevice(players[port]) : port == 0 ? controller() : null;
            if (controller != null && controller.getVibrator().hasVibrator())
                vibrations[port].start(controller.getVibrator(), "controller");
            else if (port == 0) vibrations[port].start(Vibration.phone(this), "phone");
        }
        messages.postDelayed(watchPlayers, 1000);
    }

    @Override
    protected void onDestroy() {
        inputManager.unregisterInputDeviceListener(controllers);
        super.onDestroy();
    }

    private void controllerChanged(int id) {
        nativeGamepadChanged(id);
        publishControllerPresence();
    }

    private void publishControllerPresence() {
        nativeGamepadPresence(controller() != null);
        nativeGamepads(controllers());
        if (focused) startVibration();
    }

    private InputDevice controller() {
        int[] ids = controllers();
        return ids.length == 0 ? null : inputManager.getInputDevice(ids[0]);
    }

    private int[] controllers() {
        int[] found = new int[16];
        int count = 0;
        for (int id : inputManager.getInputDeviceIds()) {
            InputDevice device = inputManager.getInputDevice(id);
            if (device == null || device.isVirtual()) continue;
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O_MR1 && !device.isEnabled()) continue;
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q && !device.isExternal()) continue;
            if (device.supportsSource(InputDevice.SOURCE_GAMEPAD) ||
                    device.supportsSource(InputDevice.SOURCE_JOYSTICK)) {
                if (count < found.length) found[count++] = id;
            }
        }
        return java.util.Arrays.copyOf(found, count);
    }

    private String nativeLibraryDirectory() {
        return getApplicationInfo().nativeLibraryDir;
    }

    private static float[] gamepadRanges(int id, int source, int[] axes) {
        InputDevice device = InputDevice.getDevice(id);
        if (device == null) return null;
        float[] result = new float[axes.length * 3];
        for (int i = 0; i < axes.length; ++i) {
            InputDevice.MotionRange range = device.getMotionRange(axes[i], source);
            if (range == null) {
                for (InputDevice.MotionRange candidate : device.getMotionRanges()) {
                    if (candidate.getAxis() == axes[i] &&
                            (candidate.getSource() & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK) {
                        range = candidate;
                        break;
                    }
                }
            }
            if (range != null) {
                result[i * 3] = range.getMin();
                result[i * 3 + 1] = range.getMax();
                result[i * 3 + 2] = range.getFlat();
            }
        }
        return result;
    }

    private static native void nativeGamepadChanged(int deviceId);
    private static native void nativeGamepadPresence(boolean connected);
    private static native long nativeMotorTime(int port);
    private static native void nativeGamepads(int[] ids);
    private static native int nativePlayer(int port);
    private static native String nativeLanState();
    private static native void nativeVibrationLog(String line);

    public void openEosConfigPicker() {
        runOnUiThread(new Runnable() {
            @Override public void run() {
                Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("application/json");
                intent.putExtra(Intent.EXTRA_MIME_TYPES, new String[] { "application/json", "text/plain", "*/*" });
                intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
                startActivityForResult(intent, EOS_CONFIG_REQUEST);
            }
        });
    }

    public void openIsoPicker() {
        runOnUiThread(new Runnable() {
            @Override public void run() {
                Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("application/octet-stream");
                intent.putExtra(Intent.EXTRA_MIME_TYPES, new String[] { "application/octet-stream", "application/x-iso9660-image", "*/*" });
                intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
                startActivityForResult(intent, ISO_REQUEST);
            }
        });
    }

    /** Reopen the last ISO only while its SAF grant and descriptor are valid. */
    public boolean openPersistedIso() {
        String saved = getSharedPreferences("tandem", MODE_PRIVATE)
                .getString("iso_uri", null);
        if (saved == null || saved.length() == 0) return false;
        ParcelFileDescriptor pfd = null;
        try {
            Uri uri = Uri.parse(saved);
            pfd = getContentResolver().openFileDescriptor(uri, "r");
            if (pfd == null) throw new IllegalStateException("persisted ISO unavailable");
            nativeIsoSelected(pfd.detachFd(), saved);
            return true;
        } catch (Exception e) {
            if (pfd != null) { try { pfd.close(); } catch (java.io.IOException ignored) {} }
            getSharedPreferences("tandem", MODE_PRIVATE).edit().remove("iso_uri").apply();
            android.util.Log.i("TANDEM-ISO", "ISO persistida indisponivel; abrindo seletor");
            return false;
        }
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == EOS_CONFIG_REQUEST) {
            if (resultCode != RESULT_OK || data == null || data.getData() == null) {
                nativeEosConfigCancelled();
                return;
            }
            Uri uri = data.getData();
            try {
                getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
            } catch (SecurityException ignored) {
                // A transient grant remains valid while the detached FD is consumed.
            }
            ParcelFileDescriptor pfd = null;
            try {
                pfd = getContentResolver().openFileDescriptor(uri, "r");
                if (pfd == null) throw new IllegalStateException("openFileDescriptor returned null");
                nativeEosConfigSelected(pfd.detachFd());
            } catch (Exception e) {
                if (pfd != null) { try { pfd.close(); } catch (java.io.IOException ignored) {} }
                nativeEosConfigCancelled();
            }
            return;
        }
        if (requestCode != ISO_REQUEST) return;
        if (resultCode != RESULT_OK || data == null || data.getData() == null) {
            nativeIsoCancelled();
            return;
        }
        Uri uri = data.getData();
        try {
            getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (SecurityException ignored) {
            // Some providers grant a transient read permission only; keep the FD alive.
        }
        ParcelFileDescriptor pfd = null;
        try {
            pfd = getContentResolver().openFileDescriptor(uri, "r");
            if (pfd == null) throw new IllegalStateException("openFileDescriptor returned null");
            getSharedPreferences("tandem", MODE_PRIVATE).edit()
                    .putString("iso_uri", uri.toString()).apply();
            int fd = pfd.detachFd();
            nativeIsoSelected(fd, uri.toString());
        } catch (Exception e) {
            if (pfd != null) { try { pfd.close(); } catch (java.io.IOException closeError) { android.util.Log.e("TANDEM-ISO", "Erro ao fechar PFD", closeError); } }
            nativeIsoCancelled();
        }
    }

    private static native void nativeIsoSelected(int fd, String displayName);
    private static native void nativeIsoCancelled();
    private static native void nativeEosConfigSelected(int fd);
    private static native void nativeEosConfigCancelled();
}
