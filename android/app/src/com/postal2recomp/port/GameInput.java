package com.postal2recomp.port;

import android.view.InputDevice;
import android.view.InputEvent;
import android.view.KeyEvent;
import android.view.MotionEvent;

import port.app.Gamepads;

/** A physical gamepad, as the game reads it on Windows: XInput controller 0 (GameActivity.nativeGamepad), in the
 *  menus as well as in play, with the game's own bindings (Joy1 to Joy16, JoyX to JoyV in System/User.ini).
 *
 *  The game asks for a controller once, when it creates its window, and turns its controller support on for good
 *  when one answers (UseJoystick and UseXboxJoystick in System/Postal2.ini). So an attached pad is announced before
 *  the game starts. The game never sets a rumble. */
final class GameInput {
    private static final int PAD_UP = 0x0001, PAD_DOWN = 0x0002, PAD_LEFT = 0x0004, PAD_RIGHT = 0x0008;

    /* XINPUT_GAMEPAD: buttons from key events and from a hat D-pad, sticks with Android's y down, analog
       triggers and digital L2/R2. */
    private int keys, hat;
    private float leftX, leftY, rightX, rightY, leftTrigger, rightTrigger, keyLeftTrigger, keyRightTrigger;
    private boolean present;

    /** Told when a controller is really used (a button pressed, a stick or trigger moved well past its rest), with the
     *  device's id: the on-screen controls hide. */
    interface PadUse { void used(int deviceId); }
    private PadUse padUse;
    void setPadUse(PadUse listener) { padUse = listener; }
    private void used(InputEvent event) {
        if (padUse != null && Gamepads.controllerDevice(event.getDevice())) padUse.used(event.getDeviceId());
    }

    private static boolean from(InputEvent event, int source) { return (event.getSource() & source) == source; }

    /** The XINPUT_GAMEPAD wButtons bit of a gamepad key; L2 and R2 are the triggers. */
    private static int button(int key) {
        switch (key) {
            case KeyEvent.KEYCODE_DPAD_UP: return PAD_UP;
            case KeyEvent.KEYCODE_DPAD_DOWN: return PAD_DOWN;
            case KeyEvent.KEYCODE_DPAD_LEFT: return PAD_LEFT;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return PAD_RIGHT;
            case KeyEvent.KEYCODE_BUTTON_START: return 0x0010;
            case KeyEvent.KEYCODE_BUTTON_SELECT: return 0x0020;
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return 0x0040;
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return 0x0080;
            case KeyEvent.KEYCODE_BUTTON_L1: return 0x0100;
            case KeyEvent.KEYCODE_BUTTON_R1: return 0x0200;
            case KeyEvent.KEYCODE_BUTTON_A: case KeyEvent.KEYCODE_DPAD_CENTER: return 0x1000;
            case KeyEvent.KEYCODE_BUTTON_B: return 0x2000;
            case KeyEvent.KEYCODE_BUTTON_X: return 0x4000;
            case KeyEvent.KEYCODE_BUTTON_Y: return 0x8000;
            default: return 0;
        }
    }

    private static float axis(MotionEvent event, int axis) {
        float value = event.getAxisValue(axis);
        return Float.isFinite(value) ? Math.max(-1, Math.min(1, value)) : 0;
    }

    private static int stick(float value) { return Math.round(value * 32767); }

    private void submit() {
        GameActivity.nativeGamepad(present, keys | hat, Math.round(255 * Math.max(leftTrigger, keyLeftTrigger)),
            Math.round(255 * Math.max(rightTrigger, keyRightTrigger)),
            stick(leftX), stick(-leftY), stick(rightX), stick(-rightY));
    }

    /** A gamepad button: true when it was used. */
    boolean key(KeyEvent event) {
        if (!from(event, InputDevice.SOURCE_GAMEPAD) && !from(event, InputDevice.SOURCE_JOYSTICK)) return false;
        int action = event.getAction();
        if (action != KeyEvent.ACTION_DOWN && action != KeyEvent.ACTION_UP) return false;
        boolean down = action == KeyEvent.ACTION_DOWN;
        int key = event.getKeyCode(), bit = button(key);
        if (key == KeyEvent.KEYCODE_BUTTON_L2) keyLeftTrigger = down ? 1 : 0;
        else if (key == KeyEvent.KEYCODE_BUTTON_R2) keyRightTrigger = down ? 1 : 0;
        else if (bit != 0) keys = down ? keys | bit : keys & ~bit;
        else return false;
        present = true;
        submit();
        if (down) used(event);
        return true;
    }

    /** Gamepad sticks, triggers and a D-pad reported as a hat: true when they were used. */
    boolean motion(MotionEvent event) {
        if (!from(event, InputDevice.SOURCE_JOYSTICK) || event.getActionMasked() != MotionEvent.ACTION_MOVE) return false;
        leftX = axis(event, MotionEvent.AXIS_X);
        leftY = axis(event, MotionEvent.AXIS_Y);
        rightX = axis(event, MotionEvent.AXIS_Z);
        rightY = axis(event, MotionEvent.AXIS_RZ);
        if (rightX == 0 && rightY == 0) { rightX = axis(event, MotionEvent.AXIS_RX); rightY = axis(event, MotionEvent.AXIS_RY); }
        leftTrigger = Math.max(0, Math.max(axis(event, MotionEvent.AXIS_LTRIGGER), axis(event, MotionEvent.AXIS_BRAKE)));
        rightTrigger = Math.max(0, Math.max(axis(event, MotionEvent.AXIS_RTRIGGER), axis(event, MotionEvent.AXIS_GAS)));
        float x = axis(event, MotionEvent.AXIS_HAT_X), y = axis(event, MotionEvent.AXIS_HAT_Y);
        hat = (x < -.5f ? PAD_LEFT : x > .5f ? PAD_RIGHT : 0) | (y < -.5f ? PAD_UP : y > .5f ? PAD_DOWN : 0);
        present = true;
        submit();
        float most = Math.max(Math.max(Math.abs(leftX), Math.abs(leftY)), Math.max(Math.abs(rightX), Math.abs(rightY)));
        if (hat != 0 || most >= .5f || leftTrigger >= .5f || rightTrigger >= .5f) used(event);   /* not a stick's drift */
        return true;
    }

    /** Shows an attached controller to the game before its first event (see the class comment). */
    void announce() {
        if (!present && attached()) { present = true; submit(); }
    }

    /** Focus, the surface or a controller is gone: Android sends no further edges, so everything is released. */
    void release() {
        keys = hat = 0;
        leftX = leftY = rightX = rightY = leftTrigger = rightTrigger = keyLeftTrigger = keyRightTrigger = 0;
        if (present) { present = attached(); submit(); }
    }

    private static boolean attached() {
        for (int id : InputDevice.getDeviceIds()) if (Gamepads.controllerDevice(InputDevice.getDevice(id))) return true;
        return false;
    }
}
