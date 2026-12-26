"""Makes the studio's symbol files from the npm packages @material-symbols/svg-400 (Apache 2.0) and simple-icons (CC0),
and Google's list of search words. build-lib.py MATERIAL_FOLDER SIMPLE_FOLDER WORDS_JSON"""
import gzip, json, pathlib, re, sys
material, simple, words = map(pathlib.Path, sys.argv[1:4]); out = pathlib.Path(__file__).resolve().parent / "www/lib"
def put(name, data): b = json.dumps(data, separators=(",", ":"), ensure_ascii=False).encode(); (out / name).write_bytes(b); (out / (name + ".gz")).write_bytes(gzip.compress(b, 9, mtime=0)); print(name, len(b) >> 10, "KB")
path = lambda f: "".join(re.findall(r'<path[^>]* d="([^"]+)"', f.read_text()))
for style in ("sharp", "rounded", "outlined"):
    d = {}
    for f in sorted((material / style).glob("*.svg")):
        n = f.stem; full = n.endswith("-fill"); n = n.removesuffix("-fill"); d.setdefault(n, ["", ""])[full] = path(f)
    put(style + ".json", {n: v if v[0] != v[1] else v[:1] for n, v in d.items()})
names = set(d); t = words.read_text(); info = {i["name"]: (i.get("popularity", 0), i.get("tags", [])) for i in json.loads(t[t.index("{"):])["icons"]}
put("names.json", [[n, " ".join(x for x in info.get(n, (0, []))[1] if x not in n)[:120]] for n in sorted(names, key=lambda n: -info.get(n, (0, 0))[0])])
b = json.loads((simple / "data/simple-icons.json").read_text()); b = b["icons"] if isinstance(b, dict) else b; slug = lambda i: i.get("slug") or re.sub(r"[^a-z0-9]", "", i["title"].lower().replace("+", "plus").replace(".", "dot").replace("&", "and"))
put("brands.json", {slug(i): [i["title"], "#" + i["hex"], path(f)] for i in b if (f := simple / "icons" / (slug(i) + ".svg")).exists()})
