package io.github.leonardroepcke.quill;

import android.content.Context;
import android.content.SharedPreferences;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.CharBuffer;
import java.nio.charset.StandardCharsets;
import java.security.GeneralSecurityException;
import java.security.KeyStore;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

final class TokenVault {
    private static final String KEYSTORE = "AndroidKeyStore";
    private static final String KEY_NAME = "quill.sync.token";
    private static final String CIPHER = "AES/GCM/NoPadding";
    private static final String FILE = "sync_token";
    private static final String ORIGIN = "origin";
    private static final String VECTOR = "vector";
    private static final String SECRET = "secret";
    private static final int TAG_BITS = 128;

    private TokenVault() {
    }

    static boolean save(Context context, String origin, String token) {
        try {
            final Cipher cipher = Cipher.getInstance(CIPHER);
            cipher.init(Cipher.ENCRYPT_MODE, key());
            cipher.updateAAD(origin.getBytes(StandardCharsets.UTF_8));
            final byte[] secret = cipher.doFinal(token.getBytes(StandardCharsets.UTF_8));
            return preferences(context).edit().putString(ORIGIN, origin).putString(VECTOR, encode(cipher.getIV()))
                    .putString(SECRET, encode(secret)).commit();
        } catch (GeneralSecurityException | IOException | RuntimeException problem) {
            return false;
        }
    }

    static char[] load(Context context, String origin) {
        final SharedPreferences stored = preferences(context);
        if (!has(context, origin))
            return null;
        try {
            final Cipher cipher = Cipher.getInstance(CIPHER);
            cipher.init(Cipher.DECRYPT_MODE, key(), new GCMParameterSpec(TAG_BITS, decode(stored.getString(VECTOR, ""))));
            cipher.updateAAD(origin.getBytes(StandardCharsets.UTF_8));
            return characters(cipher.doFinal(decode(stored.getString(SECRET, ""))));
        } catch (GeneralSecurityException | IOException | RuntimeException problem) {
            return null;
        }
    }

    static boolean has(Context context, String origin) {
        final SharedPreferences stored = preferences(context);
        return !origin.isEmpty() && origin.equals(stored.getString(ORIGIN, "")) && stored.contains(SECRET);
    }

    static void clear(Context context) {
        preferences(context).edit().clear().commit();
    }

    private static char[] characters(byte[] bytes) {
        final CharBuffer decoded = StandardCharsets.UTF_8.decode(ByteBuffer.wrap(bytes));
        final char[] characters = new char[decoded.remaining()];
        decoded.get(characters);
        Arrays.fill(bytes, (byte) 0);
        return characters;
    }

    private static SecretKey key() throws GeneralSecurityException, IOException {
        final KeyStore store = KeyStore.getInstance(KEYSTORE);
        store.load(null);
        final SecretKey existing = (SecretKey) store.getKey(KEY_NAME, null);
        return existing != null ? existing : createKey();
    }

    private static SecretKey createKey() throws GeneralSecurityException {
        final KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, KEYSTORE);
        generator.init(new KeyGenParameterSpec.Builder(KEY_NAME,
                KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256).build());
        return generator.generateKey();
    }

    private static SharedPreferences preferences(Context context) {
        return context.getSharedPreferences(FILE, Context.MODE_PRIVATE);
    }

    private static String encode(byte[] bytes) {
        return Base64.encodeToString(bytes, Base64.NO_WRAP);
    }

    private static byte[] decode(String text) {
        return Base64.decode(text, Base64.NO_WRAP);
    }
}
