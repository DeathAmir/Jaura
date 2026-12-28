import pathlib, sys, base64, re
source = pathlib.Path(sys.argv[1])
src = source.read_bytes()
font = source.parent / "Vazirmatn-Bold.woff2"
src = src.replace(b"__JAURA_FONT__", base64.b64encode(font.read_bytes()))
icons = {p.stem: p.read_text(encoding="utf-8").strip() for p in (source.parent / "lucide").glob("*.svg")}
def write_page(src, path, name):
    for icon, svg in icons.items():
        src = src.replace(("__LUCIDE_" + icon.replace("-", "_").upper() + "__").encode(), svg.encode())
    if re.search(rb"__LUCIDE_[A-Z_]+__", src):
        raise ValueError("Unresolved Lucide icon")
    path.write_text("#pragma once\nstatic const unsigned char "+name+"[] = {\n"+",\n".join(",".join(str(x) for x in src[i:i+32]) for i in range(0,len(src),32))+"\n};\n", encoding="ascii")
write_page(src, pathlib.Path(sys.argv[2]), "HOME_HTML")
write_page((source.parent / "chrome.html").read_bytes(), pathlib.Path(sys.argv[2]).with_name("chrome_html.h"), "CHROME_HTML")
header = pathlib.Path(sys.argv[2]).with_name("lucide_icons.h")
header.write_text("#pragma once\nnamespace lucide {\n" + "\n".join('inline constexpr char '+name.replace("-", "_")+'[] = R"LUCIDE('+svg+')LUCIDE";' for name, svg in sorted(icons.items()))+"\n}\n", encoding="utf-8")
