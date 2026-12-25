package io.github.leonardroepcke.quill;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.List;
import java.util.function.Supplier;
import java.util.stream.Stream;
import org.eclipse.jgit.transport.CredentialItem;
import org.eclipse.jgit.transport.CredentialsProvider;
import org.eclipse.jgit.transport.URIish;

public final class GitSyncTest {
    interface Check {
        void run(Path root) throws Exception;
    }

    private static final String DATE = "2030-01-02";
    private static final String TOKEN = "s3cret-token";
    private static final GitIdentity IDENTITY = new GitIdentity("Quill Test", "test@example.invalid");
    private static final CredentialsProvider NO_CREDENTIALS = new TokenCredentials("", "", () -> null);
    private static int failures = 0;

    private GitSyncTest() {
    }

    public static void main(String[] arguments) throws Exception {
        final Path home = Files.createTempDirectory("quill-jgit");
        IsolatedSystemReader.install(home.toFile());
        check("connects an empty folder", GitSyncTest::connectsEmptyFolder);
        check("connects to an empty remote", GitSyncTest::connectsToEmptyRemote);
        check("connecting keeps local notes", GitSyncTest::connectingKeepsLocalNotes);
        check("follows the remote default branch", GitSyncTest::followsDefaultBranch);
        check("failed connect leaves no repository", GitSyncTest::failedConnectLeavesNothing);
        check("commits and pushes changes and deletions", GitSyncTest::pushesChanges);
        check("pushes what an earlier sync left behind", GitSyncTest::pushesOwedCommits);
        check("fast-forwards", GitSyncTest::fastForwards);
        check("merges different files", GitSyncTest::mergesDifferentFiles);
        check("keeps both versions on conflict", GitSyncTest::keepsBothVersions);
        check("keeps every repeated conflict", GitSyncTest::keepsRepeatedConflicts);
        check("keeps the PDF beside a conflicting sidecar", GitSyncTest::keepsPdfOfConflict);
        check("an edit wins over a deletion", GitSyncTest::editWinsOverDeletion);
        check("integrate commits unsaved work first", GitSyncTest::integrateCommitsFirst);
        check("recovers from a merge that was killed", GitSyncTest::recoversFromKilledMerge);
        check("separates a file from a folder", GitSyncTest::separatesFileFromFolder);
        check("needs an identity", GitSyncTest::needsIdentity);
        check("signs in over HTTP", GitSyncTest::signsIn);
        check("reports a wrong token", GitSyncTest::reportsWrongToken);
        check("never sends the token to another host", GitSyncTest::tokenStaysOnHost);
        check("matches credentials by origin", GitSyncTest::credentialsMatchOrigin);
        check("compacts loose objects", GitSyncTest::compacts);
        delete(home);
        System.out.println(failures == 0 ? "All git sync checks passed" : failures + " git sync checks failed");
        System.exit(failures == 0 ? 0 : 1);
    }

    private static void check(String name, Check check) throws IOException {
        final Path root = Files.createTempDirectory("quill-sync");
        try {
            check.run(root);
            System.out.println("PASS " + name);
        } catch (Exception | AssertionError problem) {
            ++failures;
            System.out.println("FAIL " + name);
            problem.printStackTrace(System.out);
        } finally {
            delete(root);
        }
    }

    private static void connectsEmptyFolder(Path root) throws Exception {
        final String remote = remoteWith(root, "main", "a.quill", "one");
        final Path tablet = root.resolve("tablet");
        connect(tablet, remote);
        fullSync(tablet);
        same("one", read(tablet, "a.quill"));
        same("", git(tablet, "status", "--porcelain"));
        same("origin/main", git(tablet, "rev-parse", "--abbrev-ref", "@{upstream}"));
        same("false", String.valueOf(Files.exists(tablet.resolve(".git.quill-connect"))));
    }

    private static void connectsToEmptyRemote(Path root) throws Exception {
        final String remote = bareRemote(root, "main");
        final Path tablet = root.resolve("tablet");
        write(tablet, "a.quill", "one");
        connect(tablet, remote);
        fullSync(tablet);
        same("a.quill", git(root.resolve("remote.git"), "ls-tree", "-r", "--name-only", "main"));
    }

    private static void connectingKeepsLocalNotes(Path root) throws Exception {
        final String remote = remoteWith(root, "main", "a.quill", "remote", "b.quill", "b");
        final Path tablet = root.resolve("tablet");
        write(tablet, "a.quill", "local");
        write(tablet, "c.quill", "c");
        connect(tablet, remote);
        fullSync(tablet);
        same("local", read(tablet, "a.quill"));
        same("remote", read(tablet, "a (conflict " + DATE + ").quill"));
        same("b", read(tablet, "b.quill"));
        same("4", String.valueOf(git(root.resolve("remote.git"), "ls-tree", "--name-only", "main").lines().count()));
    }

    private static void followsDefaultBranch(Path root) throws Exception {
        final String remote = remoteWith(root, "trunk", "a.quill", "one");
        final Path desktop = root.resolve("desktop");
        git(desktop, "push", "-q", "origin", "trunk:refs/heads/aside");
        final Path tablet = root.resolve("tablet");
        connect(tablet, remote);
        write(tablet, "b.quill", "two");
        fullSync(tablet);
        same("trunk", git(tablet, "branch", "--show-current"));
        git(desktop, "pull", "-q");
        same("two", read(desktop, "b.quill"));
    }

    private static void failedConnectLeavesNothing(Path root) throws Exception {
        final Path tablet = root.resolve("tablet");
        write(tablet, "a.quill", "one");
        final GitResult result = sync(tablet, "connect", root.resolve("missing.git").toUri().toString());
        same("1", String.valueOf(result.exitCode));
        try (Stream<Path> files = Files.list(tablet)) {
            same("1", String.valueOf(files.count()));
        }
    }

    private static void pushesChanges(Path root) throws Exception {
        final Path tablet = connectedTablet(root);
        write(tablet, "folder/new note.quill", "new");
        Files.delete(tablet.resolve("b.quill"));
        expect(tablet, "add", "-A");
        same("b.quill|folder/new note.quill", expect(tablet, "diff", "--cached").replace('\0', '|'));
        expect(tablet, "commit", "-m", "notes: test");
        expect(tablet, "push");
        same("", expect(tablet, "diff", "--cached"));
        final Path desktop = root.resolve("desktop");
        git(desktop, "pull", "-q");
        same("new", read(desktop, "folder/new note.quill"));
        same("false", String.valueOf(Files.exists(desktop.resolve("b.quill"))));
        same("Quill Test <test@example.invalid> notes: test", git(desktop, "log", "-1", "--format=%an <%ae> %s"));
    }

    private static void pushesOwedCommits(Path root) throws Exception {
        final Path tablet = connectedTablet(root);
        write(tablet, "a.quill", "edited");
        expect(tablet, "add", "-A");
        expect(tablet, "commit", "-m", "owed");
        fullSync(tablet);
        same("owed", git(root.resolve("remote.git"), "log", "-1", "--format=%s", "main"));
    }

    private static void fastForwards(Path root) throws Exception {
        final Path tablet = connectedTablet(root);
        final Path desktop = root.resolve("desktop");
        desktopPushes(desktop, "a.quill", "from desktop");
        same("Ma.quill", fullSync(tablet));
        same("from desktop", read(tablet, "a.quill"));
        same(git(desktop, "rev-parse", "HEAD"), git(tablet, "rev-parse", "HEAD"));
        same("", fullSync(tablet));
    }

    private static void mergesDifferentFiles(Path root) throws Exception {
        final Path tablet = connectedTablet(root);
        final Path desktop = root.resolve("desktop");
        desktopPushes(desktop, "a.quill", "from desktop");
        write(tablet, "b.quill", "from tablet");
        same("Ma.quill", fullSync(tablet));
        same("from desktop", read(tablet, "a.quill"));
        git(desktop, "pull", "-q");
        same("from tablet", read(desktop, "b.quill"));
        same("", git(tablet, "status", "--porcelain"));
        same("notes: merge", git(desktop, "log", "-1", "--format=%s"));
    }

    private static void keepsBothVersions(Path root) throws Exception {
        final Path tablet = connectedTablet(root);
        final Path desktop = root.resolve("desktop");
        desktopPushes(desktop, "a.quill", "from desktop");
        write(tablet, "a.quill", "from tablet");
        final String copy = "a (conflict " + DATE + ").quill";
        same("M" + copy + "|C" + copy, fullSync(tablet).replace('\0', '|'));
        same("from tablet", read(tablet, "a.quill"));
        same("from desktop", read(tablet, copy));
        git(desktop, "pull", "-q");
        same("from tablet", read(desktop, "a.quill"));
        same("from desktop", read(desktop, copy));
    }

    private static void keepsRepeatedConflicts(Path root) throws Exception {
        final Path tablet = connectedTablet(root);
        final Path desktop = root.resolve("desktop");
        for (String version : List.of("first", "second")) {
            git(desktop, "pull", "-q");
            desktopPushes(desktop, "a.quill", version);
            write(tablet, "a.quill", "tablet " + version);
            fullSync(tablet);
        }
        same("tablet second", read(tablet, "a.quill"));
        same("first", read(tablet, "a (conflict " + DATE + ").quill"));
        same("second", read(tablet, "a (conflict " + DATE + " 2).quill"));
    }

    private static void keepsPdfOfConflict(Path root) throws Exception {
        final Path tablet = connectedTablet(root);
        final Path desktop = root.resolve("desktop");
        write(desktop, "paper.pdf", "%PDF");
        desktopPushes(desktop, "paper.pdf.quill", "base");
        fullSync(tablet);
        desktopPushes(desktop, "paper.pdf.quill", "desktop");
        write(tablet, "paper.pdf.quill", "tablet");
        fullSync(tablet);
        same("tablet", read(tablet, "paper.pdf.quill"));
        same("desktop", read(tablet, "paper (conflict " + DATE + ").pdf.quill"));
        same("%PDF", read(tablet, "paper (conflict " + DATE + ").pdf"));
    }

    private static void editWinsOverDeletion(Path root) throws Exception {
        final Path tablet = connectedTablet(root);
        final Path desktop = root.resolve("desktop");
        git(desktop, "rm", "-q", "a.quill");
        desktopPushes(desktop, "b.quill", "edited on desktop");
        write(tablet, "a.quill", "edited on tablet");
        Files.delete(tablet.resolve("b.quill"));
        fullSync(tablet);
        same("edited on tablet", read(tablet, "a.quill"));
        same("edited on desktop", read(tablet, "b.quill"));
    }

    private static void integrateCommitsFirst(Path root) throws Exception {
        final Path tablet = connectedTablet(root);
        desktopPushes(root.resolve("desktop"), "a.quill", "from desktop");
        same(GitSync.REMOTE_CHANGES, expect(tablet, "fetch"));
        write(tablet, "a.quill", "drawn during the fetch");
        expect(tablet, "integrate");
        same("drawn during the fetch", read(tablet, "a.quill"));
        same("from desktop", read(tablet, "a (conflict " + DATE + ").quill"));
    }

    private static void recoversFromKilledMerge(Path root) throws Exception {
        final Path tablet = connectedTablet(root);
        final Path desktop = root.resolve("desktop");
        write(desktop, "a.quill", "desktop a");
        write(desktop, "b.quill", "desktop b");
        desktopPushes(desktop, "c.quill", "desktop c");
        write(tablet, "a.quill", "tablet a");
        expect(tablet, "add", "-A");
        expect(tablet, "commit", "-m", "tablet");
        expect(tablet, "fetch");
        write(tablet, "b.quill", "desktop b");
        write(tablet, "a (conflict " + DATE + ").quill", "desktop a");
        write(tablet, "._c.quill123.tmp", "half");
        write(tablet, ".git/index.lock", "");
        GitSync.repairAfterInterruption(tablet.toFile());
        fullSync(tablet);
        same("tablet a", read(tablet, "a.quill"));
        same("desktop a", read(tablet, "a (conflict " + DATE + ").quill"));
        same("desktop b", read(tablet, "b.quill"));
        same("desktop c", read(tablet, "c.quill"));
        same("4", String.valueOf(git(tablet, "ls-files").lines().count()));
    }

    private static void separatesFileFromFolder(Path root) throws Exception {
        final Path tablet = connectedTablet(root);
        desktopPushes(root.resolve("desktop"), "topic", "a file");
        write(tablet, "topic/note.quill", "in a folder");
        fullSync(tablet);
        same("in a folder", read(tablet, "topic/note.quill"));
        same("a file", read(tablet, "topic (conflict " + DATE + ")"));
    }

    private static void needsIdentity(Path root) throws Exception {
        final Path tablet = connectedTablet(root);
        write(tablet, "a.quill", "edited");
        expect(tablet, "add", "-A");
        final GitResult result = new GitSync(tablet.toFile(), new GitIdentity("", ""), NO_CREDENTIALS, () -> false, DATE)
                .run(new String[] { "commit", "-m", "x" });
        same("1", String.valueOf(result.exitCode));
        require(result.errors.contains("author name"), result.errors);
    }

    private static void signsIn(Path root) throws Exception {
        remoteWith(root, "main", "a.quill", "one");
        git(root.resolve("remote.git"), "config", "http.receivepack", "true");
        try (GitHttpServer server = new GitHttpServer(root.toFile(), "tester", TOKEN, null)) {
            final String address = server.address("127.0.0.1") + "/remote.git";
            final Path tablet = root.resolve("tablet");
            final CredentialsProvider credentials = credentialsFor(address, TOKEN);
            require(sync(tablet, credentials, "connect", address));
            fullSync(tablet, credentials);
            write(tablet, "b.quill", "from tablet");
            fullSync(tablet, credentials);
            same("from tablet", git(root.resolve("remote.git"), "show", "main:b.quill"));
            require(!containsText(tablet, TOKEN), "token was written to disk");
        }
    }

    private static void reportsWrongToken(Path root) throws Exception {
        remoteWith(root, "main", "a.quill", "one");
        try (GitHttpServer server = new GitHttpServer(root.toFile(), "tester", TOKEN, null)) {
            final String address = server.address("127.0.0.1") + "/remote.git";
            final GitResult result = sync(root.resolve("tablet"), credentialsFor(address, "wrong-token"), "connect", address);
            same("1", String.valueOf(result.exitCode));
            require(result.errors.startsWith("Sign-in refused"), result.errors);
            require(!result.errors.contains("wrong-token"), "token in message");
        }
    }

    private static void tokenStaysOnHost(Path root) throws Exception {
        remoteWith(root, "main", "a.quill", "one");
        try (GitHttpServer other = new GitHttpServer(root.toFile(), "tester", TOKEN, null);
                GitHttpServer first = new GitHttpServer(root.toFile(), "tester", TOKEN, other.address("localhost"))) {
            final String address = first.address("127.0.0.1") + "/remote.git";
            final GitResult result = sync(root.resolve("tablet"), credentialsFor(address, TOKEN), "connect", address);
            same("1", String.valueOf(result.exitCode));
            same("[]", other.authorizations.toString());
        }
    }

    private static void credentialsMatchOrigin(Path root) throws Exception {
        final CredentialsProvider credentials = credentialsFor("https://git.example.invalid/notes.git", TOKEN);
        same("true", String.valueOf(answers(credentials, "https://GIT.example.invalid:443/other.git")));
        same("false", String.valueOf(answers(credentials, "http://git.example.invalid/notes.git")));
        same("false", String.valueOf(answers(credentials, "https://git.example.invalid:8443/notes.git")));
        same("false", String.valueOf(answers(credentials, "https://git.example.invalid.evil.invalid/notes.git")));
        same("false", String.valueOf(answers(NO_CREDENTIALS, "https://git.example.invalid/notes.git")));
    }

    private static void compacts(Path root) throws Exception {
        final Path tablet = connectedTablet(root);
        for (int i = 0; i < 520; ++i)
            write(tablet, "many/" + i + ".quill", "note " + i);
        fullSync(tablet);
        expect(tablet, "compact");
        require(git(tablet, "count-objects").startsWith("0 objects"), git(tablet, "count-objects"));
        git(tablet, "fsck", "--strict");
        same("note 7", read(tablet, "many/7.quill"));
    }

    private static boolean answers(CredentialsProvider credentials, String address) throws Exception {
        return credentials.get(new URIish(address), new CredentialItem.Username(), new CredentialItem.Password());
    }

    private static CredentialsProvider credentialsFor(String address, String token) throws Exception {
        final Supplier<char[]> secret = token::toCharArray;
        return new TokenCredentials(TokenCredentials.originOf(new URIish(address)), "tester", secret);
    }

    private static Path connectedTablet(Path root) throws Exception {
        final String remote = remoteWith(root, "main", "a.quill", "one", "b.quill", "two");
        final Path tablet = root.resolve("tablet");
        connect(tablet, remote);
        fullSync(tablet);
        return tablet;
    }

    private static void connect(Path tablet, String remote) {
        expect(tablet, "connect", remote);
    }

    private static String fullSync(Path tablet) {
        return fullSync(tablet, NO_CREDENTIALS);
    }

    private static String fullSync(Path tablet, CredentialsProvider credentials) {
        require(sync(tablet, credentials, "add", "-A"));
        if (!require(sync(tablet, credentials, "diff", "--cached")).isEmpty())
            require(sync(tablet, credentials, "commit", "-q", "-m", "notes: tablet"));
        final boolean incoming = !require(sync(tablet, credentials, "fetch")).isEmpty();
        final String changes = incoming ? require(sync(tablet, credentials, "integrate")) : "";
        require(sync(tablet, credentials, "push"));
        return changes;
    }

    private static GitResult sync(Path tablet, String... arguments) {
        return sync(tablet, NO_CREDENTIALS, arguments);
    }

    private static GitResult sync(Path tablet, CredentialsProvider credentials, String... arguments) {
        return new GitSync(tablet.toFile(), IDENTITY, credentials, () -> false, DATE).run(arguments);
    }

    private static String expect(Path tablet, String... arguments) {
        return require(sync(tablet, arguments));
    }

    private static String require(GitResult result) {
        require(result.exitCode == 0, result.errors);
        return result.output;
    }

    private static void require(boolean condition, String message) {
        if (!condition)
            throw new AssertionError(message);
    }

    private static void same(String expected, String actual) {
        require(expected.equals(actual), "expected <" + expected + "> but got <" + actual + ">");
    }

    private static String bareRemote(Path root, String branch) throws Exception {
        final Path remote = root.resolve("remote.git");
        git(root, "init", "-q", "--bare", "-b", branch, remote.toString());
        return remote.toUri().toString();
    }

    private static String remoteWith(Path root, String branch, String... files) throws Exception {
        final String remote = bareRemote(root, branch);
        final Path desktop = root.resolve("desktop");
        Files.createDirectories(desktop);
        git(desktop, "init", "-q", "-b", branch);
        git(desktop, "remote", "add", "origin", remote);
        for (int i = 0; i < files.length; i += 2)
            write(desktop, files[i], files[i + 1]);
        git(desktop, "add", "-A");
        git(desktop, "commit", "-q", "-m", "init");
        git(desktop, "push", "-q", "-u", "origin", branch);
        return remote;
    }

    private static void desktopPushes(Path desktop, String file, String content) throws Exception {
        write(desktop, file, content);
        git(desktop, "add", "-A");
        git(desktop, "commit", "-q", "-m", "desktop");
        git(desktop, "push", "-q");
    }

    private static String git(Path directory, String... arguments) throws Exception {
        final List<String> command = new ArrayList<>(List.of("git", "-c", "user.name=Desktop", "-c",
                "user.email=desktop@example.invalid", "-c", "commit.gpgsign=false", "-c", "pull.rebase=false"));
        command.addAll(List.of(arguments));
        final ProcessBuilder builder = new ProcessBuilder(command).directory(directory.toFile()).redirectErrorStream(true);
        builder.environment().put("GIT_CONFIG_GLOBAL", "/dev/null");
        builder.environment().put("GIT_CONFIG_NOSYSTEM", "1");
        final Process process = builder.start();
        final String output = new String(process.getInputStream().readAllBytes(), StandardCharsets.UTF_8).trim();
        require(process.waitFor() == 0, String.join(" ", command) + ": " + output);
        return output;
    }

    private static void write(Path directory, String file, String content) throws IOException {
        final Path path = directory.resolve(file);
        Files.createDirectories(path.getParent());
        Files.writeString(path, content);
    }

    private static String read(Path directory, String file) throws IOException {
        return Files.readString(directory.resolve(file));
    }

    private static boolean containsText(Path directory, String text) throws IOException {
        try (Stream<Path> files = Files.walk(directory)) {
            for (Path file : files.filter(Files::isRegularFile).toList())
                if (Files.readString(file, StandardCharsets.ISO_8859_1).contains(text))
                    return true;
        }
        return false;
    }

    private static void delete(Path directory) throws IOException {
        org.eclipse.jgit.util.FileUtils.delete(new File(directory.toString()),
                org.eclipse.jgit.util.FileUtils.RECURSIVE | org.eclipse.jgit.util.FileUtils.SKIP_MISSING);
    }
}
