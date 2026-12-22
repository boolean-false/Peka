"""Подписи каталогов и выпусков. Закрытый ключ читает только OpenSSL."""
import os
from pathlib import Path
import subprocess
import tempfile

ED25519 = bytes.fromhex("302a300506032b6570032100")


def openssl(*args):
    return subprocess.check_output([os.getenv("OPENSSL", "openssl"), *args])


def public_key(key):
    der = openssl("pkey", "-in", key, "-pubout", "-outform", "DER")
    if len(der) != len(ED25519) + 32 or not der.startswith(ED25519):
        raise ValueError("Нужен ключ Ed25519")
    return der[len(ED25519):]


def signature(message, key):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "manifest.json"
        path.write_bytes(message)
        return openssl("pkeyutl", "-sign", "-inkey", key, "-rawin", "-in", path)


def verify(message, sig, public):
    if len(sig) != 64 or len(message) > 16384:
        raise ValueError("Проверьте размер подписи и манифеста")
    with tempfile.TemporaryDirectory() as tmp:
        key, data, proof = (Path(tmp) / name for name in ("public.der", "manifest.json", "manifest.sig"))
        key.write_bytes(ED25519 + public)
        data.write_bytes(message)
        proof.write_bytes(sig)
        openssl("pkeyutl", "-verify", "-pubin", "-inkey", key, "-keyform", "DER",
                "-rawin", "-in", data, "-sigfile", proof)
