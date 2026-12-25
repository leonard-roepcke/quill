package io.github.leonardroepcke.quill;

import java.io.File;
import java.util.TimeZone;
import org.eclipse.jgit.lib.Config;
import org.eclipse.jgit.storage.file.FileBasedConfig;
import org.eclipse.jgit.util.FS;
import org.eclipse.jgit.util.SystemReader;

final class IsolatedSystemReader extends SystemReader {
    private final File directory;

    private IsolatedSystemReader(File directory) {
        this.directory = directory;
    }

    static synchronized void install(File directory) {
        if (SystemReader.getInstance() instanceof IsolatedSystemReader)
            return;
        directory.mkdirs();
        SystemReader.setInstance(new IsolatedSystemReader(directory));
        FS.DETECTED.setUserHome(directory);
    }

    @Override
    public String getHostname() {
        return "localhost";
    }

    @Override
    public String getenv(String variable) {
        return "PATH".equals(variable) ? System.getenv(variable) : null;
    }

    @Override
    public String getProperty(String key) {
        return System.getProperty(key);
    }

    @Override
    public FileBasedConfig openUserConfig(Config parent, FS fileSystem) {
        return new FileBasedConfig(parent, new File(directory, "user.config"), fileSystem);
    }

    @Override
    public FileBasedConfig openSystemConfig(Config parent, FS fileSystem) {
        return new FileBasedConfig(parent, new File(directory, "system.config"), fileSystem);
    }

    @Override
    public FileBasedConfig openJGitConfig(Config parent, FS fileSystem) {
        return new FileBasedConfig(parent, new File(directory, "jgit.config"), fileSystem);
    }

    @Override
    public long getCurrentTime() {
        return System.currentTimeMillis();
    }

    @Override
    public int getTimezone(long when) {
        return TimeZone.getDefault().getOffset(when) / 60000;
    }
}
