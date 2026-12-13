"""Extract only the verified embedded resources without running the release."""
from pathlib import Path
import hashlib, sys, zipfile
base = Path(__file__).resolve().parents[1]
out = base / "b/portable25"
out.mkdir(parents=True, exist_ok=True)
raw = Path(sys.argv[1]).read_bytes()
if hashlib.sha256(raw).hexdigest() != "654949e1aa20eba7b9bb710e1665544f0ab9e3891ca7559c815d5f2b5a0fec82":
    raise SystemExit("Expected the original portable v2.5.0 EXE")
payload = raw[10028804:10028804 + 123532290]
digest = hashlib.sha256(payload).hexdigest()
if digest != "cae30ac54407adea20bd64dae430a6247b8edb418da76993b845443dc51895a5":
    raise SystemExit("Payload checksum mismatch")
(out / "payload.zip").write_bytes(payload)
with zipfile.ZipFile(out / "payload.zip") as z:
    if z.testzip() is not None:
        raise SystemExit("Invalid payload")
(out / "Hash.cs").write_text('static class Seal { public const int Count=158; public const string Hash="'+digest+'"; }')
