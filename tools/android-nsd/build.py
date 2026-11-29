"""Build the Unity Android plugin from this repository and the public Android SDK."""
from pathlib import Path
import argparse, subprocess, tempfile, zipfile
base = Path(__file__).resolve().parent
root = base.parents[1]
p = argparse.ArgumentParser()
p.add_argument('android_jar', type=Path)
args = p.parse_args()
target = root/'Packages/com.casecoop.lan/Plugins/Android/casecoop-discovery.aar'
with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    classes = tmp/'classes'
    classes.mkdir()
    subprocess.run(['javac','--release','8','-classpath',str(args.android_jar),'-d',str(classes),
                    str(base/'src/org/casecoop/discovery/RoomBrowser.java')],check=True)
    def write(z, name, data):
        z.writestr(zipfile.ZipInfo(name,date_time=(2020,1,1,0,0,0)),data,compress_type=zipfile.ZIP_DEFLATED)
    with zipfile.ZipFile(tmp/'classes.jar','w') as jar:
        for f in sorted(classes.rglob('*.class')):
            write(jar, f.relative_to(classes).as_posix(), f.read_bytes())
    with zipfile.ZipFile(target,'w') as aar:
        write(aar,'AndroidManifest.xml',(base/'AndroidManifest.xml').read_bytes())
        write(aar,'classes.jar',(tmp/'classes.jar').read_bytes())
        write(aar,'proguard.txt',b'-keep class org.casecoop.discovery.RoomBrowser { public *; }\n')
    print(target)
