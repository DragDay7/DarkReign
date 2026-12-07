"""Install the private display-only build at the final Dark Reign port paths."""

from argparse import ArgumentParser
from concurrent.futures import ThreadPoolExecutor
from hashlib import file_digest
from io import BytesIO
import os
from pathlib import Path
import re
from secrets import token_hex
from shlex import quote
import stat
import tarfile

import paramiko


PROJECT = Path(__file__).resolve().parents[3]
ART = PROJECT / "artifacts/portmaster"
PORTS = {
    "rg353v": "/roms/ports",
    "rg353vs": "/roms/ports",
    "rgcubexx": "/userdata/roms/ports",
}


def command(client, script, timeout=15):
    _, stdout, stderr = client.exec_command(f"bash -c {quote(script)}", timeout=timeout)
    error = stderr.read().decode(errors="replace").strip()
    output = stdout.read().decode(errors="replace").strip()
    status = stdout.channel.recv_exit_status()
    if status:
        raise RuntimeError(error or output or f"remote exit status {status}")
    return output


def is_regular(path):
    attrs = path.lstat()
    return stat.S_ISREG(attrs.st_mode) and not (
        getattr(attrs, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
    )


def get_inputs():
    assets = ART / "private/gamedata"
    build = ART / "build-zig"
    pair = ART / "graphics/gl4es-egl-config-pair/gl4es.aarch64"
    files = {
        "Dark Reign.sh": PROJECT / "ports/portmaster/package/Dark Reign.sh",
        "darkreign/darkreign.aarch64": build / "native-frontend-display",
        "darkreign/gl4es.aarch64/libGL.so.1": pair / "libGL.so.1",
        "darkreign/gl4es.aarch64/libEGL.so.1": pair / "libEGL.so.1",
        "darkreign/libs.aarch64/libsmacker.so.1": build / "media/libsmacker.so.1",
    }
    entries = sorted(path for path in assets.rglob("*") if not path.is_dir())
    if len(entries) != 1406:
        raise ValueError(f"Expected the verified 1,406-file private stage, found {len(entries)} files")
    files.update({f"darkreign/gamedata/{path.relative_to(assets).as_posix()}": path for path in entries})
    hashes = {}
    for name, path in files.items():
        if not is_regular(path) or any(character in name for character in "\r\n\\"):
            raise ValueError(f"Invalid deployment input: {path}")
        with path.open("rb") as source:
            hashes[name] = file_digest(source, "sha256").hexdigest()
    return files, hashes


class UploadStream:
    def __init__(self, channel):
        self.channel = channel

    def write(self, data):
        self.channel.sendall(data)
        return len(data)


def upload(client, stage, files, hashes):
    # Stream directly without keeping a second local archive of the GOG data.
    with client.get_transport().open_session(timeout=10) as channel:
        channel.settimeout(90)
        channel.exec_command(f"tar -xf - -C {quote(stage)}")
        try:
            with tarfile.open(fileobj=UploadStream(channel), mode="w|", bufsize=256 * 1024) as archive:
                for name, path in files.items():
                    archive.add(path, arcname=name, recursive=False)
                manifest = "".join(f"{digest}  {name}\n" for name, digest in hashes.items()).encode("utf-8")
                info = tarfile.TarInfo("SHA256SUMS")
                info.size = len(manifest)
                archive.addfile(info, BytesIO(manifest))
            channel.shutdown_write()
            error = channel.makefile_stderr().read().decode(errors="replace").strip()
            status = channel.recv_exit_status()
            if status:
                raise RuntimeError(error or f"remote tar exited with status {status}")
        except (OSError, paramiko.SSHException) as error:
            raise RuntimeError(f"Private archive stream: {type(error).__name__}: {error}") from error


def deploy(device, ports, files, hashes):
    stage = f"{ports}/.darkreign-stage-{token_hex(8)}"
    lock = f"{ports}/.darkreign-install-lock"
    launcher = f"{ports}/Dark Reign.sh"
    destination = f"{ports}/darkreign"
    with paramiko.SSHClient() as client:
        client.load_host_keys(str(Path.home() / ".ssh/known_hosts"))
        client.connect(device, username="root", password=os.environ["HANDHELD_ROOT_PASSWORD"],
                       allow_agent=False, look_for_keys=False, timeout=5, auth_timeout=5)
        check_empty = f"""for path in {quote(launcher)} {quote(destination)}; do
            if [ -e "$path" ] || [ -L "$path" ]; then
                printf 'Refusing to overwrite %s\\n' "$path" >&2; exit 1
            fi
        done"""
        command(client, f"set -eu; {check_empty}; umask 077; mkdir {quote(stage)}")
        try:
            upload(client, stage, files, hashes)
            print(f"{device}: uploads complete; checking on-device hashes.", flush=True)
            output = command(client, f"""set -eu
                cd {quote(stage)}
                sha256sum -c SHA256SUMS >/dev/null
                bash -n 'Dark Reign.sh'
                chmod 755 'Dark Reign.sh' darkreign/darkreign.aarch64
                mkdir {quote(lock)}
                trap 'rmdir {quote(lock)}' EXIT
                {check_empty}
                mv -T darkreign {quote(destination)}
                if ! mv -nT 'Dark Reign.sh' {quote(launcher)} || [ -e 'Dark Reign.sh' ]; then
                    mv -T {quote(destination)} darkreign
                    exit 1
                fi
                sha256sum {quote(destination)}/darkreign.aarch64
                test -x {quote(launcher)}
            """, timeout=150)
            return output
        finally:
            command(client, f"rm -rf -- {quote(stage)}")


def replace_binary(device, ports, source, previous, digest):
    root = f"{ports}/darkreign"
    destination = f"{root}/darkreign.aarch64"
    expected = f"{previous}  darkreign.aarch64"
    ready = f"""
        cd {quote(root)}
        test -f darkreign.aarch64 && test ! -L darkreign.aarch64
        printf '%s\\n' {quote(expected)} | sha256sum -c >/dev/null
        if pgrep -x 'darkreign[.]aarch' >/dev/null; then
            echo 'Exit Dark Reign before replacing its test binary' >&2
            exit 1
        fi
    """
    with paramiko.SSHClient() as client:
        client.load_host_keys(str(Path.home() / ".ssh/known_hosts"))
        client.connect(device, username="root", password=os.environ["HANDHELD_ROOT_PASSWORD"],
                       allow_agent=False, look_for_keys=False, timeout=5, auth_timeout=5)
        stage = command(client, f"set -eu; {ready}\nmktemp {quote(root)}/.display-binary.XXXXXXXX")
        try:
            with client.open_sftp() as sftp:
                sftp.get_channel().settimeout(35)
                sftp.put(str(source), stage)
            return command(client, f"""set -eu
                {ready}
                printf '%s  %s\\n' {quote(digest)} {quote(stage)} | sha256sum -c >/dev/null
                chmod 755 {quote(stage)}
                mv -fT {quote(stage)} {quote(destination)}
                sha256sum {quote(destination)}
                test -x {quote(destination)}
            """)
        finally:
            command(client, f"rm -f -- {quote(stage)}")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("--device", action="append", choices=PORTS)
    parser.add_argument("--replace-binary-sha256", metavar="INSTALLED_SHA256")
    args = parser.parse_args()
    devices = args.device or PORTS
    previous = args.replace_binary_sha256
    if previous:
        if not re.fullmatch(r"[a-f0-9]{64}", previous):
            parser.error("--replace-binary-sha256 requires a lowercase SHA-256")
        source = ART / "build-zig/native-frontend-display"
        with source.open("rb") as binary:
            digest = file_digest(binary, "sha256").hexdigest()
    else:
        files, hashes = get_inputs()
        print(f"Installing {len(files)} verified private inputs per device.", flush=True)
    with ThreadPoolExecutor() as pool:
        tasks = {
            host: (pool.submit(replace_binary, host, PORTS[host], source, previous, digest)
                   if previous else pool.submit(deploy, host, PORTS[host], files, hashes))
            for host in dict.fromkeys(devices)
        }
        failed = False
        for host, job in tasks.items():
            try:
                print(f"{host}: {job.result()}", flush=True)
            except (OSError, RuntimeError, paramiko.SSHException) as error:
                print(f"{host}: {type(error).__name__}: {error or '(no details)'}", flush=True)
                failed = True
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
