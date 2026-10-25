#!/system/bin/sh
[ "$BOOTMODE" = true ] || abort 'Install through KernelSU while Android is running.'
[ "$ARCH" = arm64 ] || abort 'This build requires arm64-v8a.'
[ "$API" -eq 36 ] || abort 'This build targets Android 16 / API 36 only.'
[ "$(getprop ro.build.display.id)" = 'PHY110_16.0.10.500(CN01)' ] || \
    abort 'Unverified firmware: recheck the native hook and Binder ABI before installing.'
pm path com.coloros.colordirectservice | grep -q '^package:' || \
    abort 'The original com.coloros.colordirectservice package must be installed.'
pm path com.google.android.googlequicksearchbox | grep -q '^package:' || \
    abort 'Install the Google app before installing this module.'
[ "$KSU" = true ] || abort 'This package is configured for KernelSU / KernelSU Next.'
for ITEM in bin/cts-launcher bin/cts-daemon bin/AndKittyInjector lib/libcts_hook.so cts.rc sepolicy.rule; do
    [ -f "$MODPATH/$ITEM" ] || abort "Missing required build artifact: $ITEM"
done
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm "$MODPATH/bin/cts-launcher" 0 0 0755
set_perm "$MODPATH/bin/cts-daemon" 0 0 0755
set_perm "$MODPATH/bin/AndKittyInjector" 0 0 0755
set_perm "$MODPATH/service.sh" 0 0 0755
set_perm "$MODPATH/uninstall.sh" 0 0 0755
mkdir -p "$MODPATH/state"
set_perm "$MODPATH/state" 0 0 0700
ui_print 'Native runtime hook installed. Reboot to load its enforcing policy.'
ui_print 'SystemUI and launcher APKs are not modified.'
ui_print 'KernelSU Next 1.0.5 uses the explicit cts.rc launcher, not PID 1 RC import.'
