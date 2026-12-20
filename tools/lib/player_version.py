# SPDX-License-Identifier: GPL-2.0-or-later
"""Read and check the version an installed player reports. Used by check-installed-player.py."""
import os
import re
import subprocess


def reported_version(output):
    # The CLI uses "vlccraft version"; accept the product-name banner and the
    # pre-rebrand "VLC" banners too.
    # Match the application token, never a version in the parenthesized changeset.
    banner = re.search(r'^(?:vlccraft|VLC) (?:version|media player) (\S+)(?=\s|$)', output, re.MULTILINE | re.IGNORECASE)
    if not banner:
        raise ValueError('Could not read the application version from vlccraft --version output')
    return banner[1]


def probe_environment(env=None):
    # VLC translates the CLI banner. Force its language only for this probe.
    probe_env = dict(os.environ if env is None else env, LC_ALL='C', LANGUAGE='C')
    if os.name == 'nt':
        # VLC's CLI checks PWD before opening a console, redirecting stdout to
        # vlc-help.txt, and waiting for RETURN. Keep this subprocess capturable.
        probe_env.setdefault('PWD', os.getcwd())
    return probe_env


def verify_binary_version(executable, expected=None, env=None):
    result = subprocess.run([str(executable), '--version'], env=probe_environment(env),
                            timeout=30, check=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT, text=True)
    actual = reported_version(result.stdout)
    if expected is not None and actual != expected:
        raise ValueError(f'Installed application version does not match the expected version '
                         f'(expected {expected}; got {actual})')
    return result.stdout
