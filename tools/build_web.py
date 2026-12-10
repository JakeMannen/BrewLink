#!/usr/bin/env python3
"""
Bundle, minify, and gzip-compress BrewLink's web/ assets into src/web_page.h.
Uses only Python 3 standard library modules (zero external dependencies).
"""

import gzip
import hashlib
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WEB_DIR = ROOT / "web"
OUT_HEADER = ROOT / "src" / "web_page.h"


def minify_css(css: str) -> str:
    css = re.sub(r"/\*.*?\*/", "", css, flags=re.S)
    css = re.sub(r"\s+", " ", css)
    css = re.sub(r"\s*([{}:;,>+~])\s*", r"\1", css)
    css = css.replace(";}", "}")
    return css.strip()


def minify_js(js: str) -> str:
    # Conservative line-level minifier: preserves strings/regexes safely
    js = re.sub(r"/\*.*?\*/", "", js, flags=re.S)
    lines = []
    for raw_line in js.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("//"):
            continue
        lines.append(line)
    return "\n".join(lines)


def minify_svg(svg: str) -> str:
    svg = re.sub(r"<!--.*?-->", "", svg, flags=re.S)
    svg = re.sub(r">\s+<", "><", svg)
    svg = re.sub(r"\s+", " ", svg)
    return svg.strip()


def minify_html(html: str) -> str:
    # Keep placeholder intact while stripping other HTML comments
    placeholder = "<!-- INLINE_FAVICON_SVG -->"
    html = html.replace(placeholder, "__BREWLINK_FAVICON_PLACEHOLDER__")
    html = re.sub(r"<!--.*?-->", "", html, flags=re.S)
    lines = [ln.strip() for ln in html.splitlines() if ln.strip()]
    out = "\n".join(lines)
    out = re.sub(r">\n+<", "><", out)
    out = out.replace("__BREWLINK_FAVICON_PLACEHOLDER__", placeholder)
    return out.strip()


def format_c_string(text: str) -> str:
    escaped = text.replace("\\", "\\\\").replace('"', '\\"')
    return f'"{escaped}"'


def format_c_byte_array(data: bytes, cols: int = 16) -> str:
    rows = []
    for i in range(0, len(data), cols):
        chunk = data[i : i + cols]
        rows.append("    " + ", ".join(f"0x{b:02x}" for b in chunk))
    return ",\n".join(rows)


def main() -> None:
    html_src = (WEB_DIR / "index.html").read_text(encoding="utf-8")
    css_src = (WEB_DIR / "style.css").read_text(encoding="utf-8")
    js_src = (WEB_DIR / "app.js").read_text(encoding="utf-8")
    svg_src = (WEB_DIR / "favicon.svg").read_text(encoding="utf-8")

    css_min = minify_css(css_src)
    js_min = minify_js(js_src)
    svg_min = minify_svg(svg_src)
    html_min = minify_html(html_src)

    # Inline favicon SVG (without redundant xmlns in inline HTML context)
    inline_svg = svg_min.replace(' xmlns="http://www.w3.org/2000/svg"', "")
    bundled = html_min.replace("<!-- INLINE_FAVICON_SVG -->", inline_svg)
    bundled = bundled.replace(
        '<link rel="stylesheet" href="style.css">', f"<style>{css_min}</style>"
    )
    bundled = bundled.replace(
        '<script src="app.js"></script>', f"<script>\n{js_min}\n</script>"
    )

    raw_bytes = bundled.encode("utf-8")
    gz_bytes = gzip.compress(raw_bytes, compresslevel=9, mtime=0)
    etag = '"bl-' + hashlib.sha256(gz_bytes).hexdigest()[:12] + '"'

    header = (
        "/**\n"
        " * @file web_page.h\n"
        " * @brief Auto-generated pre-compressed Web UI assets for BrewLink Gateway.\n"
        " *        DO NOT EDIT MANUALLY — edit files in web/ and run:\n"
        " *            python3 tools/build_web.py\n"
        " */\n\n"
        "#ifndef BREWLINK_WEB_PAGE_H\n"
        "#define BREWLINK_WEB_PAGE_H\n\n"
        "#include <stddef.h>\n"
        "#include <stdint.h>\n\n"
        f"static const char PAGE_FAVICON_SVG[] = {format_c_string(svg_min)};\n\n"
        f"static const char PAGE_INDEX_ETAG[] = {format_c_string(etag)};\n\n"
        f"static const size_t PAGE_INDEX_HTML_GZ_LEN = {len(gz_bytes)};\n\n"
        "static const uint8_t PAGE_INDEX_HTML_GZ[] = {\n"
        f"{format_c_byte_array(gz_bytes)}\n"
        "};\n\n"
        "#endif // BREWLINK_WEB_PAGE_H\n"
    )

    OUT_HEADER.write_text(header, encoding="utf-8")
    ratio = (1.0 - len(gz_bytes) / len(raw_bytes)) * 100.0
    print(
        f"Generated {OUT_HEADER.relative_to(ROOT)}: "
        f"raw={len(raw_bytes):,} B -> gzip={len(gz_bytes):,} B ({ratio:.1f}% reduction), ETag={etag}"
    )


if __name__ == "__main__":
    main()
