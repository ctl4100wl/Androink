#!/usr/bin/env python3
"""Fetch WebView 159.0.8154.80 (32-bit ARM, Android 10 and up) and put it where the build finds it.
From LineageOS android_external_chromium-webview_prebuilt_arm, commit 322d49c6d3f4. The build signs it with its own key."""
import filecmp, hashlib, json, os, shutil, urllib.request
H = os.path.dirname(os.path.abspath(__file__))
F = H + '/prebuilt-dl/webview-159.0.8154.80-arm.apk'
TO = H + '/src/external/chromium-webview/prebuilt/arm/webview.apk'
OID, SIZE = '4f37e021ad4e3e193a108a2f19e76f7258731c93dcc400477f2ff61739a78eb1', 98156871
LFS = 'https://review.lineageos.org/LineageOS/android_external_chromium-webview_prebuilt_arm.git/info/lfs/objects/batch'
def good(f):
    return os.path.exists(f) and hashlib.sha256(open(f, 'rb').read()).hexdigest() == OID
if not good(F):
    os.makedirs(os.path.dirname(F), exist_ok=True)
    ask = {'operation': 'download', 'transfers': ['basic'], 'objects': [{'oid': OID, 'size': SIZE}]}
    t = 'application/vnd.git-lfs+json'
    r = urllib.request.urlopen(urllib.request.Request(LFS, json.dumps(ask).encode(),
        {'Accept': t, 'Content-Type': t, 'User-Agent': 'git-lfs/3.5.1'}), timeout=60)
    d = json.load(r)['objects'][0]['actions']['download']
    q = urllib.request.Request(d['href'], headers={**d.get('header', {}), 'User-Agent': 'git-lfs/3.5.1'})
    with urllib.request.urlopen(q, timeout=60) as s, open(F, 'wb') as o:
        shutil.copyfileobj(s, o)
    assert good(F), 'WebView: wrong checksum'
if not (os.path.exists(TO) and filecmp.cmp(F, TO, shallow=False)):
    shutil.copyfile(F, TO)
