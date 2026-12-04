"""Manifiesto del contenido para el actualizador de Android de Diablo Survivor (mismo modelo que Brechas Survivor).

  manifiesto.py <build> <commit> <salida.json>
      Lista cada archivo de datos del juego (carpeta assets: tablas, balance survivor…) con su SHA-256 y tamaño,
      y una huella de la parte nativa (C++, Java, CMake, Gradle, mods, traducciones): si la huella cambia,
      la actualización necesita la APK completa; si no, basta con bajar los archivos de datos que cambiaron.
  manifiesto.py --apk <app.apk> <entrada.json> <salida.json>
      Copia el manifiesto y le agrega el SHA-256 y el tamaño de la APK (para la publicación).
"""
import hashlib, json, os, sys

DATOS = 'assets'
NATIVO = ['Source', '3rdParty', 'CMake', 'CMakeLists.txt', 'CMakePresets.json', 'VERSION', 'Translations', 'mods',
          'android-project/app/src', 'android-project/app/build.gradle', 'android-project/app/survivor.keystore',
          'android-project/app/proguard-rules.pro', 'android-project/build.gradle', 'android-project/settings.gradle',
          'android-project/gradle.properties', 'android-project/gradle/wrapper']
# Lo que genera la compilación dentro de android-project/app/src no cuenta (assets copiados y este manifiesto).
IGNORAR = ['android-project/app/src/main/assets']


def sha(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for b in iter(lambda: f.read(1 << 16), b''):
            h.update(b)
    return h.hexdigest()


def walk(p):
    if os.path.isfile(p):
        yield p
        return
    for d, dirs, fs in os.walk(p):
        dirs.sort()
        for f in sorted(fs):
            yield os.path.join(d, f)


def ignorado(f):
    f = f.replace(os.sep, '/')
    return any(f == i or f.startswith(i + '/') for i in IGNORAR)


if sys.argv[1] == '--apk':
    apk, src, out = sys.argv[2:5]
    m = json.load(open(src))
    m['apk'] = {'name': os.path.basename(apk), 'sha': sha(apk), 'size': os.path.getsize(apk)}
    json.dump(m, open(out, 'w'), separators=(',', ':'))
    sys.exit(0)

build, commit, out = int(sys.argv[1]), sys.argv[2], sys.argv[3]
files = {}
for f in walk(DATOS):
    rel = os.path.relpath(f, DATOS).replace(os.sep, '/')
    files[rel] = {'s': sha(f), 'n': os.path.getsize(f)}
nat = hashlib.sha256()
for p in NATIVO:
    if not os.path.exists(p):
        continue
    for f in walk(p):
        if ignorado(f):
            continue
        nat.update(f.replace(os.sep, '/').encode())
        nat.update(sha(f).encode())
os.makedirs(os.path.dirname(out) or '.', exist_ok=True)
json.dump({'build': build, 'commit': commit, 'native': nat.hexdigest(), 'files': files}, open(out, 'w'), separators=(',', ':'))
print(f'{len(files)} archivos de datos · nativo {nat.hexdigest()[:12]}')
