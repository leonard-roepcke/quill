package io.github.leonardroepcke.quill;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;
import java.util.TreeSet;
import org.eclipse.jgit.dircache.DirCache;
import org.eclipse.jgit.dircache.DirCacheBuilder;
import org.eclipse.jgit.dircache.DirCacheEntry;
import org.eclipse.jgit.lib.AnyObjectId;
import org.eclipse.jgit.lib.FileMode;
import org.eclipse.jgit.lib.ObjectId;
import org.eclipse.jgit.lib.ObjectInserter;
import org.eclipse.jgit.lib.Repository;
import org.eclipse.jgit.treewalk.TreeWalk;

final class TreeMerge {
    static final class Item {
        final FileMode mode;
        final ObjectId content;

        Item(FileMode mode, ObjectId content) {
            this.mode = mode;
            this.content = content;
        }

        @Override
        public boolean equals(Object other) {
            return other instanceof Item && ((Item) other).content.equals(content) && ((Item) other).mode.equals(mode);
        }

        @Override
        public int hashCode() {
            return content.hashCode();
        }
    }

    static final class Outcome {
        final Map<String, Item> files;
        final List<String> conflictCopies;

        Outcome(Map<String, Item> files, List<String> conflictCopies) {
            this.files = files;
            this.conflictCopies = conflictCopies;
        }
    }

    private static final String SIDECAR = ".quill";
    private static final String PDF = ".pdf";

    private final Map<String, Item> base;
    private final Map<String, Item> ours;
    private final Map<String, Item> theirs;
    private final String date;
    private final Map<String, Item> merged = new TreeMap<>();
    private final List<String> conflictCopies = new ArrayList<>();

    private TreeMerge(Map<String, Item> base, Map<String, Item> ours, Map<String, Item> theirs, String date) {
        this.base = base;
        this.ours = ours;
        this.theirs = theirs;
        this.date = date;
    }

    static Outcome merge(Map<String, Item> base, Map<String, Item> ours, Map<String, Item> theirs, String date) {
        return new TreeMerge(base, ours, theirs, date).run();
    }

    static Map<String, Item> read(Repository repository, AnyObjectId tree) throws IOException {
        final Map<String, Item> files = new TreeMap<>();
        if (tree == null)
            return files;
        try (TreeWalk walk = new TreeWalk(repository)) {
            walk.addTree(tree);
            walk.setRecursive(true);
            while (walk.next())
                files.put(walk.getPathString(), new Item(walk.getFileMode(0), walk.getObjectId(0)));
        }
        return files;
    }

    static ObjectId write(Map<String, Item> files, ObjectInserter inserter) throws IOException {
        final DirCache index = DirCache.newInCore();
        final DirCacheBuilder builder = index.builder();
        for (Map.Entry<String, Item> file : files.entrySet()) {
            final DirCacheEntry entry = new DirCacheEntry(file.getKey());
            entry.setFileMode(file.getValue().mode);
            entry.setObjectId(file.getValue().content);
            builder.add(entry);
        }
        builder.finish();
        return index.writeTree(inserter);
    }

    private Outcome run() {
        final TreeSet<String> paths = new TreeSet<>(ours.keySet());
        paths.addAll(theirs.keySet());
        final List<String> clashes = new ArrayList<>();
        for (String path : paths)
            if (!keepOne(path))
                clashes.add(path);
        for (String path : clashes)
            keepRemoteCopy(path, theirs.get(path));
        separateFilesFromFolders();
        return new Outcome(merged, conflictCopies);
    }

    private boolean keepOne(String path) {
        final Item local = ours.get(path);
        final Item remote = theirs.get(path);
        final Item before = base.get(path);
        if (local == null || remote == null) {
            keepSurvivor(path, local == null ? remote : local, before);
            return true;
        }
        final boolean takeRemote = local.equals(before);
        merged.put(path, takeRemote ? remote : local);
        return takeRemote || local.equals(remote) || remote.equals(before);
    }

    private void keepSurvivor(String path, Item survivor, Item before) {
        if (!survivor.equals(before))
            merged.put(path, survivor);
    }

    private void keepRemoteCopy(String path, Item remote) {
        final Map<String, Item> additions = new TreeMap<>();
        final String pdf = path.endsWith(PDF + SIDECAR) ? path.substring(0, path.length() - SIDECAR.length()) : null;
        final Item source = pdf == null ? null : theirs.getOrDefault(pdf, ours.get(pdf));
        int number = 1;
        do {
            additions.clear();
            additions.put(conflictPath(path, number), remote);
            if (source != null)
                additions.put(conflictPath(pdf, number), source);
            ++number;
        } while (!fits(additions));
        merged.putAll(additions);
        conflictCopies.add(conflictPath(path, number - 1));
    }

    private boolean fits(Map<String, Item> additions) {
        for (Map.Entry<String, Item> addition : additions.entrySet()) {
            final Item present = merged.get(addition.getKey());
            if (present != null && !present.equals(addition.getValue()))
                return false;
        }
        return true;
    }

    private String conflictPath(String path, int number) {
        final String name = path.substring(path.lastIndexOf('/') + 1);
        final String folder = path.substring(0, path.length() - name.length());
        final String extension = extensionOf(name);
        final String stem = name.substring(0, name.length() - extension.length());
        final String suffix = number > 1 ? " " + number : "";
        return folder + stem + " (conflict " + date + suffix + ")" + extension;
    }

    private static String extensionOf(String name) {
        if (name.endsWith(PDF + SIDECAR))
            return PDF + SIDECAR;
        final int dot = name.lastIndexOf('.');
        return dot > 0 ? name.substring(dot) : "";
    }

    private void separateFilesFromFolders() {
        for (String path : new ArrayList<>(merged.keySet())) {
            for (int i = path.indexOf('/'); i >= 0; i = path.indexOf('/', i + 1))
                moveAside(path.substring(0, i));
        }
    }

    private void moveAside(String path) {
        final Item file = merged.remove(path);
        if (file != null)
            keepRemoteCopy(path, file);
    }
}
