package io.github.leonardroepcke.quill;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.Objects;
import java.util.TreeSet;
import java.util.function.BooleanSupplier;
import org.eclipse.jgit.api.Git;
import org.eclipse.jgit.api.errors.GitAPIException;
import org.eclipse.jgit.diff.DiffEntry;
import org.eclipse.jgit.dircache.DirCacheCheckout;
import org.eclipse.jgit.errors.UnsupportedCredentialItem;
import org.eclipse.jgit.internal.JGitText;
import org.eclipse.jgit.internal.storage.file.FileRepository;
import org.eclipse.jgit.internal.storage.file.GC;
import org.eclipse.jgit.lib.AnyObjectId;
import org.eclipse.jgit.lib.BranchConfig;
import org.eclipse.jgit.lib.CommitBuilder;
import org.eclipse.jgit.lib.Constants;
import org.eclipse.jgit.lib.EmptyProgressMonitor;
import org.eclipse.jgit.lib.ObjectId;
import org.eclipse.jgit.lib.ObjectInserter;
import org.eclipse.jgit.lib.ObjectReader;
import org.eclipse.jgit.lib.PersonIdent;
import org.eclipse.jgit.lib.ProgressMonitor;
import org.eclipse.jgit.lib.Ref;
import org.eclipse.jgit.lib.RefUpdate;
import org.eclipse.jgit.lib.Repository;
import org.eclipse.jgit.lib.StoredConfig;
import org.eclipse.jgit.revwalk.RevCommit;
import org.eclipse.jgit.revwalk.RevWalk;
import org.eclipse.jgit.revwalk.filter.RevFilter;
import org.eclipse.jgit.storage.file.FileRepositoryBuilder;
import org.eclipse.jgit.storage.pack.PackConfig;
import org.eclipse.jgit.transport.CredentialsProvider;
import org.eclipse.jgit.transport.FetchResult;
import org.eclipse.jgit.transport.PushResult;
import org.eclipse.jgit.transport.RefSpec;
import org.eclipse.jgit.transport.RemoteRefUpdate;
import org.eclipse.jgit.treewalk.AbstractTreeIterator;
import org.eclipse.jgit.treewalk.CanonicalTreeParser;
import org.eclipse.jgit.treewalk.EmptyTreeIterator;
import org.eclipse.jgit.util.FileUtils;

final class GitSync {
    static final String REMOTE_CHANGES = "remote-changes";

    private static final String REMOTE = "origin";
    private static final String CONNECTING_DIRECTORY = ".git.quill-connect";
    private static final String DEFAULT_MESSAGE = "notes: update";
    private static final int SOCKET_TIMEOUT_SECONDS = 30;
    private static final long LOOSE_OBJECT_LIMIT = 500;
    private static final long LOOSE_BYTE_LIMIT = 64L << 20;
    private static final long DELTA_MEMORY = 32L << 20;
    private static final int LARGE_FILE = 16 << 20;

    private final File folder;
    private final GitIdentity identity;
    private final CredentialsProvider credentials;
    private final BooleanSupplier cancelled;
    private final String date;

    GitSync(File folder, GitIdentity identity, CredentialsProvider credentials, BooleanSupplier cancelled, String date) {
        this.folder = folder;
        this.identity = identity;
        this.credentials = credentials;
        this.cancelled = cancelled;
        this.date = date;
    }

    static void repairAfterInterruption(File folder) {
        final File directory = new File(folder, Constants.DOT_GIT);
        final boolean interrupted = new File(directory, "index.lock").delete();
        new File(directory, "HEAD.lock").delete();
        deleteLocks(new File(directory, "refs"));
        if (interrupted)
            deleteCheckoutLeftovers(folder);
    }

    private static void deleteLocks(File directory) {
        for (File file : childrenOf(directory)) {
            if (file.isDirectory())
                deleteLocks(file);
            else if (file.getName().endsWith(".lock"))
                file.delete();
        }
    }

    private static void deleteCheckoutLeftovers(File directory) {
        for (File file : childrenOf(directory)) {
            if (file.getName().equals(Constants.DOT_GIT))
                continue;
            if (file.isDirectory())
                deleteCheckoutLeftovers(file);
            else if (file.getName().startsWith("._") && file.getName().endsWith(".tmp"))
                file.delete();
        }
    }

    private static File[] childrenOf(File directory) {
        final File[] children = directory.listFiles();
        return children == null ? new File[0] : children;
    }

    GitResult run(String[] arguments) {
        try {
            return GitResult.success(dispatch(arguments));
        } catch (Exception | LinkageError | OutOfMemoryError problem) {
            return GitResult.failure(describe(problem));
        }
    }

    private String dispatch(String[] arguments) throws IOException, GitAPIException {
        if (arguments[0].equals("connect"))
            return connect(arguments[1]);
        try (Git git = Git.open(folder)) {
            return dispatch(git, arguments);
        }
    }

    private String dispatch(Git git, String[] arguments) throws IOException, GitAPIException {
        switch (arguments[0]) {
        case "add":
            stageAll(git);
            return "";
        case "diff":
            return String.join("\0", stagedFiles(git));
        case "commit":
            commit(git, arguments[arguments.length - 1]);
            return "";
        case "fetch":
            fetch(git);
            return hasRemoteChanges(git.getRepository()) ? REMOTE_CHANGES : "";
        case "integrate":
            return integrate(git);
        case "push":
            push(git);
            return "";
        case "compact":
            compact((FileRepository) git.getRepository());
            return "";
        default:
            throw new IOException("Unknown operation " + arguments[0]);
        }
    }

    private String connect(String address) throws IOException, GitAPIException {
        final File directory = new File(folder, Constants.DOT_GIT);
        if (directory.exists()) {
            try (Git git = Git.open(folder)) {
                configureRemote(git.getRepository(), address);
                fetch(git);
            }
            return "";
        }
        final File connecting = new File(folder, CONNECTING_DIRECTORY);
        FileUtils.delete(connecting, FileUtils.RECURSIVE | FileUtils.SKIP_MISSING);
        try {
            prepareRepository(connecting, address);
            FileUtils.rename(connecting, directory);
        } finally {
            FileUtils.delete(connecting, FileUtils.RECURSIVE | FileUtils.SKIP_MISSING);
        }
        return "";
    }

    private void prepareRepository(File directory, String address) throws IOException, GitAPIException {
        folder.mkdirs();
        try (Repository repository = new FileRepositoryBuilder().setGitDir(directory).setWorkTree(folder).build()) {
            repository.create(false);
            repository.updateRef(Constants.HEAD).link(Constants.R_HEADS + "main");
            configureRemote(repository, address);
            final FetchResult result = fetch(new Git(repository));
            final String branch = defaultBranch(repository, result.getAdvertisedRef(Constants.HEAD));
            repository.updateRef(Constants.HEAD).link(Constants.R_HEADS + branch);
            trackBranch(repository, branch);
        }
    }

    private static void configureRemote(Repository repository, String address) throws IOException {
        final StoredConfig config = repository.getConfig();
        config.unset("core", null, "worktree");
        config.setBoolean("core", null, "bare", false);
        config.setInt("gc", null, "auto", 0);
        config.setString("remote", REMOTE, "url", address);
        config.unset("remote", REMOTE, "pushurl");
        config.setString("remote", REMOTE, "fetch", "+refs/heads/*:refs/remotes/" + REMOTE + "/*");
        config.save();
    }

    private static void trackBranch(Repository repository, String branch) throws IOException {
        final StoredConfig config = repository.getConfig();
        config.setString("branch", branch, "remote", REMOTE);
        config.setString("branch", branch, "merge", Constants.R_HEADS + branch);
        config.save();
    }

    private static String defaultBranch(Repository repository, Ref advertised) throws IOException {
        if (advertised != null && advertised.isSymbolic())
            return Repository.shortenRefName(advertised.getTarget().getName());
        final List<Ref> branches = repository.getRefDatabase().getRefsByPrefix(remotePrefix());
        for (Ref branch : branches)
            if (advertised != null && branch.getObjectId().equals(advertised.getObjectId()))
                return branch.getName().substring(remotePrefix().length());
        return branches.size() == 1 ? branches.get(0).getName().substring(remotePrefix().length()) : "main";
    }

    private static String remotePrefix() {
        return Constants.R_REMOTES + REMOTE + "/";
    }

    private static String upstreamBranch(Repository repository) throws IOException {
        final String configured = new BranchConfig(repository.getConfig(), repository.getBranch()).getMerge();
        return configured == null ? repository.getFullBranch() : configured;
    }

    private static ObjectId remoteTip(Repository repository) throws IOException {
        final String branch = upstreamBranch(repository).substring(Constants.R_HEADS.length());
        final Ref tip = repository.exactRef(remotePrefix() + branch);
        return tip == null ? null : tip.getObjectId();
    }

    private static void stageAll(Git git) throws GitAPIException {
        git.add().addFilepattern(".").call();
        git.add().addFilepattern(".").setUpdate(true).call();
    }

    private static List<String> stagedFiles(Git git) throws IOException, GitAPIException {
        final List<String> files = new ArrayList<>();
        for (DiffEntry change : git.diff().setCached(true).setShowNameAndStatusOnly(true).setOldTree(headTree(git)).call())
            files.add(change.getChangeType() == DiffEntry.ChangeType.DELETE
                    ? change.getOldPath() : change.getNewPath());
        return files;
    }

    private static AbstractTreeIterator headTree(Git git) throws IOException {
        final ObjectId tree = git.getRepository().resolve(Constants.HEAD + "^{tree}");
        if (tree == null)
            return new EmptyTreeIterator();
        try (ObjectReader reader = git.getRepository().newObjectReader()) {
            return new CanonicalTreeParser(null, reader, tree);
        }
    }

    private PersonIdent author() throws IOException {
        if (!identity.isComplete())
            throw new IOException("Enter an author name and email in the sync settings");
        return new PersonIdent(identity.name, identity.email);
    }

    private void commit(Git git, String message) throws IOException, GitAPIException {
        final PersonIdent author = author();
        git.commit().setMessage(message).setAuthor(author).setCommitter(author).setSign(false).setNoVerify(true).call();
    }

    private FetchResult fetch(Git git) throws GitAPIException {
        return git.fetch().setRemote(REMOTE).setCredentialsProvider(credentials).setTimeout(SOCKET_TIMEOUT_SECONDS)
                .setProgressMonitor(monitor()).call();
    }

    private static boolean hasRemoteChanges(Repository repository) throws IOException {
        final ObjectId remote = remoteTip(repository);
        if (remote == null)
            return false;
        final ObjectId local = repository.resolve(Constants.HEAD);
        return local == null || !isAncestor(repository, remote, local);
    }

    private static boolean isAncestor(Repository repository, AnyObjectId older, AnyObjectId newer) throws IOException {
        try (RevWalk walk = new RevWalk(repository)) {
            return walk.isMergedInto(walk.parseCommit(older), walk.parseCommit(newer));
        }
    }

    private String integrate(Git git) throws IOException, GitAPIException {
        final Repository repository = git.getRepository();
        stageAll(git);
        if (!stagedFiles(git).isEmpty())
            commit(git, DEFAULT_MESSAGE);
        if (!hasRemoteChanges(repository))
            return "";
        final ObjectId local = repository.resolve(Constants.HEAD);
        final ObjectId remote = remoteTip(repository);
        if (local == null || isAncestor(repository, local, remote))
            return moveTo(repository, local, remote, List.of());
        return mergeCommits(repository, local, remote);
    }

    private String mergeCommits(Repository repository, ObjectId local, ObjectId remote) throws IOException {
        final TreeMerge.Outcome outcome = TreeMerge.merge(filesAt(repository, mergeBase(repository, local, remote)),
                filesAt(repository, local), filesAt(repository, remote), date);
        try (ObjectInserter inserter = repository.newObjectInserter()) {
            final PersonIdent author = author();
            final CommitBuilder builder = new CommitBuilder();
            builder.setTreeId(TreeMerge.write(outcome.files, inserter));
            builder.setParentIds(local, remote);
            builder.setAuthor(author);
            builder.setCommitter(author);
            builder.setMessage("notes: merge");
            final ObjectId merged = inserter.insert(builder);
            inserter.flush();
            return moveTo(repository, local, merged, outcome.conflictCopies);
        }
    }

    private static ObjectId mergeBase(Repository repository, ObjectId local, ObjectId remote) throws IOException {
        try (RevWalk walk = new RevWalk(repository)) {
            walk.setRevFilter(RevFilter.MERGE_BASE);
            walk.markStart(walk.parseCommit(local));
            walk.markStart(walk.parseCommit(remote));
            return walk.next();
        }
    }

    private static ObjectId treeOf(Repository repository, ObjectId commit) throws IOException {
        if (commit == null)
            return null;
        try (RevWalk walk = new RevWalk(repository)) {
            final RevCommit parsed = walk.parseCommit(commit);
            return parsed.getTree().getId();
        }
    }

    private static Map<String, TreeMerge.Item> filesAt(Repository repository, ObjectId commit) throws IOException {
        return TreeMerge.read(repository, treeOf(repository, commit));
    }

    private static String moveTo(Repository repository, ObjectId from, ObjectId target, List<String> conflictCopies)
            throws IOException {
        final DirCacheCheckout checkout = new DirCacheCheckout(repository, treeOf(repository, from),
                repository.lockDirCache(), treeOf(repository, target));
        checkout.setFailOnConflict(true);
        checkout.checkout();
        final RefUpdate update = repository.updateRef(Constants.HEAD);
        update.setNewObjectId(target);
        update.setExpectedOldObjectId(from == null ? ObjectId.zeroId() : from);
        update.setRefLogMessage("sync", false);
        final RefUpdate.Result result = update.update();
        if (result != RefUpdate.Result.FAST_FORWARD && result != RefUpdate.Result.NEW)
            throw new IOException("Cannot update the branch: " + result);
        return report(filesAt(repository, from), filesAt(repository, target), conflictCopies);
    }

    private static String report(Map<String, TreeMerge.Item> before, Map<String, TreeMerge.Item> after,
            List<String> conflictCopies) {
        final TreeSet<String> paths = new TreeSet<>(before.keySet());
        paths.addAll(after.keySet());
        final List<String> lines = new ArrayList<>();
        for (String path : paths)
            if (!Objects.equals(before.get(path), after.get(path)))
                lines.add("M" + path);
        for (String path : conflictCopies)
            lines.add("C" + path);
        return String.join("\0", lines);
    }

    private void push(Git git) throws IOException, GitAPIException {
        final Repository repository = git.getRepository();
        final ObjectId local = repository.resolve(Constants.HEAD);
        if (local == null || local.equals(remoteTip(repository)))
            return;
        final RefSpec branch = new RefSpec(repository.getFullBranch() + ":" + upstreamBranch(repository));
        for (PushResult result : git.push().setRemote(REMOTE).setRefSpecs(branch).setCredentialsProvider(credentials)
                .setTimeout(SOCKET_TIMEOUT_SECONDS).setProgressMonitor(monitor()).call())
            for (RemoteRefUpdate update : result.getRemoteUpdates())
                requireAccepted(update);
    }

    private static void requireAccepted(RemoteRefUpdate update) throws IOException {
        switch (update.getStatus()) {
        case OK:
        case UP_TO_DATE:
            return;
        case REJECTED_NONFASTFORWARD:
        case REJECTED_REMOTE_CHANGED:
            throw new IOException("The remote changed during the sync, sync again");
        default:
            final String reason = update.getMessage();
            throw new IOException("Push refused: " + (reason == null ? update.getStatus().toString() : reason));
        }
    }

    private static void compact(FileRepository repository) throws IOException {
        final GC collector = new GC(repository);
        final GC.RepoStatistics statistics = collector.getStatistics();
        if (statistics.numberOfLooseObjects < LOOSE_OBJECT_LIMIT && statistics.sizeOfLooseObjects < LOOSE_BYTE_LIMIT)
            return;
        final PackConfig config = new PackConfig(repository);
        config.setThreads(1);
        config.setDeltaSearchMemoryLimit(DELTA_MEMORY);
        config.setBigFileThreshold(LARGE_FILE);
        collector.setPackConfig(config);
        collector.repack();
    }

    private ProgressMonitor monitor() {
        return new EmptyProgressMonitor() {
            @Override
            public boolean isCancelled() {
                return cancelled.getAsBoolean();
            }
        };
    }

    private static String describe(Throwable problem) {
        if (problem instanceof OutOfMemoryError)
            return "Not enough memory for this sync";
        if (problem instanceof UnsupportedCredentialItem || mentions(problem, JGitText.get().notAuthorized))
            return "Sign-in refused, check the user name and token in the sync settings";
        Throwable cause = problem;
        while (cause.getMessage() == null && cause.getCause() != null)
            cause = cause.getCause();
        return cause.getMessage() == null ? cause.getClass().getSimpleName() : cause.getMessage();
    }

    private static boolean mentions(Throwable problem, String text) {
        for (Throwable cause = problem; cause != null; cause = cause.getCause())
            if (cause.getMessage() != null && cause.getMessage().contains(text))
                return true;
        return false;
    }
}
