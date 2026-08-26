import glob

for f in glob.glob(r"tools\automation\*.ps1"):
    d = open(f, "rb").read()
    if not d.startswith(b"\xef\xbb\xbf"):
        open(f, "wb").write(b"\xef\xbb\xbf" + d)
        print("BOM added:", f)
    else:
        print("BOM ok:", f)
