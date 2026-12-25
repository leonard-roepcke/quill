-dontobfuscate

-keep class org.qtproject.qt.android.** { *; }
-keep class io.github.leonardroepcke.quill.** { *; }

-keep class com.onyx.android.sdk.pen.RawInputReader { *; }
-keep class com.onyx.android.sdk.pen.TouchHelper { public *; }
-keep class com.onyx.android.sdk.api.device.epd.** { public *; }
-keepclassmembers class * {
    @org.greenrobot.eventbus.Subscribe <methods>;
}
-keep enum org.greenrobot.eventbus.ThreadMode { *; }

-keep class org.lsposed.hiddenapibypass.** { *; }

-keepclassmembers class * extends org.eclipse.jgit.nls.TranslationBundle {
    <init>();
    public java.lang.String *;
}
-keepclassmembers enum org.eclipse.jgit.** { *; }

-dontwarn com.alibaba.fastjson.**
-dontwarn org.nustaq.serialization.**
-dontwarn java.lang.management.**
-dontwarn javax.management.**
-dontwarn org.ietf.jgss.**
-dontwarn org.slf4j.impl.**
