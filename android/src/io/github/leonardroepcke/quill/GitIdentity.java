package io.github.leonardroepcke.quill;

final class GitIdentity {
    final String name;
    final String email;

    GitIdentity(String name, String email) {
        this.name = name;
        this.email = email;
    }

    boolean isComplete() {
        return !name.isEmpty() && !email.isEmpty();
    }
}
