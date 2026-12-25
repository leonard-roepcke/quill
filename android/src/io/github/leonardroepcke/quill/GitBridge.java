package io.github.leonardroepcke.quill;

import android.content.Context;
import java.io.File;
import java.net.URISyntaxException;
import java.time.LocalDate;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.locks.ReentrantLock;
import org.eclipse.jgit.transport.URIish;

public final class GitBridge {
    private static final long BUSY_SECONDS = 5;
    private static final ExecutorService WORKER = Executors.newSingleThreadExecutor();
    private static final ReentrantLock REPOSITORY = new ReentrantLock();
    private static volatile AtomicBoolean current = new AtomicBoolean();
    private static volatile String address = "";
    private static volatile String userName = "";
    private static volatile GitIdentity identity = new GitIdentity("", "");

    private GitBridge() {
    }

    static native void finished(long request, int exitCode, String output, String errors);

    public static void configure(String remoteAddress, String remoteUser, String authorName, String authorEmail) {
        address = remoteAddress;
        userName = remoteUser;
        identity = new GitIdentity(authorName, authorEmail);
    }

    public static void start(Context context, long request, String folder, String[] arguments) {
        final AtomicBoolean cancelled = new AtomicBoolean();
        current = cancelled;
        WORKER.execute(() -> {
            final GitResult result = guarded(context, folder, arguments, cancelled);
            finished(request, result.exitCode, result.output, result.errors);
        });
    }

    public static GitResult runNow(Context context, String folder, String[] arguments) {
        try {
            if (!REPOSITORY.tryLock(BUSY_SECONDS, TimeUnit.SECONDS))
                return GitResult.failure("The previous sync is still running");
        } catch (InterruptedException problem) {
            Thread.currentThread().interrupt();
            return GitResult.failure("Interrupted");
        }
        try {
            return run(context, folder, arguments, new AtomicBoolean());
        } finally {
            REPOSITORY.unlock();
        }
    }

    public static void cancel() {
        current.set(true);
    }

    public static void tidy(Context context, String folder) {
        WORKER.execute(() -> guarded(context, folder, new String[] { "compact" }, new AtomicBoolean()));
    }

    public static boolean saveToken(Context context, String remoteAddress, String token) {
        return TokenVault.save(context, originOf(remoteAddress), token);
    }

    public static boolean hasToken(Context context, String remoteAddress) {
        return TokenVault.has(context, originOf(remoteAddress));
    }

    public static void clearToken(Context context) {
        TokenVault.clear(context);
    }

    private static GitResult guarded(Context context, String folder, String[] arguments, AtomicBoolean cancelled) {
        if (cancelled.get())
            return GitResult.failure("Cancelled");
        REPOSITORY.lock();
        try {
            return run(context, folder, arguments, cancelled);
        } finally {
            REPOSITORY.unlock();
        }
    }

    private static GitResult run(Context context, String folder, String[] arguments, AtomicBoolean cancelled) {
        IsolatedSystemReader.install(new File(context.getFilesDir(), "jgit"));
        final String origin = originOf(address);
        final TokenCredentials credentials = new TokenCredentials(origin, userName,
                () -> TokenVault.load(context, origin));
        return new GitSync(new File(folder), identity, credentials, cancelled::get, LocalDate.now().toString())
                .run(arguments);
    }

    private static String originOf(String remoteAddress) {
        try {
            return remoteAddress.isEmpty() ? "" : TokenCredentials.originOf(new URIish(remoteAddress));
        } catch (URISyntaxException problem) {
            return "";
        }
    }
}
