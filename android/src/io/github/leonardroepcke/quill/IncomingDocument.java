package io.github.leonardroepcke.quill;

final class IncomingDocument {
    final String path;
    final String displayName;
    final boolean temporary;

    private IncomingDocument(String path, String displayName, boolean temporary) {
        this.path = path;
        this.displayName = displayName;
        this.temporary = temporary;
    }

    static IncomingDocument stored(String path) {
        return new IncomingDocument(path, "", false);
    }

    static IncomingDocument copied(String path, String displayName) {
        return new IncomingDocument(path, displayName, true);
    }

    static IncomingDocument unreadable(String displayName) {
        return new IncomingDocument("", displayName, false);
    }
}
