package org.bodriodroid.je8086;

import android.app.Application;

import java.io.File;

/**
 * Creates the JE-8086 data folders and tells the native AAP plugin where
 * they are, before any plugin instance is created by AudioPluginService.
 *
 * Data dir: <external-files>/je8086/ with roms/ and banks/ inside, i.e.
 * Android/data/org.bodriodroid.je8086/files/je8086/roms/ on the device,
 * reachable over USB or a file manager. No ROM is bundled with the app.
 */
public class Je8086Application extends Application {

    static {
        System.loadLibrary("je8086-aap");
    }

    private static native void nativeSetDataDir(String path);

    public static File dataDir(android.content.Context context) {
        File base = context.getExternalFilesDir(null);
        if (base == null) {
            base = context.getFilesDir();
        }
        return new File(base, "je8086");
    }

    @Override
    public void onCreate() {
        super.onCreate();
        File dir = dataDir(this);
        //noinspection ResultOfMethodCallIgnored
        new File(dir, "roms").mkdirs();
        //noinspection ResultOfMethodCallIgnored
        new File(dir, "banks").mkdirs();
        nativeSetDataDir(dir.getAbsolutePath());
    }
}
