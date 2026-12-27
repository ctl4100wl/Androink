#!/usr/bin/env python3
"""Build ExitToKindle.apk without the Android SDK: smali + a tiny binary-XML writer + openssl."""
import base64, hashlib, os, struct, subprocess, zipfile
D = os.path.dirname(os.path.abspath(__file__)); P = os.path.dirname(os.path.dirname(D))
NS = "http://schemas.android.com/apk/res/android"
IDS = {"label": 0x01010001, "icon": 0x01010002, "name": 0x01010003, "theme": 0x01010000,
       "excludeFromRecents": 0x01010017, "minSdkVersion": 0x0101020c, "versionCode": 0x0101021b,
       "versionName": 0x0101021c, "targetSdkVersion": 0x01010270}
REF, STR, INT, BOOL = 1, 3, 16, 18

T = ("manifest", [("versionCode", INT, 1), ("versionName", STR, "1.0"), ("!package", STR, "com.pw5.exit")], [
    ("uses-sdk", [("minSdkVersion", INT, 21), ("targetSdkVersion", INT, 22)], []),
    ("uses-permission", [("name", STR, "android.permission.RECEIVE_BOOT_COMPLETED")], []),
    ("uses-permission", [("name", STR, "com.android.launcher.permission.INSTALL_SHORTCUT")], []),
    ("application", [("label", STR, "Exit to Kindle"), ("icon", REF, 0x01080030)], [   # ic_lock_power_off
        ("activity", [("theme", REF, 0x01030010), ("name", STR, "com.pw5.exit.ExitActivity"),  # Translucent.NoTitleBar
                      ("excludeFromRecents", BOOL, 0xffffffff)], [
            ("intent-filter", [], [
                ("action", [("name", STR, "android.intent.action.MAIN")], []),
                ("category", [("name", STR, "android.intent.category.LAUNCHER")], [])])]),
        ("receiver", [("name", STR, "com.pw5.exit.PinReceiver")], [
            ("intent-filter", [], [("action", [("name", STR, "android.intent.action.BOOT_COMPLETED")], [])])])])])


def axml(tree):
    names = sorted(IDS, key=IDS.get)          # must come first, in resource-map order
    pool = list(names)
    def s(x):
        if x not in pool: pool.append(x)
        return pool.index(x)
    s("android"); s(NS); body = b""
    NONE = 0xffffffff
    def node(t, ext):
        return struct.pack("<HHIII", t, 16, 16 + len(ext), 1, NONE) + ext
    def walk(n):
        nonlocal body
        tag, attrs, kids = n
        a = b""
        attrs = sorted(attrs, key=lambda q: IDS.get(q[0], 1 << 32))
        for k, ty, v in attrs:
            ns, k = (NONE, k[1:]) if k[0] == "!" else (s(NS), k)
            raw = s(v) if ty == STR else NONE
            a += struct.pack("<IIIHBBI", ns, s(k), raw, 8, 0, ty, raw if ty == STR else v)
        body += node(0x102, struct.pack("<IIHHHHHH", NONE, s(tag), 20, 20, len(attrs), 0, 0, 0) + a)
        for c in kids: walk(c)
        body += node(0x103, struct.pack("<II", NONE, s(tag)))
    body += node(0x100, struct.pack("<II", s("android"), s(NS)))
    walk(tree)
    body += node(0x101, struct.pack("<II", s("android"), s(NS)))
    data, off = b"", []
    for x in pool:
        off.append(len(data)); data += struct.pack("<H", len(x)) + x.encode("utf-16le") + b"\0\0"
    data += b"\0" * (-len(data) % 4)
    h = 28 + 4 * len(pool)
    sp = struct.pack("<HHIIIIII", 1, 28, h + len(data), len(pool), 0, 0, h, 0) + struct.pack(f"<{len(pool)}I", *off) + data
    rm = struct.pack("<HHI", 0x180, 8, 8 + 4 * len(names)) + struct.pack(f"<{len(names)}I", *(IDS[n] for n in names))
    out = sp + rm + body
    return struct.pack("<HHI", 3, 8, 8 + len(out)) + out


def main():
    os.chdir(D); os.makedirs("out", exist_ok=True)
    subprocess.run([os.environ.get("JAVA", "java"), "-jar", f"{P}/tools/smali-2.5.2.jar", "a", "-a", "22", "-o", "out/classes.dex", "smali"], check=True)
    if not os.path.exists("key.pem"):
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-sha256", "-days", "10000",
                        "-subj", "/CN=pw5-exit", "-keyout", "key.pem", "-out", "cert.pem"], check=True, stderr=subprocess.DEVNULL)
    files = {"AndroidManifest.xml": axml(T), "classes.dex": open("out/classes.dex", "rb").read()}
    dig = lambda b: base64.b64encode(hashlib.sha1(b).digest()).decode()
    secs = {n: f"Name: {n}\r\nSHA1-Digest: {dig(b)}\r\n\r\n" for n, b in files.items()}
    mf = "Manifest-Version: 1.0\r\nCreated-By: pw5\r\n\r\n" + "".join(secs.values())
    sf = f"Signature-Version: 1.0\r\nSHA1-Digest-Manifest: {dig(mf.encode())}\r\nCreated-By: pw5\r\n\r\n" + \
         "".join(f"Name: {n}\r\nSHA1-Digest: {dig(x.encode())}\r\n\r\n" for n, x in secs.items())
    open("out/CERT.SF", "wb").write(sf.encode())
    subprocess.run(["openssl", "cms", "-sign", "-binary", "-noattr", "-md", "sha1", "-in", "out/CERT.SF", "-signer", "cert.pem",
                    "-inkey", "key.pem", "-outform", "DER", "-out", "out/CERT.RSA"], check=True)
    os.makedirs(f"{P}/aosp/rootfs/system/app/ExitToKindle", exist_ok=True)
    apk = f"{P}/aosp/rootfs/system/app/ExitToKindle/ExitToKindle.apk"
    with zipfile.ZipFile(apk, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("META-INF/MANIFEST.MF", mf); z.writestr("META-INF/CERT.SF", sf)
        z.write("out/CERT.RSA", "META-INF/CERT.RSA")
        for n, b in files.items(): z.writestr(n, b)
    os.chmod(apk, 0o644); print(apk, os.path.getsize(apk))


main()
