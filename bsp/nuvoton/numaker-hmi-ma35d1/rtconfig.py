import os
import shutil

# toolchains options
ARCH       = 'aarch64'
CPU        = 'common'
CROSS_TOOL = 'gcc'

if os.getenv('RTT_CC'):
    CROSS_TOOL = os.getenv('RTT_CC')
if os.getenv('RTT_ROOT'):
    RTT_ROOT = os.getenv('RTT_ROOT')

_DEFAULT_NUVOTON_AARCH64_GCC = (
    r'C:\Program Files (x86)\Nuvoton Tools\Toolchain\AArch64 bare-metal target'
    r'\gcc-arm-10.3-2021.07-mingw-w64-i686-aarch64-none-elf\bin'
)

if CROSS_TOOL == 'gcc':
    PLATFORM = 'gcc'
    _cc_bin = (os.getenv('RTT_CC_PREFIX') or 'aarch64-none-elf-') + 'gcc'
    _env_exec = os.getenv('RTT_EXEC_PATH')
    if _env_exec and (
        os.path.isfile(os.path.join(_env_exec, _cc_bin + '.exe'))
        or os.path.isfile(os.path.join(_env_exec, _cc_bin))
    ):
        EXEC_PATH = _env_exec
    elif os.path.isdir(_DEFAULT_NUVOTON_AARCH64_GCC):
        EXEC_PATH = _DEFAULT_NUVOTON_AARCH64_GCC
    else:
        _cc_which = shutil.which(_cc_bin)
        EXEC_PATH = os.path.dirname(_cc_which) if _cc_which else (_env_exec or '/usr/bin')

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
