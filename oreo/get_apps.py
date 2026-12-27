#!/usr/bin/env python3
"""Put the downloaded WebView and microG (prebuilt-dl/) where the build finds them.
WebView 138 is the last one for Android 8: LineageOS android_external_chromium-webview_prebuilt_arm b2639126d02b.
microG: github.com/microg/GmsCore v0.3.19.252432 and GsfProxy v0.1.0."""
import hashlib, os, shutil, zipfile
H = os.path.dirname(os.path.abspath(__file__))
D, M = H + '/prebuilt-dl/', H + '/device/pw5/microg/'
SUMS = {
    'webview/webview.apk': 'b7268786318f404bdad53eaaec889619ff30100b935541a9e393e32efed3cf11',
    'microg/GmsCore.apk': '9538d04e2a9dec0d4bc6bf1fdc6f10fa1d538633b5c2bef828f4225ab3fe2390',
    'microg/Companion.apk': '8d4cd000ea32321e6a26f5aa81781d38f9a245420a46061122564b7d284fc82e',
    'microg/GsfProxy.apk': '86891b174301f06a1c84187b545a0a2a57044c6b768f3e84e865908743349692',
}
for f, s in SUMS.items():
    assert hashlib.sha256(open(D + f, 'rb').read()).hexdigest() == s, f
shutil.copy(D + 'webview/webview.apk', H + '/src/external/chromium-webview/prebuilt/arm/webview.apk')
os.makedirs(M + 'lib', exist_ok=True)
for f in ('Companion', 'GsfProxy'):
    shutil.copy(D + 'microg/%s.apk' % f, M)
# The libraries go beside the APK, ARM only. Android wants every file of the v1 signature to be
# present but checks only the manifest's contents for a system app, so leave empty ones.
src = zipfile.ZipFile(D + 'microg/GmsCore.apk')
with zipfile.ZipFile(M + 'GmsCore.apk', 'w') as out:
    for i in src.infolist():
        if i.filename.startswith('lib/'):
            if i.filename.startswith('lib/armeabi-v7a/'):
                open(M + 'lib/' + os.path.basename(i.filename), 'wb').write(src.read(i))
            out.writestr(zipfile.ZipInfo(i.filename, i.date_time), b'')
            continue
        n = zipfile.ZipInfo(i.filename, i.date_time)
        n.compress_type = i.compress_type
        out.writestr(n, src.read(i))
print('apps ready')
