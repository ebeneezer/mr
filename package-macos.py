"""Stage the native macOS release and make its Mach-O dependencies relocatable."""

import argparse
import hashlib
import io
import json
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request


def output(*command):
    return subprocess.check_output(command, text=True).strip()


def macos_version(value):
    components = tuple(map(int, value.split(".")))
    if not 1 <= len(components) <= 3:
        raise ValueError(f"Invalid macOS version: {value}")
    return components + (0,) * (3 - len(components))


def macho_dependencies(path, minimum):
    if output("lipo", "-archs", path) != "arm64":
        raise ValueError(f"{path}: expected arm64")
    commands = output("otool", "-l", path)
    target = re.search(r"cmd LC_BUILD_VERSION\s+cmdsize \d+\s+platform 1\s+minos ([\d.]+)", commands)
    if target is None:
        target = re.search(r"cmd LC_VERSION_MIN_MACOSX\s+cmdsize \d+\s+version ([\d.]+)", commands)
    if target is None or macos_version(target[1]) > minimum:
        required = target[1] if target is not None else "unknown"
        raise ValueError(f"{path}: requires macOS {required}, exceeds the package target")
    libraries = re.findall(
        r"cmd LC_(?:LOAD|LOAD_WEAK|LOAD_UPWARD|REEXPORT|LAZY_LOAD)_DYLIB\s+"
        r"cmdsize \d+\s+name (.+) \(offset \d+\)", commands
    )
    rpaths = re.findall(r"cmd LC_RPATH\s+cmdsize \d+\s+path (.+) \(offset \d+\)", commands)
    return libraries, rpaths


def system_library(name):
    return name.startswith(("/usr/lib/", "/System/Library/"))


def resolve_load_path(name, original, executable):
    if name.startswith("@loader_path/"):
        return original.parent / name.removeprefix("@loader_path/")
    if name.startswith("@executable_path/"):
        return executable.parent / name.removeprefix("@executable_path/")
    return Path(name)


def bundle_libraries(executable, staged_executable, library_directory, minimum):
    cellar = Path(output("brew", "--cellar")).resolve(strict=True)
    executable = executable.resolve()
    library_directory.mkdir()
    pending = {executable: staged_executable}
    libraries = {}
    kegs = set()
    while pending:
        original, staged = pending.popitem()
        names, rpaths = macho_dependencies(original, minimum)
        changes = []
        if staged != staged_executable:
            changes.extend(("-id", f"@loader_path/{staged.name}"))
        for rpath in rpaths:
            changes.extend(("-delete_rpath", rpath))
        for name in names:
            if system_library(name):
                continue
            candidates = [
                resolve_load_path(rpath, original, executable) / name.removeprefix("@rpath/")
                for rpath in rpaths
            ] if name.startswith("@rpath/") else [resolve_load_path(name, original, executable)]
            source = next((path for path in candidates if path.is_absolute() and path.is_file()), None)
            if source is None:
                raise ValueError(f"{original}: cannot resolve dependency {name}")
            source = source.resolve(strict=True)
            relative = source.relative_to(cellar)
            keg = cellar.joinpath(*relative.parts[:2])
            kegs.add(keg)
            bundled = library_directory / source.name
            previous = libraries.get(source.name)
            if previous is None:
                libraries[source.name] = source
                shutil.copyfile(source, bundled)
                pending[source] = bundled
            elif source != previous:
                raise ValueError(f"Library name collision: {source} and {previous}")
            prefix = "@loader_path/../lib/" if staged == staged_executable else "@loader_path/"
            changes.extend(("-change", name, prefix + bundled.name))
        if changes:
            subprocess.run(["install_name_tool", *changes, staged], check=True)

    for staged in [*sorted(library_directory.iterdir()), staged_executable]:
        names, rpaths = macho_dependencies(staged, minimum)
        for name in names:
            if system_library(name):
                continue
            if not name.startswith("@loader_path/"):
                raise ValueError(f"{staged}: unexpected dependency {name}")
            resolved = (staged.parent / name.removeprefix("@loader_path/")).resolve(strict=True)
            if resolved.parent != library_directory.resolve():
                raise ValueError(f"{staged}: dependency escapes the library directory: {name}")
        if rpaths:
            raise ValueError(f"{staged}: unexpected runtime search paths: {rpaths}")
        subprocess.run(["codesign", "--force", "--sign", "-", staged], check=True)
        subprocess.run(["codesign", "--verify", "--strict", staged], check=True)
    return sorted(kegs)


def copy_notices(keg, licenses):
    target = licenses / keg.parent.name / keg.name
    target.mkdir(parents=True)
    notices = [
        file for file in sorted(keg.iterdir())
        if file.is_file() and re.match(r"^(LICEN[CS]E|COPYING|COPYRIGHT|NOTICE|AUTHORS|LGPL|GPL)", file.name, re.I)
    ]
    if not notices:
        raise ValueError(f"No license notices found for {keg}")
    metadata = keg / "sbom.spdx.json"
    formulas = sorted((keg / ".brew").glob("*.rb"))
    if not formulas:
        raise ValueError(f"No Homebrew build formula found for {keg}")
    for file in [*notices, *formulas]:
        shutil.copyfile(file, target / file.name)
    if metadata.is_file():
        shutil.copyfile(metadata, target / metadata.name)

    if keg.parent.name == "freetype":
        # The bottle's LICENSE.TXT refers to texts distributed only in the source archive.
        packages = json.loads(metadata.read_text())["packages"]
        source = next(package for package in packages if package["SPDXID"] == "SPDXRef-Archive-freetype-src")
        checksum = next(item["checksumValue"] for item in source["checksums"] if item["algorithm"] == "SHA256")
        with urllib.request.urlopen(source["downloadLocation"], timeout=30) as response:
            contents = response.read()
        if hashlib.sha256(contents).hexdigest() != checksum:
            raise ValueError("FreeType source archive checksum mismatch")
        with tarfile.open(fileobj=io.BytesIO(contents)) as archive:
            for member in archive.getmembers():
                if member.isfile() and member.name.endswith(("/docs/FTL.TXT", "/docs/GPLv2.TXT")):
                    (target / Path(member.name).name).write_bytes(archive.extractfile(member).read())
        for name in ("FTL.TXT", "GPLv2.TXT"):
            if not (target / name).is_file():
                raise ValueError(f"FreeType source archive is missing {name}")


def package(args):
    if not re.fullmatch(r"\d+\.\d+\.\d+", args.version) or not re.fullmatch(r"[0-9]+", args.epoch):
        raise ValueError("Expected a release version and a decimal build epoch")
    minimum = macos_version(args.minimum)
    if output(args.executable.resolve(), "--version") != f"mr {args.version}":
        raise ValueError("The editor version differs from the package version")

    name = f"mr-{args.version}-build-{args.epoch}-macos-arm64"
    args.output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".mr-macos-", dir=args.output) as directory:
        root = Path(directory) / name
        binary = root / "bin" / "mr"
        manuals = root / "share" / "doc" / "mr"
        licenses = root / "share" / "licenses" / "mr"
        macros = root / "share" / "mr" / "macros"
        for path in (binary.parent, manuals, licenses):
            path.mkdir(parents=True)
        shutil.copyfile(args.executable, binary)
        binary.chmod(0o755)
        shutil.copyfile(args.help_file, binary.with_name("mr.hlp"))
        for manual in args.manuals:
            shutil.copyfile(manual, manuals / manual.name)
        shutil.copyfile("tvision/COPYRIGHT", licenses / "TVISION-COPYRIGHT")
        for macro in args.macros:
            target = macros / macro.relative_to("mrmac/macros")
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(macro, target)

        for keg in bundle_libraries(args.executable, binary, root / "lib", minimum):
            copy_notices(keg, licenses)
        installer = root / "install.sh"
        installer.write_text(Path("install-macos.sh").read_text().replace("@MR_MINIMUM_MACOS@", args.minimum))
        installer.chmod(0o755)

        archive = Path(directory) / f"{name}.zip"
        subprocess.run(["ditto", "-c", "-k", "--norsrc", "--keepParent", root, archive], check=True)
        checksum = archive.with_suffix(".zip.sha256")
        checksum.write_text(f"{output('shasum', '-a', '256', archive).split()[0]}  {archive.name}\n")
        archive.replace(args.output / archive.name)
        checksum.replace(args.output / checksum.name)
        print(f"Wrote {args.output / archive.name} and {checksum.name}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("version")
    parser.add_argument("epoch")
    parser.add_argument("minimum")
    parser.add_argument("output", type=Path)
    parser.add_argument("executable", type=Path)
    parser.add_argument("help_file", type=Path)
    parser.add_argument("--manuals", type=Path, nargs="+", required=True)
    parser.add_argument("--macros", type=Path, nargs="+", required=True)
    try:
        package(parser.parse_args())
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Cannot package MR for macOS: {error}\n")
