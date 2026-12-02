"""Bundle ../../mission-control into one minified, gzipped index.html.gz.

The Arduino WebServer closes the connection after every response and handles
one client at a time, so a page that requests six separate assets makes the
browser open six parallel connections and some responses get truncated.
Bundling CSS and JS into the HTML removes that problem and shrinks the image.

Only the gzipped file is written: every browser sends `Accept-Encoding: gzip`,
the plain copy is 218 kB of LittleFS that would never be served, and that space
is what POST /api/panel needs to hold a new bundle beside the running one while
it uploads. The data/ directory is gitignored; sources in mission-control/ stay
split for local development.

Minification uses rjsmin/rcssmin when available (pip install rjsmin rcssmin).
"""

import base64
import gzip
import pathlib
import re
import shutil

Import("env")  # noqa: F821 - provided by PlatformIO

try:
    import rjsmin
except ImportError:  # pragma: no cover - optional build dependency
    rjsmin = None

try:
    import rcssmin
except ImportError:  # pragma: no cover - optional build dependency
    rcssmin = None

project_dir = pathlib.Path(env["PROJECT_DIR"])  # noqa: F821
repo_root = project_dir.parents[1]
src = repo_root / "mission-control"
dst = project_dir / "data"

if not src.is_dir():
    raise SystemExit(f"[web] mission-control directory not found: {src}")


def read(name):
    return (src / name).read_text(encoding="utf-8")


def minify_js(text):
    return rjsmin.jsmin(text) if rjsmin else text


def minify_css(text):
    return rcssmin.cssmin(text) if rcssmin else text


def minify_markup(text):
    text = re.sub(r"<!--(?!\[if).*?-->", "", text, flags=re.S)
    return re.sub(r"\s*\n\s*", "\n", text).strip() + "\n"


html = read("index.html")
css = minify_css(read("styles.css"))
i18n = minify_js(read("i18n.js"))
app = minify_js(read("app.js"))
favicon = read("favicon.svg")

# Inline the favicon so the browser does not need a second request at all.
icon_uri = "data:image/svg+xml;base64," + base64.b64encode(
    minify_markup(favicon).encode("utf-8")
).decode("ascii")

html = html.replace('<link rel="icon" href="favicon.svg" type="image/svg+xml">',
                    f'<link rel="icon" href="{icon_uri}" type="image/svg+xml">')
html = html.replace('<link rel="stylesheet" href="styles.css">',
                    f"<style>{css}</style>")

scripts = '<script src="i18n.js"></script>\n<script src="app.js"></script>'
if scripts not in html:
    raise SystemExit("[web] expected script tags not found in index.html")
# Escape any literal closing tag inside the payload, not in the wrapper tag.
payload = f"{i18n}\n{app}".replace("</script", "<\\/script")
html = html.replace(scripts, f"<script>{payload}</script>")
html = minify_markup(html)

if dst.exists():
    shutil.rmtree(dst)
dst.mkdir(parents=True)

data = html.encode("utf-8")
with open(dst / "index.html.gz", "wb") as fh:
    with gzip.GzipFile(filename="", mode="wb", fileobj=fh, mtime=0) as gz:
        gz.write(data)

print(f"[web] bundled panel: {len(data) // 1024} kB minified, "
      f"{(dst / 'index.html.gz').stat().st_size // 1024} kB gzipped, single request")
