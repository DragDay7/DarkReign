#!/usr/bin/env python3
"""Run a bounded diagnostic in an isolated handheld directory."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import shlex
import stat
import sys

import paramiko
from paramiko.hostkeys import HostKeyEntry


def run(client, command, timeout):
    _, stdout, stderr = client.exec_command(command, timeout=timeout)
    with ThreadPoolExecutor(max_workers=2) as pool:
        output = pool.submit(stdout.read)
        errors = pool.submit(stderr.read)
        return stdout.channel.recv_exit_status(), output.result(), errors.result()


def connect(client, host):
    known_hosts = Path.home() / ".ssh" / "known_hosts"
    client.load_host_keys(str(known_hosts))
    # Paramiko otherwise chooses the first row when OpenSSH's file has a
    # newer explicitly trusted key of the same type for a named host.
    for line in known_hosts.read_text(encoding="utf-8").splitlines():
        if host not in line.partition(" ")[0].split(","):
            continue
        entry = HostKeyEntry.from_line(line)
        if entry and entry.key:
            client.get_host_keys().add(host, entry.key.get_name(), entry.key)
    client.connect(host, username="root", password=os.environ["HANDHELD_ROOT_PASSWORD"],
                   allow_agent=False, look_for_keys=False, timeout=5, banner_timeout=5, auth_timeout=5)


def upload(sftp, source, target):
    metadata = source.lstat()
    if source.is_symlink() or getattr(metadata, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
        raise ValueError(f"Refusing linked diagnostic input: {source}")
    if stat.S_ISDIR(metadata.st_mode):
        sftp.mkdir(target, mode=0o700)
        for child in sorted(source.iterdir()):
            upload(sftp, child, f"{target}/{child.name}")
    elif stat.S_ISREG(metadata.st_mode):
        sftp.put(str(source), target)
    else:
        raise ValueError(f"Not a regular diagnostic input: {source}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("device", choices=("rg353v", "rg353vs", "rgcubexx"))
    parser.add_argument("binary", type=Path)
    parser.add_argument("--attach", action="append", default=[], type=Path)
    parser.add_argument("--timeout", type=int, default=30, choices=range(1, 241), metavar="SECONDS")
    parser.add_argument("--arg", action="append", default=[])
    parser.add_argument("--env", action="append", default=[])
    args = parser.parse_args()
    names = [path.name for path in args.attach]
    reserved = {"probe", ".", "..", "", "libsmacker.so.1"}
    if any(name in reserved for name in names) or len(set(names)) != len(names):
        parser.error("attachment names must be distinct and not reserved")
    for value in args.env:
        if not re.fullmatch(r"(?:SDL_[A-Z0-9_]+|XDG_RUNTIME_DIR|WAYLAND_DISPLAY)=[^\n]*", value):
            parser.error("--env requires an SDL or Wayland assignment")

    with paramiko.SSHClient() as client:
        connect(client, args.device)
        code, out, err = run(client, "umask 077; mktemp -d /tmp/darkreign-v2-probe.XXXXXXXX", 10)
        if code:
            raise RuntimeError(err.decode(errors="replace"))
        directory = out.decode().strip()
        if not re.fullmatch(r"/tmp/darkreign-v2-probe\.[A-Za-z0-9]+", directory):
            raise RuntimeError("Unexpected diagnostic directory")
        quoted = shlex.quote(directory)
        try:
            with client.open_sftp() as sftp:
                sftp.get_channel().settimeout(25)
                upload(sftp, args.binary, f"{directory}/probe")
                sftp.chmod(f"{directory}/probe", 0o700)
                for path in args.attach:
                    upload(sftp, path, f"{directory}/{path.name}")
            soname = "ln -s libsmacker.so libsmacker.so.1 && " if "libsmacker.so" in names else ""
            command = shlex.join(["env", "LD_LIBRARY_PATH=.", *args.env,
                                  "timeout", "-k", "3", str(args.timeout), "./probe", *args.arg])
            code, out, err = run(client, f"cd {quoted} && {soname}{command}", args.timeout + 8)
            sys.stdout.buffer.write(out)
            sys.stderr.buffer.write(err)
            return code
        finally:
            code, _, err = run(client, f"rm -rf -- {quoted}", 15)
            if code:
                raise RuntimeError(f"Could not clean {directory}: {err.decode(errors='replace')}")


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, RuntimeError, ValueError, KeyError, paramiko.SSHException) as error:
        sys.exit(f"{type(error).__name__}: {error}")
