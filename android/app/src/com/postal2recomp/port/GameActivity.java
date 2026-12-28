package com.postal2recomp.port;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.hardware.input.InputManager;
import android.os.Bundle;
import android.os.Handler;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.Surface;
import android.view.View;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.TextView;
import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;

import com.postal2recomp.port.launcher.Launch;
import port.app.CrashReport;
import port.app.FpsCounter;
import port.app.FpsOverlay;
import port.app.MenuOption;
import port.app.OverlayMenu;
import port.app.PadLayout;
import port.app.PadLayouts;
import port.app.SystemInfo;
import port.app.TouchPad;

/** The game's activity: the launcher starts it with the chosen renderer and folders (Launch), it loads the native
 *  library (the lifted game and the Win32 host), hands it the surface and the userdata folder, and reports the
 *  game's state back to the launcher. A gamepad goes through GameInput, the touch screen
 *  through TouchPad. Over the running game lies the settings menu, OverlayMenu. */
public final class GameActivity extends Activity implements SurfaceHolder.Callback {
    /* The host's entry points (android-win32-d3d9-host, host/android_main.c); PORT_JNI in port_game.h must name
       this package and class. */
    static native void nativeSurface(Surface surface);
    static native int nativeConfigure(int fps, int queryWaitUs, int precacheWaitUs, boolean benchmark);
    static native int nativeStart(String userdata, String renderer, boolean fixedSeed, int renderWidth, int renderHeight, int executionMode);
    static native int nativeStatus();
    static native void nativePause(boolean paused);
    /** Stops the game itself, which nativePause does not: for the settings menu over it. */
    static native void nativeHold(boolean hold);
    /** Changes the frame rate limit while the game runs, with either renderer. */
    static native void nativeFpsLimit(int fps);
    static native void nativeKey(int vk, boolean down);
    static native boolean nativeGamepad(boolean present, int buttons, int leftTrigger, int rightTrigger,
                                        int leftX, int leftY, int rightX, int rightY);
    static native boolean nativePointer(float x, float y, boolean relative);
    static native void nativeButton(boolean down);
    /** The cursor of the game's menus at a fraction of the screen (android/game/play_state.c). */
    static native void nativeMenuPointer(float x, float y);
    static native void nativeMouseWheel(int delta);
    static native boolean nativeEnded();
    static native int nativeTouchPadState();
    static native boolean nativeTouchPad(boolean active, int buttons, int leftTrigger, int rightTrigger,
                                         int lx, int ly, int rx, int ry);
    static native long nativeFrameTimes(int[] intervalsUs);
    static native String nativeGpuStrings();
    /** The picture the PC game shows while it starts, from the player's files (android/game/splash.c); null without one. */
    static native byte[] nativeSplash(boolean paradiseLost);

    private final Handler handler = new Handler();
    private final GameInput input = new GameInput();
    private Launch launch;
    private FrameLayout root;
    private TextView status;
    private ImageView splash;
    private TouchPad touchPad;
    private TouchPad.Options padOptions;
    private OverlayMenu overlay;
    private FpsOverlay fpsOverlay;
    private String fpsCounter;
    private boolean surfaceReady, started;
    private int displayWidth, displayHeight, fpsLimit = 60;
    private static boolean crashHandlerInstalled;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        /* The launcher's crash monitor (port.json: crash_monitor): GameWatchActivity, in a second process that stays
           for the whole game, starts the game and shows the reason after a crash. Off, the game starts here. */
        if (!watched() && GameWatchActivity.wanted(this)) {
            Intent watch = new Intent(this, GameWatchActivity.class);
            if (getIntent().getExtras() != null) watch.putExtras(getIntent().getExtras());
            startActivity(watch);
            finish();
            return;
        }
        setResult(RESULT_OK);
        recordJavaCrashes();
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        root = new FrameLayout(this);
        SurfaceView surface = new SurfaceView(this);
        surface.getHolder().addCallback(this);
        root.addView(surface, new FrameLayout.LayoutParams(-1, -1));
        status = new TextView(this);
        status.setTextColor(0xFFFFFFFF);
        status.setGravity(Gravity.CENTER);
        root.addView(status, new FrameLayout.LayoutParams(-1, -1));
        setContentView(root);
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);

        System.loadLibrary(PortConfig.LIBRARY);
        try {
            launch = Launch.attach(this);   /* before native code: PORT_* in the process environment */
        } catch (RuntimeException noLauncher) {
            android.util.Log.w(PortConfig.LOG_TAG, "launcher: " + noLauncher);
        }
        status.setText(say("Loading…", "Загрузка…", "Wird geladen…", "Wczytywanie…"));
        try {
            PortCrypto.init(getExternalFilesDir(null));
        } catch (IOException error) {
            refuse(say("Game storage: ", "Хранилище игры: ", "Speicher des Spiels: ", "Pamięć gry: ") + error.getMessage());
            return;
        }
        showSplash();
        SystemInfo.gpuStrings = GameActivity::nativeGpuStrings;
        limitFrameRate(android.system.Os.getenv("PORT_OPTION_FPS_LIMIT"));
        createTouchPad();
    }

    /** The game's own start picture until its first frame, whole and with black around it: it is mostly text. */
    private void showSplash() {
        File note = new File(getExternalFilesDir(null), "userdata/" + NEXT_PROGRAM);
        byte[] file = nativeSplash(note.isFile() && System.currentTimeMillis() - note.lastModified() < 60000);
        Bitmap picture = file == null ? null : BitmapFactory.decodeByteArray(file, 0, file.length);
        if (picture == null) return;
        splash = new ImageView(this);
        splash.setScaleType(ImageView.ScaleType.FIT_CENTER);
        splash.setBackgroundColor(0xFF000000);
        splash.setImageBitmap(picture);
        root.addView(splash, 1, new FrameLayout.LayoutParams(-1, -1));
        status.setVisibility(View.GONE);
    }

    private void hideSplash(long fadeMs) {
        if (splash == null) return;
        ImageView shown = splash;
        splash = null;
        shown.animate().alpha(0f).setDuration(fadeMs).withEndAction(() -> root.removeView(shown)).start();
    }

    /** The launcher's fps_limit: a number, or "display" for the highest rate this screen has, and never above that. The
     *  screen is asked for its lowest rate that is not below the limit, so 30 and 40 keep 60 Hz. */
    private void limitFrameRate(String chosen) {
        android.view.Display display = getWindowManager().getDefaultDisplay();
        android.view.Display.Mode current = display.getMode();
        java.util.TreeSet<Integer> rates = new java.util.TreeSet<>();
        for (android.view.Display.Mode mode : display.getSupportedModes())
            if (mode.getPhysicalWidth() == current.getPhysicalWidth() && mode.getPhysicalHeight() == current.getPhysicalHeight())
                rates.add(Math.round(mode.getRefreshRate()));
        int highest = rates.isEmpty() ? 60 : rates.last();
        int wanted = "display".equals(chosen) ? highest : chosen != null && chosen.matches("[0-9]{1,3}") ? Integer.parseInt(chosen) : 60;
        fpsLimit = Math.max(10, Math.min(wanted, highest));
        Integer rate = rates.ceiling(fpsLimit);
        WindowManager.LayoutParams window = getWindow().getAttributes();
        window.preferredRefreshRate = rate != null ? rate : highest;
        getWindow().setAttributes(window);
    }

    /** The on-screen controls (port.json: touch_controls, touch_controls_alpha; in the environment since Launch.attach). */
    private void createTouchPad() {
        TouchPad.Options pad = new TouchPad.Options();
        String mode = android.system.Os.getenv("PORT_OPTION_TOUCH_CONTROLS"), alpha = android.system.Os.getenv("PORT_OPTION_TOUCH_CONTROLS_ALPHA");
        if (mode != null) pad.mode = mode;
        try {
            if (alpha != null) pad.alphaPercent = Integer.parseInt(alpha.trim());
        } catch (NumberFormatException ignored) { }
        pad.camera = TouchPad.CAMERA_SWIPE;
        /* The game shows the weapon, its ammunition and the health in the upper right corner. */
        pad.places = new PadLayout.Places().at("rt", 'r', 222, 'b', 128).circle("rt", 31).at("lt", 'r', 200, 'b', 198).circle("lt", 25)
            .circle("lb", 22).circle("rb", 22);
        android.util.DisplayMetrics screen = new android.util.DisplayMetrics();
        getWindowManager().getDefaultDisplay().getRealMetrics(screen);
        int wide = Math.max(screen.widthPixels, screen.heightPixels), high = Math.min(screen.widthPixels, screen.heightPixels);
        if (wide >= high * 1.75f)
            pad.places.at("lb", 'r', 247, 'b', 47).at("rb", 'r', 189, 'b', 47).at("ls", 'l', 303, 'b', 40).at("rs", 'r', 303, 'b', 40);
        else   // a tablet has no room for that row: LB and RB go to the left of RT, LS and RS stay at their usual places
            pad.places.at("lb", 'r', 282, 'b', 110).at("rb", 'r', 262, 'b', 178);
        pad.lookButtons = TouchPad.LT | TouchPad.RT;
        /* Crouching lasts as long as the button is held, and the thumb has to walk. */
        pad.latch = TouchPad.LTHUMB;
        pad.latchOneTap = true;
        /* The game's menus go back only by B. */
        pad.menuButtons = TouchPad.A | TouchPad.B | TouchPad.DPAD_UP | TouchPad.DPAD_DOWN | TouchPad.DPAD_LEFT | TouchPad.DPAD_RIGHT;
        pad.layouts = new PadLayouts(new File(getExternalFilesDir(null), "userdata/touch-layout.txt"));
        padOptions = pad;
        touchPad = new TouchPad(this, new TouchPad.Host() {
            @Override public int gameState() { return nativeTouchPadState(); }
            @Override public void pad(boolean active, int buttons, int leftTrigger, int rightTrigger, int lx, int ly, int rx, int ry) {
                nativeTouchPad(active, buttons, leftTrigger, rightTrigger, lx, ly, rx, ry);
            }
            @Override public void pointer(float x, float y) { nativeMenuPointer(x, y); }
            @Override public void mouseButton(boolean down) { nativeButton(down); }
            @Override public void mouseWheel(int delta) { nativeMouseWheel(delta); }
            /** The mouse itself: a turn has no top speed, as it would have on the right stick. */
            @Override public boolean look(float dx, float dy, long timeMs) {
                float across = Math.max(1, touchPad.getWidth()), down = Math.max(1, touchPad.getHeight());
                return nativePointer(dx * LOOK_SPEED / across, dy * LOOK_SPEED / down, true);
            }
        }, pad);
        root.addView(touchPad, 1, new FrameLayout.LayoutParams(-1, -1));
        input.setPadUse(touchPad::padUsed);
    }

    /** Screen widths the mouse moves while a finger swipes over one: the view then turns about twice as far as the
     *  finger moves. */
    private static final float LOOK_SPEED = .35f;

    private void startIfReady() {
        if (started || !surfaceReady || displayWidth == 0) return;
        File userdata = new File(getExternalFilesDir(null), "userdata");
        if (!userdata.isDirectory() && !userdata.mkdirs()) {
            refuse(say("Could not create ", "Не удалось создать ", "Konnte nicht angelegt werden: ", "Nie udało się utworzyć ") + userdata);
            return;
        }
        String renderer = launch != null && launch.renderer() != null ? launch.renderer() : "gles";
        int error = nativeConfigure(fpsLimit, getIntent().getIntExtra("queryWaitUs", 0), getIntent().getIntExtra("precacheWaitUs", 50), false);
        /* The game looks for a controller only while it starts, and asks for its state each frame only if it found one: the
           on-screen controls count as one, hidden ones too, so that its menus can be told from play. */
        nativeTouchPad(true, 0, 0, 0, 0, 0, 0, 0);
        input.announce();
        if (error == 0) error = nativeStart(userdata.getAbsolutePath(), renderer, false, displayWidth, displayHeight, 0);
        if (error != 0) {
            refuse(say("Could not start the game thread: ", "Не удалось запустить игровой поток: ",
                "Der Spiel-Thread konnte nicht gestartet werden: ", "Nie udało się uruchomić wątku gry: ") + error);
            return;
        }
        started = true;
        touchPad.start();
        if (launch != null) launch.starting();
        showCounter(android.system.Os.getenv("PORT_OPTION_FPS_COUNTER"));
        handler.post(progress);
    }

    /** Whether the crash monitor started this activity. */
    private boolean watched() { return getIntent().getBooleanExtra(GameWatchActivity.EXTRA_WATCHED, false); }

    /** A Java crash leaves its reason in the crash journal, where the crash monitor reads it. */
    private void recordJavaCrashes() {
        if (crashHandlerInstalled) return;
        Thread.UncaughtExceptionHandler previous = Thread.getDefaultUncaughtExceptionHandler();
        File journal = new File(getExternalFilesDir(null), "userdata/" + PortConfig.CRASH_FILE);
        Thread.setDefaultUncaughtExceptionHandler((thread, error) -> {
            try {
                java.io.StringWriter text = new java.io.StringWriter();
                error.printStackTrace(new java.io.PrintWriter(text));
                CrashReport.write(journal, "Java crash on " + thread.getName() + ":\n" + text);
            } catch (Throwable storageError) { android.util.Log.e(PortConfig.LOG_TAG, "Java crash journal", storageError); }
            if (previous != null) previous.uncaughtException(thread, error);
        });
        crashHandlerInstalled = true;
    }

    /** The FPS counter in one of its modes (fps_counter), in place of the one that shows. */
    private void showCounter(String option) {
        if (fpsOverlay != null) {
            fpsOverlay.stop();
            root.removeView(fpsOverlay);
            fpsOverlay = null;
        }
        fpsCounter = option;
        String renderer = launch != null && launch.renderer() != null ? launch.renderer() : "gles";
        int counter = FpsCounter.mode(option, FpsCounter.OFF);
        if (counter == FpsCounter.OFF) return;
        float scale = FpsCounter.hudScale(getResources().getDisplayMetrics().density);
        if (counter == FpsCounter.FRAME_RATE) fpsOverlay = FpsOverlay.frameRateOnly(this, scale, GameActivity::nativeFrameTimes);
        else fpsOverlay = new FpsOverlay(this, scale, GameActivity::nativeFrameTimes, counter == FpsCounter.SYSTEM
            ? new SystemInfo(this, renderer, displayWidth, displayHeight, fpsLimit,
                getDisplay() != null ? getDisplay().getRefreshRate() : 0) : null);
        root.addView(fpsOverlay, 1, new FrameLayout.LayoutParams(-1, -1));
        if (!menuOpen()) fpsOverlay.start();
    }

    /** The settings menu over the running game (port.json: app.overlayMenu), from the game's first frame on. */
    private void addOverlay() {
        List<MenuOption> entries = new ArrayList<>();
        for (Map<String, Object> option : launch.overlayOptions()) entries.add(MenuOption.of(option));
        overlay = new OverlayMenu(this, launch.language(), launch.overlayStyle(), entries, new OverlayMenu.Host() {
            @Override public boolean opened(boolean open) {
                input.release();
                if (open) touchPad.stop(); else { touchPad.start(); input.announce(); }
                if (fpsOverlay != null) { if (open) fpsOverlay.stop(); else fpsOverlay.start(); }   // not the pause's rate
                nativePause(open);
                nativeHold(open);
                return true;
            }
            @Override public boolean live(String key) {
                switch (key) {
                    case "touch_controls": case "touch_controls_alpha": case "fps_limit": case "fps_counter": return true;
                    default: return false;
                }
            }
            @Override public void apply(String key, String value) {
                switch (key) {
                    case "touch_controls": padOptions.mode = value; break;
                    case "touch_controls_alpha": padOptions.alphaPercent = Integer.parseInt(value); break;
                    case "fps_counter": showCounter(value); return;
                    case "fps_limit":
                        limitFrameRate(value);
                        nativeFpsLimit(fpsLimit);
                        if (FpsCounter.mode(fpsCounter, FpsCounter.OFF) == FpsCounter.SYSTEM) showCounter(fpsCounter);   // it names the limit
                        return;
                    default: return;
                }
                touchPad.apply(padOptions);
            }
            @Override public void save(String key, String value) { launch.setOption(key, value); }
            @Override public boolean preview(String key, boolean on) {
                if (!key.equals("touch_controls_alpha")) return false;
                touchPad.preview(on);
                return true;
            }
            @Override public TouchPad pad() { return touchPad; }
            @Override public void gameKey(KeyEvent event) { GameActivity.this.gameKey(event); }
            @Override public boolean free(int left, int top, int right, int bottom) { return touchPad.free(left, top, right, bottom); }
        });
        root.addView(overlay, new FrameLayout.LayoutParams(-1, -1));
    }

    private boolean menuOpen() { return overlay != null && overlay.isOpen(); }

    /** The game's state twice a second: Integer.MAX_VALUE once a frame was shown, MIN_VALUE while it runs
     *  without one, else its exit code. */
    private final Runnable progress = new Runnable() {
        @Override public void run() {
            int result = nativeEnded() ? 0 : nativeStatus();
            if (result == Integer.MAX_VALUE) {
                status.setVisibility(View.GONE);
                hideSplash(250);
                if (launch != null) launch.firstFrame(root);
                if (overlay == null && launch != null && launch.overlayMenu()) addOverlay();
            } else if (result != Integer.MIN_VALUE) {
                if (result == 0 && launch != null && restart()) return;
                if (result != 0 && watched()) {   /* the crash monitor shows the report; without it the message below stays */
                    setResult(RESULT_FIRST_USER, new Intent().putExtra(GameWatchActivity.EXTRA_EXIT_CODE, result));
                    finish();
                    android.os.Process.killProcess(android.os.Process.myPid());
                    return;
                }
                if (launch != null) launch.exited(result);
                hideSplash(0);
                status.setText(String.format(java.util.Locale.ROOT, say("The game stopped: code %d. Log: userdata/%s",
                    "Игра остановилась: код %d. Журнал: userdata/%s", "Das Spiel wurde beendet: Code %d. Protokoll: userdata/%s",
                    "Gra zatrzymała się: kod %d. Dziennik: userdata/%s"), result, PortConfig.LOG_FILE));
                status.setVisibility(View.VISIBLE);
                return;
            }
            handler.postDelayed(this, 500);
        }
    };

    /** The note the game leaves when the player starts Paradise Lost from the main menu (android/game/program.c). */
    private static final String NEXT_PROGRAM = "next-program";

    /** Has the launcher start the game again at once, in a new process, when the game asked for that. */
    private boolean restart() {
        if (!new File(getExternalFilesDir(null), "userdata/" + NEXT_PROGRAM).isFile()) return false;
        setResult(RESULT_OK, new Intent().putExtra(GameWatchActivity.EXTRA_RESTART, true));
        launch.exiting(0, launch.distribution());
        finishAndRemoveTask();
        android.os.Process.killProcess(android.os.Process.myPid());
        return true;
    }

    /** A message in the launcher's language (the device's without the launcher). */
    private String say(String english, String russian, String german, String polish) {
        String language = launch != null ? launch.language() : java.util.Locale.getDefault().getLanguage();
        switch (language) {
            case "ru": case "uk": case "be": return russian;
            case "de": return german;
            case "pl": return polish;
            default: return english;
        }
    }

    private void refuse(String message) {
        if (launch != null) launch.failed(message);
        hideSplash(0);
        status.setText(message);
        status.setVisibility(View.VISIBLE);
    }

    @Override public void surfaceCreated(SurfaceHolder holder) { nativeSurface(holder.getSurface()); surfaceReady = true; startIfReady(); }
    @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        displayWidth = width;
        displayHeight = height;
        nativeSurface(holder.getSurface());
        startIfReady();
    }
    @Override public void surfaceDestroyed(SurfaceHolder holder) { surfaceReady = false; input.release(); nativeSurface(null); }
    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (!started) return;
        if (focused) input.announce(); else input.release();
    }

    /** A controller that comes is shown to the game at once; one that goes lets go of everything it held. */
    private final InputManager.InputDeviceListener devices = new InputManager.InputDeviceListener() {
        @Override public void onInputDeviceAdded(int id) { if (started) { input.announce(); touchPad.deviceAdded(id); } }
        @Override public void onInputDeviceChanged(int id) { }
        @Override public void onInputDeviceRemoved(int id) { if (started) { input.release(); touchPad.deviceRemoved(); } }
    };

    @Override protected void onResume() {
        super.onResume();
        ((InputManager) getSystemService(INPUT_SERVICE)).registerInputDeviceListener(devices, handler);
        nativePause(menuOpen());
        if (menuOpen()) return;
        if (started) touchPad.start();
        if (fpsOverlay != null) fpsOverlay.start();
    }
    @Override protected void onPause() {
        ((InputManager) getSystemService(INPUT_SERVICE)).unregisterInputDeviceListener(devices);
        if (started) { input.release(); touchPad.stop(); }
        if (fpsOverlay != null) fpsOverlay.stop();
        nativePause(true);
        super.onPause();
    }
    @Override protected void onDestroy() { handler.removeCallbacks(progress); if (overlay != null) nativeHold(false); super.onDestroy(); }

    @Override public boolean dispatchGenericMotionEvent(MotionEvent event) {
        return overlay != null && overlay.motion(event) || started && input.motion(event) || super.dispatchGenericMotionEvent(event);
    }

    /** Gamepad buttons go to the game as XInput (GameInput), keyboard keys as Windows virtual-key codes. */
    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (overlay != null && overlay.key(event)) return true;
        return gameKey(event) || super.dispatchKeyEvent(event);
    }

    private boolean gameKey(KeyEvent event) {
        if (started && input.key(event)) return true;
        int vk = virtualKey(event.getKeyCode());
        if (vk != 0 && started) {
            nativeKey(vk, event.getAction() == KeyEvent.ACTION_DOWN);
            return true;
        }
        return false;
    }

    private static int virtualKey(int keyCode) {
        switch (keyCode) {
            case KeyEvent.KEYCODE_ESCAPE: case KeyEvent.KEYCODE_BACK: return 0x1B;
            case KeyEvent.KEYCODE_ENTER: return 0x0D;
            case KeyEvent.KEYCODE_SPACE: return 0x20;
            case KeyEvent.KEYCODE_DPAD_LEFT: return 0x25;
            case KeyEvent.KEYCODE_DPAD_UP: return 0x26;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return 0x27;
            case KeyEvent.KEYCODE_DPAD_DOWN: return 0x28;
            default:
                if (keyCode >= KeyEvent.KEYCODE_A && keyCode <= KeyEvent.KEYCODE_Z) return 'A' + keyCode - KeyEvent.KEYCODE_A;
                if (keyCode >= KeyEvent.KEYCODE_0 && keyCode <= KeyEvent.KEYCODE_9) return '0' + keyCode - KeyEvent.KEYCODE_0;
                return 0;
        }
    }
}
