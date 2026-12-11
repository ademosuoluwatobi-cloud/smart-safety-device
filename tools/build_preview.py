"""Single-file preview of the app with demo data (fonts, icons, scripts inlined). Not used by the device."""
import base64, os, re
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); P = os.path.join(ROOT, "pwa")
html = open(os.path.join(P, "index.html"), encoding="utf-8").read()
body = html[html.index("<!--APP-START-->") + 16: html.index("<!--APP-END-->")]
b64 = lambda rel, mime: f"data:{mime};base64," + base64.b64encode(open(os.path.join(P, rel), "rb").read()).decode()
body = body.replace('src="icons/logo.svg"', f'src="{b64("icons/logo.svg", "image/svg+xml")}"')
css = open(os.path.join(P, "vendor", "leaflet.css"), encoding="utf-8").read() + "\n" + open(os.path.join(P, "app.css"), encoding="utf-8").read()
for f in ["archivo-var.woff2", "geist-mono-500.woff2", "geist-mono-600.woff2"]:
    css = css.replace(f'url("fonts/{f}")', f'url("{b64("fonts/" + f, "font/woff2")}")')
js = "window.SSD_DEMO = true; window.SSD_NO_TILES = true;\n" + open(os.path.join(P, "vendor", "leaflet.js"), encoding="utf-8").read() + "\n" + "\n".join(open(os.path.join(P, "js", f), encoding="utf-8").read() for f in
     ["icons.js", "store.js", "transport.js", "map.js", "insights.js", "export.js", "app.js"])
out = f"<title>Smart Safety</title>\n<style>\n{css}\n</style>\n{body}\n<script>\n{js}\n</script>\n"
os.makedirs(os.path.join(ROOT, "preview"), exist_ok=True)
open(os.path.join(ROOT, "preview", "smart-safety-app.html"), "w", encoding="utf-8").write(out)
print("preview", len(out), "bytes")
