import glob
import json
import os
import shutil
import subprocess

# toolchains options
ARCH       = 'aarch64'
CPU        = 'common'
CROSS_TOOL = 'gcc'

if os.getenv('RTT_CC'):
    CROSS_TOOL = os.getenv('RTT_CC')
if os.getenv('RTT_ROOT'):
    RTT_ROOT = os.getenv('RTT_ROOT')

_LEGACY_NUVOTON_AARCH64_GCC = (
    r'C:\Program Files (x86)\Nuvoton Tools\Toolchain\AArch64 bare-metal target'
    r'\gcc-arm-10.3-2021.07-mingw-w64-i686-aarch64-none-elf\bin'
)


def _has_cc(bin_dir, cc_bin):
    return bool(bin_dir) and (
        os.path.isfile(os.path.join(bin_dir, cc_bin + '.exe'))
        or os.path.isfile(os.path.join(bin_dir, cc_bin))
    )


def _find_env_sdk_aarch64_gcc(cc_bin):
    env_roots = []
    for var in ('ENV_ROOT', 'RTT_ENV_ROOT'):
        val = os.getenv(var)
        if val:
            env_roots.append(val)
    pkgs_root = os.getenv('PKGS_ROOT')
    if pkgs_root:
        env_roots.append(os.path.dirname(os.path.normpath(pkgs_root)))
    env_roots.append(os.path.expanduser('~/.env'))

    seen = set()
    for root in env_roots:
        norm_root = os.path.normpath(root)
        if norm_root in seen or not os.path.isdir(norm_root):
            continue
        seen.add(norm_root)

        scripts_dir = os.path.join(norm_root, 'tools', 'scripts')
        pkgs_dir = os.path.join(scripts_dir, 'packages')

        # 1. Prefer the active toolchain recorded by `env sdk` (sdk_list.json)
        sdk_list = os.path.join(scripts_dir, 'sdk_list.json')
        if os.path.isfile(sdk_list):
            try:
                with open(sdk_list, 'r', encoding='utf-8') as f:
                    items = json.load(f)
                for item in items:
                    if item.get('name') == 'aarch64-none-elf-gcc' and item.get('path'):
                        bin_dir = os.path.join(pkgs_dir, item['path'], 'bin')
                        if _has_cc(bin_dir, cc_bin):
                            return bin_dir
            except Exception:
                pass

        # 2. Fallback to any installed aarch64-none-elf-gcc-* package (newest first)
        for bin_dir in sorted(
            glob.glob(os.path.join(pkgs_dir, 'aarch64-none-elf-gcc-*', 'bin')),
            reverse=True,
        ):
            if _has_cc(bin_dir, cc_bin):
                return bin_dir

    return None


if CROSS_TOOL == 'gcc':
    PLATFORM = 'gcc'
    _cc_bin = (os.getenv('RTT_CC_PREFIX') or 'aarch64-none-elf-') + 'gcc'
    _env_exec = os.getenv('RTT_EXEC_PATH')
    _sdk_exec = _find_env_sdk_aarch64_gcc(_cc_bin)
    if _has_cc(_env_exec, _cc_bin):
        EXEC_PATH = _env_exec
    elif _sdk_exec:
        EXEC_PATH = _sdk_exec
    else:
        _cc_which = shutil.which(_cc_bin)
        if _cc_which:
            EXEC_PATH = os.path.dirname(_cc_which)
        elif _has_cc(_LEGACY_NUVOTON_AARCH64_GCC, _cc_bin):
            EXEC_PATH = _LEGACY_NUVOTON_AARCH64_GCC
        else:
            EXEC_PATH = _env_exec or '/usr/bin'

#BUILD = 'debug'
BUILD = ''
MAP_FILE = 'rtthread_ma35d1.map'
LINK_FILE = 'linking_scripts/link.ld'
TARGET_NAME = 'rtthread.bin'

#------- GCC settings ----------------------------------------------------------
if PLATFORM == 'gcc':
    PREFIX = os.getenv('RTT_CC_PREFIX') or 'aarch64-none-elf-'
    CC = PREFIX + 'gcc'
    AS = PREFIX + 'gcc'
    AR = PREFIX + 'ar'
    CXX = PREFIX + 'g++'
    CPP = PREFIX + 'cpp'
    LINK = PREFIX + 'gcc'
    TARGET_EXT = 'elf'
    SIZE = PREFIX + 'size'
    OBJDUMP = PREFIX + 'objdump'
    OBJCPY = PREFIX + 'objcopy'
    STRIP = PREFIX + 'strip'

    DEVICE = ' -march=armv8-a -mtune=cortex-a35'
    CPPFLAGS = ' -E -P -x assembler-with-cpp'
    CFLAGS = DEVICE + ' -Wall -Wno-cpp -fno-zero-initialized-in-bss'
    AFLAGS = ' -c' + DEVICE + ' -x assembler-with-cpp -D__ASSEMBLY__ -I.'
    LFLAGS = DEVICE + ' -nostartfiles -Wl,--gc-sections,-Map=' + MAP_FILE + ',-cref,-u,_start,-u,system_vectors -T ' + LINK_FILE

    _ld_bin = os.path.join(EXEC_PATH, PREFIX + 'ld')
    if os.path.isfile(_ld_bin + '.exe'):
        _ld_bin += '.exe'
    if os.path.isfile(_ld_bin):
        try:
            _ld_help = subprocess.check_output(
                [_ld_bin, '--help'], stderr=subprocess.STDOUT, text=True, timeout=5
            )
            if '--no-warn-rwx-segments' in _ld_help:
                LFLAGS += ' -Wl,--no-warn-rwx-segments'
        except Exception:
            pass

    CPATH = ''
    LPATH = ''

    if BUILD == 'debug':
        CFLAGS += ' -O0 -gdwarf-2 -g'
        AFLAGS += ' -gdwarf-2'
    else:
        CFLAGS += ' -O2'

    CXXFLAGS = CFLAGS

    POST_ACTION = OBJCPY + ' -O binary $TARGET ' + TARGET_NAME + '\n' + SIZE + ' $TARGET\n'


def dist_handle(BSP_ROOT, dist_dir):
    import sys
    sys.path.append(os.path.join(os.path.dirname(BSP_ROOT), 'tools'))
    from sdk_dist import dist_do_building
    dist_do_building(BSP_ROOT, dist_dir)
