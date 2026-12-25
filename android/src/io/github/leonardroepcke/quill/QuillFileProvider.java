package io.github.leonardroepcke.quill;

import androidx.core.content.FileProvider;

public final class QuillFileProvider extends FileProvider {
    static String authority(android.content.Context context) {
        return context.getPackageName() + ".files";
    }
}
