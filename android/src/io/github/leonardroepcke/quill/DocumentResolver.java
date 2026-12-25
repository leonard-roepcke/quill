package io.github.leonardroepcke.quill;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.provider.MediaStore;
import android.provider.OpenableColumns;
import java.io.BufferedInputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.List;

final class DocumentResolver {
    private static final String EXTERNAL_STORAGE = "com.android.externalstorage.documents";
    private static final String DOWNLOADS = "com.android.providers.downloads.documents";
    private static final String STORAGE_ROOT = "/storage/";
    private static final String PRIMARY_VOLUME = "primary";
    private static final String RAW_PREFIX = "raw:";

    private final Context context;
    private final ContentResolver resolver;

    DocumentResolver(Context context) {
        this.context = context;
        this.resolver = context.getContentResolver();
    }

    IncomingDocument resolve(Uri address) {
        final String name = displayName(address);
        try {
            if (isOwn(address))
                return IncomingDocument.unreadable(name);
            final File stored = storedFile(address);
            if (stored != null)
                return IncomingDocument.stored(stored.getPath());
            if (ContentResolver.SCHEME_FILE.equals(address.getScheme()))
                return IncomingDocument.unreadable(name);
            return IncomingDocument.copied(copy(address).getPath(), name);
        } catch (IOException | RuntimeException problem) {
            return IncomingDocument.unreadable(name);
        }
    }

    private boolean isOwn(Uri address) {
        final String authority = address.getAuthority();
        return authority != null && authority.startsWith(context.getPackageName());
    }

    private File storedFile(Uri address) throws IOException {
        if (ContentResolver.SCHEME_FILE.equals(address.getScheme()))
            return readable(address.getPath());
        if (EXTERNAL_STORAGE.equals(address.getAuthority()))
            return readable(pathOfDocument(DocumentsContract.getDocumentId(address)));
        if (DOWNLOADS.equals(address.getAuthority()))
            return readable(downloadPath(address));
        if (MediaStore.AUTHORITY.equals(address.getAuthority()))
            return readable(column(address, MediaStore.MediaColumns.DATA));
        return matchingFile(address);
    }

    private static String pathOfDocument(String document) {
        final int colon = document.indexOf(':');
        if (colon < 0)
            return null;
        final String volume = document.substring(0, colon);
        final String root = PRIMARY_VOLUME.equals(volume) ? Environment.getExternalStorageDirectory().getPath()
                : STORAGE_ROOT + volume;
        return root + "/" + document.substring(colon + 1);
    }

    private String downloadPath(Uri address) {
        final String document = DocumentsContract.getDocumentId(address);
        if (document.startsWith(RAW_PREFIX))
            return document.substring(RAW_PREFIX.length());
        final String number = document.substring(document.indexOf(':') + 1);
        if (!number.matches("\\d+"))
            return null;
        final Uri media = MediaStore.Downloads.getContentUri(MediaStore.VOLUME_EXTERNAL, Long.parseLong(number));
        return column(media, MediaStore.MediaColumns.DATA);
    }

    private File matchingFile(Uri address) throws IOException {
        final List<String> segments = address.getPathSegments();
        for (int i = 0; i < segments.size(); ++i) {
            final String tail = String.join("/", segments.subList(i, segments.size()));
            final File candidate = readable(("/" + tail).startsWith(STORAGE_ROOT) ? "/" + tail
                    : Environment.getExternalStorageDirectory().getPath() + "/" + tail);
            if (candidate != null && hasContentOf(candidate, address))
                return candidate;
        }
        return null;
    }

    private boolean hasContentOf(File file, Uri address) throws IOException {
        try (InputStream given = new BufferedInputStream(open(address));
                InputStream stored = new BufferedInputStream(Files.newInputStream(file.toPath()))) {
            int expected = given.read();
            while (expected >= 0 && expected == stored.read())
                expected = given.read();
            return expected < 0 && stored.read() < 0;
        }
    }

    private static File readable(String path) throws IOException {
        if (path == null)
            return null;
        final File file = new File(path).getCanonicalFile();
        final boolean usable = file.getPath().startsWith(STORAGE_ROOT) && file.isFile() && file.canRead();
        return usable ? file : null;
    }

    private String displayName(Uri address) {
        final String name = ContentResolver.SCHEME_CONTENT.equals(address.getScheme())
                ? column(address, OpenableColumns.DISPLAY_NAME) : null;
        if (name != null)
            return name;
        return address.getLastPathSegment() == null ? "" : address.getLastPathSegment();
    }

    private String column(Uri address, String name) {
        try (Cursor cursor = resolver.query(address, new String[] { name }, null, null, null)) {
            return cursor != null && cursor.moveToFirst() ? cursor.getString(0) : null;
        } catch (RuntimeException problem) {
            return null;
        }
    }

    private File copy(Uri address) throws IOException {
        final File copy = File.createTempFile("incoming", null, context.getCacheDir());
        try (InputStream content = open(address)) {
            Files.copy(content, copy.toPath(), StandardCopyOption.REPLACE_EXISTING);
            return copy;
        } catch (IOException | RuntimeException problem) {
            copy.delete();
            throw problem;
        }
    }

    private InputStream open(Uri address) throws IOException {
        final InputStream content = resolver.openInputStream(address);
        if (content == null)
            throw new IOException("No content");
        return content;
    }
}
