package io.github.leonardroepcke.quill;

import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import java.util.ArrayDeque;
import java.util.Queue;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class IncomingDocuments {
    private static final ExecutorService WORKER = Executors.newSingleThreadExecutor();
    private static final Queue<IncomingDocument> WAITING = new ArrayDeque<>();
    private static boolean listening = false;

    private IncomingDocuments() {
    }

    static native void received(String path, String displayName, boolean temporary);

    static void accept(Context context, Intent intent) {
        final Uri address = addressIn(intent);
        if (address == null)
            return;
        final Context application = context.getApplicationContext();
        WORKER.execute(() -> deliver(new DocumentResolver(application).resolve(address)));
    }

    public static synchronized void listen() {
        listening = true;
        while (!WAITING.isEmpty())
            forward(WAITING.remove());
    }

    private static synchronized void deliver(IncomingDocument document) {
        if (listening)
            forward(document);
        else
            WAITING.add(document);
    }

    private static void forward(IncomingDocument document) {
        received(document.path, document.displayName, document.temporary);
    }

    private static Uri addressIn(Intent intent) {
        if (intent == null || (intent.getFlags() & Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY) != 0)
            return null;
        final Uri address = Intent.ACTION_SEND.equals(intent.getAction()) ? sharedAddress(intent)
                : Intent.ACTION_VIEW.equals(intent.getAction()) ? intent.getData() : null;
        return address != null && isSupported(address) ? address : null;
    }

    @SuppressWarnings("deprecation")
    private static Uri sharedAddress(Intent intent) {
        final Object shared = intent.getParcelableExtra(Intent.EXTRA_STREAM);
        return shared instanceof Uri ? (Uri) shared : null;
    }

    private static boolean isSupported(Uri address) {
        return ContentResolver.SCHEME_CONTENT.equals(address.getScheme())
                || ContentResolver.SCHEME_FILE.equals(address.getScheme());
    }
}
