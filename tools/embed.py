import pathlib, sys
src=pathlib.Path(sys.argv[1]).read_bytes()
pathlib.Path(sys.argv[2]).write_text("#pragma once\nstatic const unsigned char HOME_HTML[] = {\n"+",\n".join(",".join(str(x) for x in src[i:i+32]) for i in range(0,len(src),32))+"\n};\n", encoding="ascii")
