"""Build a local signed APK with Android SDK 35 and Java 17. No Gradle required."""
import os
import secrets
import shutil
import subprocess
import tempfile
import zipfile
from pathlib import Path

root = Path(__file__).resolve().parent
cache = Path(tempfile.gettempdir()) / "c3link-build-tools"
sdk = Path(os.environ.get("ANDROID_HOME",cache))
platform = sdk/"platforms/android-35/android.jar"
if not platform.exists():
    platform = cache/"android-35/android.jar"
tools = sdk/"build-tools/35.0.0"
if not tools.exists():
    tools = cache/"android-15"
jdk = Path(os.environ["JAVA_HOME"]) if "JAVA_HOME" in os.environ else next(cache.glob("jdk-17*"))
java = jdk/"bin/java.exe"
private = root/".local"
private.mkdir(exist_ok=True)
ks = private/"local.p12"
secret = private/"password"
apk = root/"C3Link.apk"

def run(*args):
    subprocess.run(list(map(str,args)),check=True,cwd=root)

with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    classes = tmp/"classes"
    classes.mkdir()
    resources = tmp/"resources.zip"
    base = tmp/"base.apk"
    run(tools/"aapt2.exe","compile","--dir","res","-o",resources)
    run(tools/"aapt2.exe","link","-I",platform,"--manifest","AndroidManifest.xml",
        "--java",tmp/"gen","-o",base,resources)
    run(jdk/"bin/javac.exe","-encoding","UTF-8","--release","8",
        "-classpath",platform,"-d",classes,*sorted((root/"src").rglob("*.java")),
        *sorted((tmp/"gen").rglob("*.java")))
    run(java,"-cp",tools/"lib/d8.jar","com.android.tools.r8.D8","--release","--min-api","26",
        "--lib",platform,"--output",tmp,*sorted(classes.rglob("*.class")))
    # Store DEX and the resource table uncompressed, then align the final archive.
    unsigned = tmp/"unsigned.apk"
    with zipfile.ZipFile(base) as resources, zipfile.ZipFile(unsigned,"w") as z:
        for entry in resources.namelist():
            z.writestr(entry,resources.read(entry),compress_type=zipfile.ZIP_STORED)
        z.write(tmp/"classes.dex","classes.dex",compress_type=zipfile.ZIP_STORED)
    run(tools/"zipalign.exe","-f","4",unsigned,tmp/"aligned.apk")
    if not ks.exists():
        secret.write_text(secrets.token_hex(24),encoding="ascii")
        run(jdk/"bin/keytool.exe","-genkeypair","-keystore",ks,"-storetype","PKCS12",
            "-storepass:file",secret,"-alias","c3link","-keyalg","RSA","-keysize","3072",
            "-validity","10000","-dname","CN=C3Link Local")
    signer=[java,"-jar",tools/"lib/apksigner.jar"]
    run(*signer,"sign","--ks",ks,"--ks-pass","file:"+str(secret),"--v4-signing-enabled","false",
        "--v1-signing-enabled","true","--v2-signing-enabled","true","--v3-signing-enabled","true",
        "--out",tmp/"signed.apk",tmp/"aligned.apk")
    signed = tmp/"signed.apk"
    run(tools/"zipalign.exe","-c","4",signed)
    run(*signer,"verify","--verbose","--print-certs",signed)
    run(*signer,"verify","--min-sdk-version","33","--max-sdk-version","33",signed)
    with zipfile.ZipFile(signed) as z:
        if z.testzip() or len(z.namelist()) != len(set(z.namelist())):
            raise RuntimeError("Invalid APK archive")
    shutil.copyfile(signed,apk)
    print(apk,apk.stat().st_size,"bytes")
