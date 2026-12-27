"""Choose the newest common stable CEF build for x86 and x64; verify archive hashes."""
import argparse, hashlib, json, pathlib, re, tarfile, urllib.request, urllib.parse
BASE = "https://cef-builds.spotifycdn.com/"
def get(url):
    return urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent":"Jaura-build/0.1"}),timeout=120)
def versions(index, platform):
    result={}
    for v in index[platform]["versions"]:
        if v.get("channel","stable")!="stable": continue
        if int(v["chromium_version"].split(".")[0])<138: continue
        for f in v["files"]:
            if f["type"]=="minimal":
                result[v["cef_version"]]=(v,f);break
    return result
def main():
    p=argparse.ArgumentParser()
    p.add_argument("--arch",choices=["x86","x64"],required=True)
    p.add_argument("--output",type=pathlib.Path,required=True)
    p.add_argument("--version")
    a=p.parse_args()
    with get(BASE+"index.json") as response:index=json.load(response)
    x86,x64=versions(index,"windows32"),versions(index,"windows64")
    common=set(x86)&set(x64)
    if a.version:
        if a.version not in common:raise SystemExit("Requested version unavailable in both stable architectures")
        version=a.version
    else:
        if not common:raise SystemExit("No common stable CEF >=138 for both architectures")
        version=max(common,key=lambda k:tuple(map(int,x64[k][0]["chromium_version"].split("."))))
    v,f=(x64 if a.arch=="x64" else x86)[version]
    name=f["name"]
    if not re.fullmatch(r"cef_binary_[A-Za-z0-9+._-]+_minimal\.tar\.bz2",name):raise ValueError("Unexpected archive name")
    a.output.mkdir(parents=True,exist_ok=True)
    archive=a.output/name
    print(f"CEF {version}, Chromium {v['chromium_version']}, {a.arch}, {f['size']/1024**2:.1f} MiB archive",flush=True)
    if not archive.exists():
        temp=archive.with_suffix(".part")
        with get(BASE+urllib.parse.quote(name)) as response,temp.open("wb") as out:
            while chunk:=response.read(1024*1024):out.write(chunk)
        temp.replace(archive)
    with archive.open("rb") as stream:digest=hashlib.file_digest(stream,"sha1").hexdigest()
    if digest.lower()!=f["sha1"].lower() or archive.stat().st_size!=f["size"]:
        archive.unlink();raise ValueError("CEF archive checksum or size mismatch")
    root=a.output/name.removesuffix(".tar.bz2")
    if not (root/"Release"/"bootstrap.exe").exists():
        with tarfile.open(archive,"r:bz2") as stream:stream.extractall(a.output,filter="data")
    if not (root/"Release"/"bootstrap.exe").exists():raise RuntimeError("Sandbox bootstrap missing")
    if not (root/"Release"/"libcef.dll").exists():raise RuntimeError("CEF runtime missing")
    (a.output/"cef-root.txt").write_text(str(root.resolve()),encoding="utf-8")
    (a.output/"cef-version.txt").write_text(version,encoding="utf-8")
    with archive.open("rb") as stream:sha256=hashlib.file_digest(stream,"sha256").hexdigest()
    (a.output/"cef-download.json").write_text(json.dumps({"url":BASE+urllib.parse.quote(name),"file":name,"folder":root.name,"sha256":sha256}),encoding="utf-8")
    print("CEF_ROOT="+str(root.resolve()))
if __name__=="__main__":main()
