import pathlib, sys, base64
src=pathlib.Path(sys.argv[1]).read_bytes()
font=pathlib.Path(sys.argv[1]).parent / "Vazirmatn-Bold.woff2"
src=src.replace(b"__JAURA_FONT__",base64.b64encode(font.read_bytes()))
pathlib.Path(sys.argv[2]).write_text("#pragma once\nstatic const unsigned char HOME_HTML[] = {\n"+",\n".join(",".join(str(x) for x in src[i:i+32]) for i in range(0,len(src),32))+"\n};\n", encoding="ascii")
