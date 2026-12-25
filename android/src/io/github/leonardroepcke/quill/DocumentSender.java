package io.github.leonardroepcke.quill;

import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import java.io.File;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;

public final class DocumentSender {
    private static final String SHARED_DIRECTORY = "shared";

    private DocumentSender() {
    }

    public static boolean send(Context context, String path) {
        final File file = new File(path);
        try {
            final Uri address = addressOf(context, file);
            final Intent intent = new Intent(Intent.ACTION_SEND).setType(typeOf(path))
                    .putExtra(Intent.EXTRA_STREAM, address).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            intent.setClipData(ClipData.newRawUri(file.getName(), address));
            context.startActivity(Intent.createChooser(intent, file.getName()).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
                    .putExtra(Intent.EXTRA_EXCLUDE_COMPONENTS, new ComponentName[] { new ComponentName(context, QuillActivity.class) }));
            return true;
        } catch (IOException | IllegalArgumentException | ActivityNotFoundException problem) {
            return false;
        }
    }

    private static Uri addressOf(Context context, File file) throws IOException {
        try {
            return QuillFileProvider.getUriForFile(context, QuillFileProvider.authority(context), file);
        } catch (IllegalArgumentException outsideSharedPaths) {
            return QuillFileProvider.getUriForFile(context, QuillFileProvider.authority(context), copyOf(context, file));
        }
    }

    private static File copyOf(Context context, File file) throws IOException {
        final File directory = new File(context.getCacheDir(), SHARED_DIRECTORY);
        Files.createDirectories(directory.toPath());
        final File copy = new File(directory, file.getName());
        Files.copy(file.toPath(), copy.toPath(), StandardCopyOption.REPLACE_EXISTING);
        return copy;
    }

    private static String typeOf(String path) {
        return path.toLowerCase(java.util.Locale.ROOT).endsWith(".pdf") ? "application/pdf" : "application/octet-stream";
    }
}
