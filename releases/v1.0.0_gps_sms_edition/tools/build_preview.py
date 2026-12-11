"""Builds a single-file demo of the PWA (inline CSS/JS/logo) for previewing outside the device."""
import base64, os, re
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); P = os.path.join(ROOT, "PWA")
html = open(os.path.join(P, "index.html")).read()
body = html[html.index("<!--APP-START-->") + 16: html.index("<!--APP-END-->")]
logo = "data:image/svg+xml;base64," + base64.b64encode(open(os.path.join(P, "icons/logo.svg"), "rb").read()).decode()
body = body.replace('src="icons/logo.svg"', f'src="{logo}"')
css = open(os.path.join(P, "app.css")).read()
js = open(os.path.join(P, "transport.js")).read() + "\n" + open(os.path.join(P, "app.js")).read()
out = f'<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>Smart Safety Device Demo</title><style>\n{css}\n</style></head><body>\n{body}\n<script>\n{js}\n</script></body></html>\n'
os.makedirs(os.path.join(ROOT, "preview"), exist_ok=True)
open(os.path.join(ROOT, "preview", "smart-safety-demo.html"), "w").write(out)
print("preview written", len(out), "bytes")
