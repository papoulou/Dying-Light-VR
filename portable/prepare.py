"""Extract only the verified embedded resources without running the release."""
from pathlib import Path
import hashlib, sys, zipfile
base = Path(__file__).resolve().parents[1]
out = base / "b/portable24"
out.mkdir(parents=True, exist_ok=True)
raw = Path(sys.argv[1]).read_bytes()
if hashlib.sha256(raw).hexdigest() != "41e07c0f98535e53cbca8bba24436b816fc779d28a9d23586a64a6362a39750f":
    raise SystemExit("Expected the original portable v2.4.1 EXE")
payload = raw[10027764:10027764 + 121887155]
digest = hashlib.sha256(payload).hexdigest()
if digest != "323ed341eab8dfbcc8b262520f8dbb1ba27bb5aeaa92accd5b21ea48a17ebd40":
    raise SystemExit("Payload checksum mismatch")
(out / "payload.zip").write_bytes(payload)
with zipfile.ZipFile(out / "payload.zip") as z:
    if z.testzip() is not None:
        raise SystemExit("Invalid payload")
(out / "Hash.cs").write_text('static class Seal { public const int Count=152; public const string Hash="'+digest+'"; }')
