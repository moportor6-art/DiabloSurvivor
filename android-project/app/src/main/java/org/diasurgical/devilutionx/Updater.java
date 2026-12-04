package org.diasurgical.devilutionx;

import android.app.Activity;
import android.app.AlarmManager;
import android.app.AlertDialog;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageInstaller;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.TextView;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.MessageDigest;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.Iterator;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * Actualizador de Diablo Survivor (el mismo modelo que Brechas Survivor).
 * <p>
 * Cada compilación de main se publica en GitHub como versión build-N con su APK y un manifiesto (contenido.json)
 * que lista cada archivo de datos del juego (carpeta assets: tablas, balance survivor, interfaz…) con su SHA-256.
 * La APK trae su propio manifiesto (assets/contenido-base.json).
 * <ul>
 * <li>Si solo cambiaron datos, se bajan <b>solo esos archivos</b> a actualizacion/build-N (en la carpeta del juego),
 * se comprueba cada uno y el juego los usa en lugar de los de la APK al reiniciar. No se reinstala nada.</li>
 * <li>Si cambió el código (C++, Java, recursos), se baja la APK completa y Android la instala encima
 * (misma firma: no hace falta desinstalar).</li>
 * <li>Vuelta atrás: si el juego no llega al menú con lo nuevo, en el siguiente inicio se vuelve solo a lo anterior.</li>
 * </ul>
 * Las partidas guardadas no se tocan nunca.
 */
final class Updater {
	private static final String REPO = "moportor6-art/DiabloSurvivor";
	private static final String LATEST = "https://api.github.com/repos/" + REPO + "/releases/latest";
	private static final String RAW = "https://raw.githubusercontent.com/" + REPO + "/%s/assets/%s";

	private final Activity act;
	private final SharedPreferences prefs;
	private final File root;   // <carpeta del juego>/actualizacion
	private JSONObject base;   // manifiesto de la APK (null en compilaciones locales: sin actualizador)
	private volatile boolean busy;

	Updater(Activity a, String gameDir) {
		act = a;
		prefs = a.getSharedPreferences("actualizador", Activity.MODE_PRIVATE);
		root = new File(gameDir, "actualizacion");
		try (InputStream in = a.getAssets().open("contenido-base.json")) {
			base = new JSONObject(readAll(in));
		} catch (Exception e) {
			base = null;
		}
	}

	/** Antes de arrancar el juego: vuelta atrás si la versión nueva no llegó al menú, y limpieza si la APK ya es más nueva. */
	String prepare() {
		String aviso = null;
		String active = readActive();
		if (active != null && base != null && buildOf(active) <= base.optInt("build")) {
			setActive(null);   // la APK instalada ya trae esto o algo más nuevo
			cleanup(null, null);
			active = null;
		}
		if (prefs.getBoolean("bootPending", false)) {
			if (!new File(root, "arranco.txt").exists() && active != null) {
				String prev = prefs.getString("prev", null);
				setActive(prev);
				prefs.edit().putInt("skip", buildOf(active)).apply();
				aviso = "La actualización " + active + " no arrancó bien: se volvió a la versión anterior.";
			}
			prefs.edit().putBoolean("bootPending", false).apply();
		}
		//noinspection ResultOfMethodCallIgnored
		new File(root, "arranco.txt").delete();   // el juego lo vuelve a escribir al llegar al menú
		return aviso;
	}

	/** Busca una versión nueva. manual: avisa también si no hay nada o si falla. */
	void check(final boolean manual) {
		if (base == null) {
			if (manual) toast("Esta compilación no tiene actualizador (es de prueba).");
			return;
		}
		if (busy) return;
		busy = true;
		new Thread(() -> {
			try {
				JSONObject rel = new JSONObject(get(LATEST));
				int remote = buildOf(rel.optString("tag_name"));
				int current = Math.max(base.getInt("build"), buildOf(readActive()));
				if (remote <= current) {
					if (manual) ui(() -> upToDate(current));
					return;
				}
				if (!manual && prefs.getInt("skip", 0) == remote) return;
				String manUrl = null, apkUrl = null;
				JSONArray assets = rel.getJSONArray("assets");
				for (int i = 0; i < assets.length(); i++) {
					JSONObject a = assets.getJSONObject(i);
					String n = a.optString("name");
					if (n.equals("contenido.json")) manUrl = a.optString("browser_download_url");
					else if (n.endsWith(".apk")) apkUrl = a.optString("browser_download_url");
				}
				if (manUrl == null) throw new Exception("la versión no trae su manifiesto");
				JSONObject man = new JSONObject(get(manUrl));
				String notes = rel.optString("body").trim();
				if (!man.optString("native").equals(base.optString("native"))) {
					if (apkUrl == null) throw new Exception("la versión no trae la APK");
					JSONObject apk = man.optJSONObject("apk");
					long size = apk == null ? 0 : apk.optLong("size");
					final String url = apkUrl, sha = apk == null ? null : apk.optString("sha", null);
					ui(() -> offer(remote, notes, "Esta versión cambia el código del juego: se descarga la app completa (" + mb(size)
							+ ") y Android te pide confirmar la instalación. Tus partidas se conservan.", () -> installApk(url, sha, size)));
				} else {
					final Plan plan = plan(man);
					ui(() -> offer(remote, notes, "Se descargan solo " + plan.download.size() + " archivo"
							+ (plan.download.size() == 1 ? "" : "s") + " (" + mb(plan.bytes) + "). No hace falta reinstalar; el juego se reinicia.",
							() -> applyContent(plan)));
				}
			} catch (Exception e) {
				if (manual) toast("No se pudo buscar actualizaciones (¿sin internet?).");
			} finally {
				busy = false;
			}
		}).start();
	}

	private void upToDate(int current) {
		AlertDialog.Builder b = new AlertDialog.Builder(act)
				.setTitle("Actualizaciones")
				.setMessage("Ya tienes la última versión (build " + current + ").")
				.setPositiveButton("Aceptar", null);
		if (readActive() != null)
			b.setNeutralButton("Volver a la versión de la app", (d, i) -> { setActive(null); cleanup(null, null); restart(); });
		b.show();
	}

	private void offer(int build, String notes, String what, Runnable go) {
		if (act.isFinishing()) return;
		StringBuilder msg = new StringBuilder();
		if (!notes.isEmpty()) msg.append("Novedades:\n").append(notes.length() > 1500 ? notes.substring(0, 1500) + "…" : notes).append("\n\n");
		msg.append(what);
		new AlertDialog.Builder(act)
				.setTitle("Nueva versión: build " + build)
				.setMessage(msg.toString())
				.setPositiveButton("Actualizar", (d, i) -> go.run())
				.setNeutralButton("Omitir esta versión", (d, i) -> prefs.edit().putInt("skip", build).apply())
				.setNegativeButton("Más tarde", null)
				.show();
	}

	// ─── Actualización de archivos ───

	private static final class Plan {
		int build;
		String commit;
		long bytes;
		final Map<String, String> files = new HashMap<>();   // archivos que difieren de la APK
		final List<String> download = new ArrayList<>();
		final List<String> reuse = new ArrayList<>();
	}

	private Plan plan(JSONObject man) throws Exception {
		Plan p = new Plan();
		p.build = man.getInt("build");
		p.commit = man.getString("commit");
		JSONObject fs = man.getJSONObject("files"), bfs = base.getJSONObject("files");
		File activeDir = activeDir();
		Map<String, String> activeFiles = activeFiles();
		for (Iterator<String> it = fs.keys(); it.hasNext(); ) {
			String path = it.next();
			JSONObject f = fs.getJSONObject(path);
			String sha = f.getString("s");
			JSONObject b = bfs.optJSONObject(path);
			if (b != null && sha.equals(b.optString("s"))) continue;   // igual al de la APK: no hace falta
			p.files.put(path, sha);
			if (activeDir != null && sha.equals(activeFiles.get(path)) && new File(activeDir, path).isFile()) p.reuse.add(path);
			else {
				p.download.add(path);
				p.bytes += f.optLong("n");
			}
		}
		return p;
	}

	private void applyContent(final Plan p) {
		final Progress pr = new Progress("Actualizando a build " + p.build, Math.max(1, p.download.size()));
		new Thread(() -> {
			String name = "build-" + p.build;
			File tmp = new File(root, name + ".tmp"), dir = new File(root, name);
			try {
				deleteTree(tmp);
				int done = 0;
				File activeDir = activeDir();
				for (String path : p.reuse) copy(new File(activeDir, path), new File(tmp, path));
				for (String path : p.download) {
					File f = new File(tmp, path);
					download(String.format(Locale.ROOT, RAW, p.commit, encodePath(path)), f, null);
					if (!p.files.get(path).equals(sha256(f))) throw new Exception("el archivo " + path + " llegó dañado");
					pr.set(++done, path);
				}
				JSONObject m = new JSONObject(), fs = new JSONObject();
				for (Map.Entry<String, String> e : p.files.entrySet()) fs.put(e.getKey(), e.getValue());
				m.put("build", p.build);
				m.put("files", fs);
				if (!tmp.isDirectory() && !tmp.mkdirs()) throw new Exception("sin espacio");
				try (OutputStream o = new FileOutputStream(new File(tmp, "manifest.json"))) { o.write(m.toString().getBytes("UTF-8")); }
				deleteTree(dir);
				if (!tmp.renameTo(dir)) throw new Exception("no se pudo guardar");
				String prev = readActive();
				prefs.edit().putString("prev", prev).putBoolean("bootPending", true).apply();
				setActive(name);
				cleanup(name, prev);
				ui(() -> { pr.close(); restart(); });
			} catch (Exception e) {
				deleteTree(tmp);
				final String m = e.getMessage();
				ui(() -> { pr.close(); dialog("No se pudo actualizar", "No se cambió nada. " + (m == null ? "" : "(" + m + ")")); });
			}
		}).start();
	}

	// ─── Actualización completa (APK) ───

	private void installApk(final String url, final String sha, final long size) {
		if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && !act.getPackageManager().canRequestPackageInstalls()) {
			new AlertDialog.Builder(act)
					.setTitle("Permiso para actualizar")
					.setMessage("Para instalar la actualización, Android pide permitir que Diablo Survivor instale apps. "
							+ "Actívalo en la pantalla que se abre, vuelve y busca la actualización otra vez.")
					.setPositiveButton("Abrir ajustes", (d, i) -> act.startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
							Uri.parse("package:" + act.getPackageName()))))
					.setNegativeButton("Cancelar", null)
					.show();
			return;
		}
		final Progress pr = new Progress("Descargando la app", 100);
		new Thread(() -> {
			File f = new File(act.getCacheDir(), "actualizacion.apk");
			try {
				download(url, f, (got) -> pr.set(size > 0 ? (int) (got * 100 / size) : 0, mb(got)));
				if (sha != null && !sha.isEmpty() && !sha.equals(sha256(f))) throw new Exception("la descarga llegó dañada");
				PackageInstaller pi = act.getPackageManager().getPackageInstaller();
				PackageInstaller.SessionParams sp = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
				sp.setAppPackageName(act.getPackageName());
				int id = pi.createSession(sp);
				try (PackageInstaller.Session s = pi.openSession(id)) {
					try (InputStream in = new FileInputStream(f); OutputStream out = s.openWrite("app.apk", 0, f.length())) {
						byte[] b = new byte[1 << 16];
						for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
						s.fsync(out);
					}
					Intent cb = new Intent(act, InstallReceiver.class);
					int fl = PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0);
					s.commit(PendingIntent.getBroadcast(act, id, cb, fl).getIntentSender());
				}
				ui(pr::close);
			} catch (Exception e) {
				final String m = e.getMessage();
				ui(() -> { pr.close(); dialog("No se pudo actualizar", "No se cambió nada. " + (m == null ? "" : "(" + m + ")")); });
			}
		}).start();
	}

	// ─── Capa activa (la lee el juego: actualizacion/activa.txt) ───

	private String readActive() {
		File f = new File(root, "activa.txt");
		if (!f.isFile()) return null;
		try (InputStream in = new FileInputStream(f)) {
			String n = readAll(in).trim();
			return n.isEmpty() || !new File(root, n).isDirectory() ? null : n;
		} catch (Exception e) {
			return null;
		}
	}

	private void setActive(String name) {
		File f = new File(root, "activa.txt");
		if (name == null) {
			//noinspection ResultOfMethodCallIgnored
			f.delete();
			return;
		}
		try {
			if (!root.isDirectory()) //noinspection ResultOfMethodCallIgnored
				root.mkdirs();
			try (OutputStream o = new FileOutputStream(f)) { o.write(name.getBytes("UTF-8")); }
		} catch (Exception ignored) {
		}
	}

	private File activeDir() {
		String n = readActive();
		return n == null ? null : new File(root, n);
	}

	private Map<String, String> activeFiles() {
		Map<String, String> out = new HashMap<>();
		File d = activeDir();
		if (d == null) return out;
		try (InputStream in = new FileInputStream(new File(d, "manifest.json"))) {
			JSONObject fs = new JSONObject(readAll(in)).getJSONObject("files");
			for (Iterator<String> it = fs.keys(); it.hasNext(); ) { String k = it.next(); out.put(k, fs.getString(k)); }
		} catch (Exception ignored) {
		}
		return out;
	}

	/** Reinicia la app para que el juego cargue los archivos nuevos. */
	private void restart() {
		Toast.makeText(act, "Reiniciando Diablo Survivor…", Toast.LENGTH_SHORT).show();
		Intent i = act.getPackageManager().getLaunchIntentForPackage(act.getPackageName());
		if (i != null) {
			i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
			int fl = PendingIntent.FLAG_CANCEL_CURRENT | (Build.VERSION.SDK_INT >= 23 ? PendingIntent.FLAG_IMMUTABLE : 0);
			PendingIntent pi = PendingIntent.getActivity(act, 4321, i, fl);
			AlarmManager am = (AlarmManager) act.getSystemService(Context.ALARM_SERVICE);
			if (am != null) am.set(AlarmManager.RTC, System.currentTimeMillis() + 600, pi);
		}
		act.finishAffinity();
		System.exit(0);
	}

	// ─── Ayudantes ───

	private interface OnBytes { void got(long n); }

	private final class Progress {
		private final AlertDialog dlg;
		private final ProgressBar bar;
		private final TextView label;

		Progress(String title, int max) {
			LinearLayout box = new LinearLayout(act);
			box.setOrientation(LinearLayout.VERTICAL);
			int pad = (int) (20 * act.getResources().getDisplayMetrics().density);
			box.setPadding(pad, pad / 2, pad, 0);
			bar = new ProgressBar(act, null, android.R.attr.progressBarStyleHorizontal);
			bar.setMax(Math.max(1, max));
			label = new TextView(act);
			box.addView(bar, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
			box.addView(label);
			dlg = new AlertDialog.Builder(act).setTitle(title).setView(box).setCancelable(false).create();
			dlg.show();
		}

		void set(int v, String text) { ui(() -> { bar.setProgress(v); label.setText(text); }); }

		void close() { if (dlg.isShowing()) dlg.dismiss(); }
	}

	private void ui(Runnable r) { act.runOnUiThread(r); }

	private void toast(String m) { ui(() -> Toast.makeText(act, m, Toast.LENGTH_LONG).show()); }

	private void dialog(String title, String msg) {
		if (!act.isFinishing()) new AlertDialog.Builder(act).setTitle(title).setMessage(msg).setPositiveButton("Aceptar", null).show();
	}

	static int buildOf(String tag) {
		if (tag == null) return 0;
		try { return Integer.parseInt(tag.replaceAll("[^0-9]", "")); } catch (Exception e) { return 0; }
	}

	private static String mb(long b) {
		return b < 1024 * 1024 ? String.format(Locale.ROOT, "%d KB", Math.max(1, b / 1024)) : String.format(Locale.ROOT, "%.1f MB", b / 1048576.0);
	}

	private static String encodePath(String p) throws Exception {
		StringBuilder sb = new StringBuilder();
		for (String part : p.split("/")) {
			if (sb.length() > 0) sb.append('/');
			sb.append(java.net.URLEncoder.encode(part, "UTF-8").replace("+", "%20"));
		}
		return sb.toString();
	}

	private static HttpURLConnection open(String url) throws Exception {
		HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
		c.setConnectTimeout(15000);
		c.setReadTimeout(30000);
		c.setRequestProperty("User-Agent", "DiabloSurvivor-Updater");
		c.setRequestProperty("Accept", url.contains("api.github.com") ? "application/vnd.github+json" : "*/*");
		c.setInstanceFollowRedirects(true);
		int code = c.getResponseCode();
		if (code >= 300 && code < 400) {   // redirección a otro dominio (las descargas de GitHub)
			String loc = c.getHeaderField("Location");
			c.disconnect();
			return open(loc);
		}
		if (code != 200) throw new Exception("HTTP " + code);
		return c;
	}

	private static String get(String url) throws Exception {
		HttpURLConnection c = open(url);
		try (InputStream in = c.getInputStream()) { return readAll(in); } finally { c.disconnect(); }
	}

	private static void download(String url, File to, OnBytes progress) throws Exception {
		File parent = to.getParentFile();
		if (parent != null && !parent.isDirectory() && !parent.mkdirs()) throw new Exception("sin espacio");
		HttpURLConnection c = open(url);
		try (InputStream in = c.getInputStream(); OutputStream out = new FileOutputStream(to)) {
			byte[] b = new byte[1 << 16];
			long got = 0, last = 0;
			for (int n; (n = in.read(b)) > 0; ) {
				out.write(b, 0, n);
				got += n;
				if (progress != null && got - last > 256 * 1024) { last = got; progress.got(got); }
			}
			if (progress != null) progress.got(got);
		} finally {
			c.disconnect();
		}
	}

	private static String readAll(InputStream in) throws Exception {
		ByteArrayOutputStream o = new ByteArrayOutputStream();
		byte[] b = new byte[1 << 14];
		for (int n; (n = in.read(b)) > 0; ) o.write(b, 0, n);
		return o.toString("UTF-8");
	}

	private static String sha256(File f) throws Exception {
		MessageDigest md = MessageDigest.getInstance("SHA-256");
		try (InputStream in = new FileInputStream(f)) {
			byte[] b = new byte[1 << 16];
			for (int n; (n = in.read(b)) > 0; ) md.update(b, 0, n);
		}
		StringBuilder sb = new StringBuilder();
		for (byte x : md.digest()) sb.append(String.format(Locale.ROOT, "%02x", x));
		return sb.toString();
	}

	private static void copy(File from, File to) throws Exception {
		File parent = to.getParentFile();
		if (parent != null && !parent.isDirectory() && !parent.mkdirs()) throw new Exception("sin espacio");
		try (InputStream in = new FileInputStream(from); OutputStream out = new FileOutputStream(to)) {
			byte[] b = new byte[1 << 16];
			for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
		}
	}

	/** Borra las capas viejas: se quedan la activa y la anterior (para volver atrás). */
	private void cleanup(String keep1, String keep2) {
		File[] all = root.listFiles();
		if (all == null) return;
		for (File d : all) {
			String n = d.getName();
			if (!d.isDirectory() || n.equals(keep1) || n.equals(keep2)) continue;
			deleteTree(d);
		}
	}

	private static void deleteTree(File f) {
		if (f == null || !f.exists()) return;
		File[] kids = f.listFiles();
		if (kids != null) for (File k : kids) deleteTree(k);
		//noinspection ResultOfMethodCallIgnored
		f.delete();
	}
}
