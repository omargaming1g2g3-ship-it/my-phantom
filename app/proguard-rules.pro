-keep class com.phantom.loader.** { *; }
-keepclasseswithmembernames class * {
    native <methods>;
}

# Bcore
-keep class top.niunaijun.blackbox.** { *; }
-keep class top.niunaijun.jnihook.** { *; }
-keep class com.blackbox.** { *; }

# BlackReflection — القطعة الناقصة
-keep class top.niunaijun.blackreflection.** { *; }
-keep @top.niunaijun.blackreflection.annotation.BClass class * { *; }
-keep @top.niunaijun.blackreflection.annotation.BClassName class * { *; }
-keep @top.niunaijun.blackreflection.annotation.BClassNameNotProcess class * { *; }

-dontwarn top.niunaijun.blackbox.**
-dontwarn top.niunaijun.blackreflection.**
-dontwarn com.blackbox.**
