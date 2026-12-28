import pathlib, sys, base64, re, json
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
locales = {p.stem:json.loads(p.read_text(encoding="utf-8")) for p in (source.parent/"locales").glob("*.json")}
assert set(locales)=={"en","fa","de"}
assert all(set(v)==set(locales["en"]) for v in locales.values())
# Home has a Persian source; replace only exact static phrases, longest first.
home=src.decode("utf-8")
home_keys=["New tab","Open source ↗","Search the web","Search with Google","Search","Quick access","GitHub","YouTube","Wikipedia","Jau language","History","Downloads","Private browsing","Cookies","Jaura updates","All releases ↗","Checking releases…","Announcements","View announcements ↗","Loading announcements…","Report an issue","Update","GitHub is unavailable. Use the link above.","No release published yet.","No announcements published yet."]
dest=pathlib.Path(sys.argv[2])
for lang, mapping in locales.items():
    page=home.replace('lang="fa" dir="rtl"',f'lang="{lang}" dir="{"rtl" if lang=="fa" else "ltr"}"')
    for key in sorted(home_keys,key=lambda x:len(locales["fa"][x]),reverse=True):
        page=page.replace(locales["fa"][key],mapping[key])
    write_page(page.encode(), dest.with_name("home_html_"+lang+".h"),"HOME_HTML_"+lang.upper())
# Keep a generated index header for build compatibility.
dest.write_text("#pragma once\n"+ "\n".join('#include "home_html_'+l+'.h"' for l in locales),encoding="ascii")
chrome=(source.parent / "chrome.html").read_bytes().replace(b"__JAURA_FONT__",base64.b64encode(font.read_bytes())).replace(b"__JAURA_LOCALES__",json.dumps(locales,ensure_ascii=True).encode())
write_page(chrome,dest.with_name("chrome_html.h"),"CHROME_HTML")
def lit(s): return 'R"JI18N('+s+')JI18N"'
locale_header=dest.with_name("locales.h")
locale_header.write_text("#pragma once\n#include <string>\n#include <unordered_map>\nnamespace jaura { inline const std::unordered_map<std::string,std::unordered_map<std::string,std::string>> localizations={\n"+",\n".join("{"+lit(lang)+",{"+",".join("{"+lit(k)+","+lit(v)+"}" for k,v in m.items())+"}}" for lang,m in locales.items())+"}; }\n",encoding="utf-8")
header = pathlib.Path(sys.argv[2]).with_name("lucide_icons.h")
header.write_text("#pragma once\nnamespace lucide {\n" + "\n".join('inline constexpr char '+name.replace("-", "_")+'[] = R"LUCIDE('+svg+')LUCIDE";' for name, svg in sorted(icons.items()))+"\n}\n", encoding="utf-8")

font_b64=base64.b64encode(font.read_bytes())+b"\0"
(dest.with_name("jaura_font.h")).write_text("#pragma once\ninline constexpr char JAURA_FONT_BASE64[] = {\n"+",\n".join(",".join(str(x) for x in font_b64[i:i+32]) for i in range(0,len(font_b64),32))+"\n};\n",encoding="ascii")
