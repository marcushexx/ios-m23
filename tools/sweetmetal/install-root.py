#!/usr/bin/env python3
"""Install (or remove) the Metal plug-in and its self-test on a mounted iOS root.

    sudo python3 -I tools/sweetmetal/install-root.py ROOT OUT        # OUT: the sweetmetal artifact
    sudo python3 -I tools/sweetmetal/install-root.py ROOT --remove

Checks OUT/SHA256SUMS, copies exactly the files listed below, and adds a launchd job that runs
metaltest once, 20 s after load, as root. Its output goes to /dev/null, which the kernel copies to
the log for processes in sweetnull= (metaltest is there by default, patch 0112). Nothing uses the
plug-in without the boot-args sweetmetal=1 sweetmetal_procs=.
"""
import hashlib, os, plistlib, shutil, sys

BUNDLE = 'System/Library/Extensions/RedwoodMetal.bundle'
FILES = {
    BUNDLE + '/RedwoodMetal': 0o755,
    BUNDLE + '/Info.plist': 0o644,
    BUNDLE + '/_CodeSignature/CodeResources': 0o644,
    'redwood/lib/libredwoodair.dylib': 0o755,
    'redwood/bin/metaltest': 0o755,
    'redwood/share/metaltest/default.metallib': 0o644,
}
# RedwoodMetal's shader library; the Arcturus build (arcturus/) has it inside the plug-in
DYLIB = 'redwood/lib/libredwoodair.dylib'
KEY = '/System/Library/LaunchDaemons/com.sweet.metaltest.plist'
JOB = {
    'Label': 'com.sweet.metaltest',
    'ProgramArguments': ['/redwood/bin/metaltest', '--delay'],
    'RunAtLoad': True,
    'KeepAlive': False,
    'UserName': 'root',
}


def launchd(root, add):
    path = os.path.join(root, 'System/Library/xpc/launchd.plist')
    st = os.stat(path)
    with open(path, 'rb') as f:
        plist = plistlib.load(f)
    if add:
        plist['LaunchDaemons'][KEY] = JOB
    else:
        plist['LaunchDaemons'].pop(KEY, None)
    with open(path, 'wb') as f:
        plistlib.dump(plist, f, fmt=plistlib.FMT_BINARY)
    os.chown(path, st.st_uid, st.st_gid)
    os.chmod(path, st.st_mode & 0o7777)
    print('launchd.plist: metaltest', 'added' if add else 'removed')


def main():
    if len(sys.argv) != 3 or not os.path.isdir(os.path.join(sys.argv[1], 'System/Library/xpc')):
        sys.exit(__doc__)
    root, out = sys.argv[1:]
    if out == '--remove':
        for d in (BUNDLE, 'redwood'):
            shutil.rmtree(os.path.join(root, d), ignore_errors=True)
        launchd(root, False)
        return
    with open(os.path.join(out, 'SHA256SUMS')) as f:
        sums = {n.strip().lstrip('*').removeprefix('./'): h for h, n in (l.split(None, 1) for l in f if l.strip())}
    if set(sums) | {DYLIB} != set(FILES):
        sys.exit(f'unexpected file list: {sorted(set(sums) ^ set(FILES))}')
    for n, h in sums.items():
        with open(os.path.join(out, n), 'rb') as f:
            if hashlib.sha256(f.read()).hexdigest() != h:
                sys.exit(f'checksum: {n}')
    if DYLIB not in sums and os.path.exists(os.path.join(root, DYLIB)):
        os.remove(os.path.join(root, DYLIB))
        print('removed', '/' + DYLIB)
    for n, mode in FILES.items():
        if n not in sums:
            continue
        d = root
        for part in os.path.dirname(n).split('/'):
            d = os.path.join(d, part)
            if not os.path.isdir(d):
                os.mkdir(d)
                os.chown(d, 0, 0)
                os.chmod(d, 0o755)
        dest = os.path.join(root, n)
        shutil.copyfile(os.path.join(out, n), dest)
        os.chown(dest, 0, 0)
        os.chmod(dest, mode)
        print('installed', '/' + n, os.path.getsize(dest))
    launchd(root, True)


if __name__ == '__main__':
    main()
