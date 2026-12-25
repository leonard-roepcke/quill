package io.github.leonardroepcke.quill;

import java.util.Locale;
import java.util.function.Supplier;
import org.eclipse.jgit.transport.CredentialItem;
import org.eclipse.jgit.transport.CredentialsProvider;
import org.eclipse.jgit.transport.URIish;

final class TokenCredentials extends CredentialsProvider {
    private static final String ANY_USER = "git";

    private final String origin;
    private final String userName;
    private final Supplier<char[]> token;

    TokenCredentials(String origin, String userName, Supplier<char[]> token) {
        this.origin = origin;
        this.userName = userName.isEmpty() ? ANY_USER : userName;
        this.token = token;
    }

    static String originOf(URIish address) {
        if (address.getScheme() == null || address.getHost() == null)
            return "";
        final String scheme = address.getScheme().toLowerCase(Locale.ROOT);
        final int standardPort = scheme.equals("https") ? 443 : 80;
        final int port = address.getPort() > 0 ? address.getPort() : standardPort;
        return scheme + "://" + address.getHost().toLowerCase(Locale.ROOT) + ":" + port;
    }

    @Override
    public boolean isInteractive() {
        return false;
    }

    @Override
    public boolean supports(CredentialItem... items) {
        for (CredentialItem item : items)
            if (!(item instanceof CredentialItem.Username) && !(item instanceof CredentialItem.Password))
                return false;
        return true;
    }

    @Override
    public boolean get(URIish address, CredentialItem... items) {
        if (origin.isEmpty() || !origin.equals(originOf(address)) || !supports(items))
            return false;
        final char[] secret = token.get();
        if (secret == null || secret.length == 0)
            return false;
        for (CredentialItem item : items)
            fill(item, secret);
        return true;
    }

    private void fill(CredentialItem item, char[] secret) {
        if (item instanceof CredentialItem.Username)
            ((CredentialItem.Username) item).setValue(userName);
        if (item instanceof CredentialItem.Password)
            ((CredentialItem.Password) item).setValueNoCopy(secret);
    }
}
