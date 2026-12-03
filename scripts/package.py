"""Rebuild the LifetimeGuard delivery folder and optional GitHub asset."""
import argparse
import hashlib
import json
from pathlib import Path
from tempfile import NamedTemporaryFile
import zipfile


ROOT = Path(__file__).resolve().parents[1]
DLL_NAME = "DStorageFileLifetimeGuard.dll"
WMP_DLL_NAME = "WMPLifetimeGuard.dll"
DLL_PATH = "reframework/plugins/"
LICENSE_NAMES = (
    "MinHook.txt",
    "REFramework.txt",
    "LLVM.txt",
    "COPYING.winpthreads.txt",
    "COPYING.MinGW-w64-runtime.txt",
)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def pack(path, files):
    path.parent.mkdir(parents=True, exist_ok=True)
    with NamedTemporaryFile(dir=path.parent, suffix=".zip.tmp", delete=False) as file:
        temporary = Path(file.name)
    try:
        with zipfile.ZipFile(temporary, "w") as archive:
            for name, data in sorted(files.items()):
                if name.startswith("/") or ".." in name.split("/") or "\\" in name or ":" in name:
                    raise ValueError("Unsafe ZIP member: " + name)
                info = zipfile.ZipInfo(name, (2026, 9, 30, 0, 0, 0))
                info.create_system = 3
                info.external_attr = 0o600 << 16
                info.compress_type = zipfile.ZIP_DEFLATED
                archive.writestr(info, data, compresslevel=9)
        with zipfile.ZipFile(temporary) as archive:
            if archive.testzip() or archive.namelist() != sorted(files):
                raise ValueError("ZIP inventory verification failed")
            for name, data in files.items():
                if archive.read(name) != data:
                    raise ValueError("ZIP content differs: " + name)
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)
    return dict(file=path.name, sha256=sha(path.read_bytes()), bytes=path.stat().st_size)


def source_files(directory):
    extensions = {".cpp", ".h", ".inl", ".lua"}
    return {path.relative_to(directory).as_posix(): path for path in sorted(directory.rglob("*"))
            if path.is_file() and path.suffix in extensions}


def installer_files(root, dll, version):
    info = (f"name=LifetimeGuard v{version}\r\nversion={version}\r\nauthor=Laz\r\n"
            "description=File and texture lifetime protection\r\ncategory=Gameplay\r\n"
            "NameAsBundle=DirectStorage File Lifetime Guard v0.1\r\n").encode("utf-8")
    files = {
        DLL_PATH + DLL_NAME: dll,
        "README.md": (root / "README.md").read_bytes(),
        "modinfo.ini": info,
    }
    return files


def release_folder(root, dist, dll, version, *, github=False):
    """Create the licensed delivery folder and, on request, the GitHub wrapper."""
    name = f"LifetimeGuard_v{version}"
    archive_name = name + ".zip"
    dist = dist.resolve()
    folder = dist / name
    if folder.resolve() != folder:
        raise ValueError("Release folder must be at its declared path")

    licenses = {"LICENSE": (root / "LICENSE").read_bytes()}
    for license_name in LICENSE_NAMES:
        licenses["licenses/" + license_name] = (root / "licenses" / license_name).read_bytes()
    for path in folder.rglob("*"):
        relative = path.relative_to(folder).as_posix()
        expected = path.is_dir() if relative == "licenses" else (
            relative in licenses or relative == archive_name
        ) and path.is_file()
        if not expected or path.resolve() != path:
            raise ValueError("Unexpected entry in release folder: " + relative)

    installer = folder / archive_name
    record = pack(installer, installer_files(root, dll, version))
    for relative, data in licenses.items():
        target = folder / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    record["release_folder"] = name
    record["accompanying_files"] = {relative: sha(data) for relative, data in licenses.items()}
    if github:
        distribution = {**licenses, archive_name: installer.read_bytes()}
        record["github_asset"] = pack(
            dist / archive_name,
            {f"{name}/{relative}": data for relative, data in distribution.items()},
        )
    return record


def verified_build(root, directory, *, wmp=False, require_tests=False):
    """Validate the binary, source snapshot and dependencies against the build receipt."""
    state = json.loads((directory / "build.json").read_text("utf-8"))
    if state["status"] != "BUILT" or any(call["returncode"] for call in state["calls"]):
        raise ValueError("Build did not finish successfully")
    if require_tests and not state["tests_passed"]:
        raise ValueError("Use a build that passed the isolated LifetimeGuard test suite")
    current = {name: sha(path.read_text("utf-8-sig").encode("utf-8"))
               for name, path in source_files(root / "src").items()}
    if current != state["source"]:
        raise ValueError("Current source changed after building")
    dependencies = json.loads((root / "third_party/manifest.json").read_text("utf-8"))
    if dependencies != state["dependencies"]:
        raise ValueError("Dependency manifest changed after building")
    for name, expected in dependencies.items():
        if sha((root / name).read_bytes()) != expected:
            raise ValueError("Dependency changed: " + name)
    dll_name = WMP_DLL_NAME if wmp else DLL_NAME
    dll = (directory / dll_name).read_bytes()
    if sha(dll) != state["binaries"][dll_name]:
        raise ValueError("DLL differs from the build receipt")
    return dll, state["version"]


def main(*, require_tests=False):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", required=True, type=Path)
    parser.add_argument("--out", type=Path, default=ROOT / "dist")
    parser.add_argument("--github", action="store_true", help="also wrap the folder for GitHub")
    args = parser.parse_args()
    directory = args.build.resolve()
    if not directory.is_relative_to(ROOT / "out"):
        raise ValueError("Use a build below this source tree's out directory")
    dll, version = verified_build(ROOT, directory, require_tests=require_tests)
    record = release_folder(ROOT, args.out, dll, version, github=args.github)
    print(json.dumps(record, indent=2))


if __name__ == "__main__":
    main()
