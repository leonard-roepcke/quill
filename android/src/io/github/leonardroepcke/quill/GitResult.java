package io.github.leonardroepcke.quill;

public final class GitResult {
    public final int exitCode;
    public final String output;
    public final String errors;

    private GitResult(int exitCode, String output, String errors) {
        this.exitCode = exitCode;
        this.output = output;
        this.errors = errors;
    }

    static GitResult success(String output) {
        return new GitResult(0, output, "");
    }

    static GitResult failure(String errors) {
        return new GitResult(1, "", errors);
    }
}
