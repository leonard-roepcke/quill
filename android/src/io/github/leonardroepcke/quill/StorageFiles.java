package io.github.leonardroepcke.quill;

import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.media.MediaScannerConnection;
import android.net.Uri;
import android.os.Environment;
import android.provider.Settings;

public final class StorageFiles {
    private StorageFiles() {
    }

    public static boolean isGranted() {
        return Environment.isExternalStorageManager();
    }

    public static void request(Context context) {
        final Uri application = Uri.fromParts("package", context.getPackageName(), null);
        if (open(context, new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION, application)))
            return;
        if (open(context, new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION)))
            return;
        open(context, new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, application));
    }

    public static void scan(Context context, String path) {
        MediaScannerConnection.scanFile(context, new String[] { path }, null, null);
    }

    private static boolean open(Context context, Intent intent) {
        try {
            context.startActivity(intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            return true;
        } catch (ActivityNotFoundException | SecurityException problem) {
            return false;
        }
    }
}
