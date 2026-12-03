#!/usr/bin/env bash
# Generates Fedora DNF/YUM repodata metadata for built Nova OS RPMs using createrepo_c
# when available, or a deterministic Python rpm-header repodata generator fallback.
set -euo pipefail

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd -- "${SCRIPT_DIR}/../.." && pwd)"

RPM_DIR="${REPO_ROOT}/build/rpm/RPMS"
OUT_DIR="${REPO_ROOT}/build/rpm-repo"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --rpm-dir) RPM_DIR="${2:-}"; shift 2 ;;
        --out-dir) OUT_DIR="${2:-}"; shift 2 ;;
        -h|--help)
            echo "Usage: $0 [--rpm-dir <dir>] [--out-dir <dir>]"
            exit 0
            ;;
        *)
            echo "ERROR: Unknown option: $1" >&2
            exit 2
            ;;
    esac
done

case "${OUT_DIR}" in
    /|/bin|/boot|/dev|/etc|/home|/lib|/lib64|/proc|/root|/run|/sbin|/sys|/usr|/var)
        echo "ERROR: Refusing unsafe repo output directory '${OUT_DIR}'." >&2
        exit 1
        ;;
esac

if [[ ! -d "${RPM_DIR}" ]]; then
    echo "ERROR: RPM directory not found: ${RPM_DIR}" >&2
    exit 1
fi

mapfile -t RPMS < <(find "${RPM_DIR}" -type f -name '*.rpm' | sort)
if [[ "${#RPMS[@]}" -eq 0 ]]; then
    echo "ERROR: No .rpm files found under ${RPM_DIR}" >&2
    exit 1
fi

rm -rf "${OUT_DIR}"
mkdir -p "${OUT_DIR}/Packages"
for rpm_file in "${RPMS[@]}"; do
    cp -f "${rpm_file}" "${OUT_DIR}/Packages/"
done

if command -v createrepo_c >/dev/null 2>&1; then
    createrepo_c "${OUT_DIR}"
    echo "[create-local-repo] Generated repodata via createrepo_c at ${OUT_DIR}"
    exit 0
fi

python3 - "${OUT_DIR}" <<'PYEOF'
import gzip
import hashlib
import os
import sys
import time
import xml.etree.ElementTree as ET
from pathlib import Path
import rpm

out_dir = Path(sys.argv[1])
pkg_dir = out_dir / "Packages"
repodata_dir = out_dir / "repodata"
repodata_dir.mkdir(parents=True, exist_ok=True)

ts = rpm.TransactionSet()
ts.setVSFlags(rpm._RPMVSF_NOSIGNATURES | rpm._RPMVSF_NODIGESTS)

rpm_paths = sorted(pkg_dir.glob("*.rpm"))
primary_root = ET.Element(
    "metadata",
    {"xmlns": "http://linux.duke.edu/metadata/common",
     "xmlns:rpm": "http://linux.duke.edu/metadata/rpm",
     "packages": str(len(rpm_paths))}
)
filelists_root = ET.Element(
    "filelists",
    {"xmlns": "http://linux.duke.edu/metadata/filelists",
     "packages": str(len(rpm_paths))}
)
other_root = ET.Element(
    "otherdata",
    {"xmlns": "http://linux.duke.edu/metadata/other",
     "packages": str(len(rpm_paths))}
)

def dec(val):
    if isinstance(val, bytes):
        return val.decode("utf-8", errors="replace")
    return "" if val is None else str(val)

def add_deps(parent, tag, names, flags, vers):
    if not names:
        return
    el = ET.SubElement(parent, tag)
    for i, name in enumerate(names):
        n = dec(name)
        attrs = {"name": n}
        f = flags[i] if flags and i < len(flags) else 0
        v = dec(vers[i]) if vers and i < len(vers) else ""
        sense = f & 0x0f
        if v and sense:
            if sense == 0x02:
                attrs["flags"] = "LT"
            elif sense == 0x04:
                attrs["flags"] = "GT"
            elif sense == 0x08:
                attrs["flags"] = "EQ"
            elif sense == 0x0a:
                attrs["flags"] = "LE"
            elif sense == 0x0c:
                attrs["flags"] = "GE"
            if "-" in v:
                ev, rel = v.rsplit("-", 1)
                if ":" in ev:
                    ep, ver = ev.split(":", 1)
                else:
                    ep, ver = "0", ev
                attrs["epoch"] = ep
                attrs["ver"] = ver
                attrs["rel"] = rel
            else:
                if ":" in v:
                    ep, ver = v.split(":", 1)
                else:
                    ep, ver = "0", v
                attrs["epoch"] = ep
                attrs["ver"] = ver
        ET.SubElement(el, "rpm:entry", attrs)

now_ts = int(time.time())
for p in rpm_paths:
    raw = p.read_bytes()
    pkg_sha = hashlib.sha256(raw).hexdigest()
    pkg_size = len(raw)
    with p.open("rb") as fh:
        hdr = ts.hdrFromFdno(fh.fileno())

    name = dec(hdr[rpm.RPMTAG_NAME])
    arch = dec(hdr[rpm.RPMTAG_ARCH])
    epoch = str(hdr[rpm.RPMTAG_EPOCH] or 0)
    ver = dec(hdr[rpm.RPMTAG_VERSION])
    rel = dec(hdr[rpm.RPMTAG_RELEASE])
    summary = dec(hdr[rpm.RPMTAG_SUMMARY])
    desc = dec(hdr[rpm.RPMTAG_DESCRIPTION])
    license_str = dec(hdr[rpm.RPMTAG_LICENSE])
    url = dec(hdr[rpm.RPMTAG_URL])
    srcrpm = dec(hdr[rpm.RPMTAG_SOURCERPM])
    buildtime = str(int(hdr[rpm.RPMTAG_BUILDTIME] or now_ts))
    instsize = str(int(hdr[rpm.RPMTAG_SIZE] or 0))
    archive_size = str(int(hdr[rpm.RPMTAG_ARCHIVESIZE] or 0))
    mtime = str(int(p.stat().st_mtime))

    pkg_el = ET.SubElement(primary_root, "package", {"type": "rpm"})
    ET.SubElement(pkg_el, "name").text = name
    ET.SubElement(pkg_el, "arch").text = arch
    ET.SubElement(pkg_el, "version", {"epoch": epoch, "ver": ver, "rel": rel})
    ET.SubElement(pkg_el, "checksum", {"type": "sha256", "pkgid": "YES"}).text = pkg_sha
    ET.SubElement(pkg_el, "summary").text = summary
    ET.SubElement(pkg_el, "description").text = desc
    ET.SubElement(pkg_el, "packager").text = "Nova OS Engineering"
    ET.SubElement(pkg_el, "url").text = url
    ET.SubElement(pkg_el, "time", {"file": mtime, "build": buildtime})
    ET.SubElement(pkg_el, "size", {"package": str(pkg_size), "installed": instsize, "archive": archive_size})
    ET.SubElement(pkg_el, "location", {"href": f"Packages/{p.name}"})
    fmt = ET.SubElement(pkg_el, "format")
    ET.SubElement(fmt, "rpm:license").text = license_str
    ET.SubElement(fmt, "rpm:vendor").text = "Nova OS"
    ET.SubElement(fmt, "rpm:group").text = "Unspecified"
    ET.SubElement(fmt, "rpm:sourcerpm").text = srcrpm
    add_deps(fmt, "rpm:provides", hdr[rpm.RPMTAG_PROVIDENAME], hdr[rpm.RPMTAG_PROVIDEFLAGS], hdr[rpm.RPMTAG_PROVIDEVERSION])
    add_deps(fmt, "rpm:requires", hdr[rpm.RPMTAG_REQUIRENAME], hdr[rpm.RPMTAG_REQUIREFLAGS], hdr[rpm.RPMTAG_REQUIREVERSION])

    fl_pkg = ET.SubElement(filelists_root, "package", {"pkgid": pkg_sha, "name": name, "arch": arch})
    ET.SubElement(fl_pkg, "version", {"epoch": epoch, "ver": ver, "rel": rel})
    files_list = [dec(f) for f in (hdr[rpm.RPMTAG_FILENAMES] or [])]
    modes = hdr[rpm.RPMTAG_FILEMODES] or []
    for i, fpath in enumerate(files_list):
        is_dir = i < len(modes) and ((modes[i] & 0o170000) == 0o040000)
        f_el = ET.SubElement(fl_pkg, "file", {"type": "dir"} if is_dir else {})
        f_el.text = fpath

    oth_pkg = ET.SubElement(other_root, "package", {"pkgid": pkg_sha, "name": name, "arch": arch})
    ET.SubElement(oth_pkg, "version", {"epoch": epoch, "ver": ver, "rel": rel})

repomd = ET.Element(
    "repomd",
    {"xmlns": "http://linux.duke.edu/metadata/repo",
     "xmlns:rpm": "http://linux.duke.edu/metadata/rpm"}
)
ET.SubElement(repomd, "revision").text = str(now_ts)

for kind, root_el in [("primary", primary_root), ("filelists", filelists_root), ("other", other_root)]:
    raw_xml = b'<?xml version="1.0" encoding="UTF-8"?>\n' + ET.tostring(root_el, encoding="utf-8")
    open_sha = hashlib.sha256(raw_xml).hexdigest()
    gz_bytes = gzip.compress(raw_xml, mtime=0)
    gz_sha = hashlib.sha256(gz_bytes).hexdigest()
    fname = f"{gz_sha}-{kind}.xml.gz"
    (repodata_dir / fname).write_bytes(gz_bytes)
    d = ET.SubElement(repomd, "data", {"type": kind})
    ET.SubElement(d, "checksum", {"type": "sha256"}).text = gz_sha
    ET.SubElement(d, "open-checksum", {"type": "sha256"}).text = open_sha
    ET.SubElement(d, "location", {"href": f"repodata/{fname}"})
    ET.SubElement(d, "timestamp").text = str(now_ts)
    ET.SubElement(d, "size").text = str(len(gz_bytes))
    ET.SubElement(d, "open-size").text = str(len(raw_xml))

(repodata_dir / "repomd.xml").write_bytes(
    b'<?xml version="1.0" encoding="UTF-8"?>\n' + ET.tostring(repomd, encoding="utf-8") + b'\n'
)
PYEOF
echo "[create-local-repo] Generated repodata (python rpm fallback) at ${OUT_DIR}"
