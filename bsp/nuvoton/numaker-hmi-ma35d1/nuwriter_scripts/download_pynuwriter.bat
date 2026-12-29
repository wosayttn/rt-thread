@echo off
setlocal EnableExtensions
cd /d "%~dp0"

set "PYNUWRITER_DIR=%~dp0PyNuWriter"
set "PYNUWRITER_REPO=https://github.com/wosayttn/PyNuWriter.git"
set "PYNUWRITER_ZIP=https://github.com/wosayttn/PyNuWriter/archive/refs/heads/main.zip"

set "PYTHON_CMD="
where py >nul 2>nul
if not errorlevel 1 (
    py -3 -V >nul 2>nul
    if not errorlevel 1 set "PYTHON_CMD=py -3"
)
if not defined PYTHON_CMD (
    where python >nul 2>nul
    if not errorlevel 1 set "PYTHON_CMD=python"
)
if not defined PYTHON_CMD (
    echo [ERROR] Python 3 is not installed or not in PATH.
    echo         Please install 64-bit Python 3 from https://www.python.org/downloads/windows/
    goto :fail
)

if exist "%PYNUWRITER_DIR%\.git" (
    where git >nul 2>nul
    if not errorlevel 1 (
        echo [INFO] Updating existing PyNuWriter repository...
        git -C "%PYNUWRITER_DIR%" checkout -- nuwriter.py ch341_reset_uart.py >nul 2>nul
        git -C "%PYNUWRITER_DIR%" pull --ff-only
        if errorlevel 1 (
            echo [WARN] git pull failed; keeping existing local PyNuWriter copy.
        )
        goto :install_deps
    )
)

if exist "%PYNUWRITER_DIR%\nuwriter.py" goto :install_deps

where git >nul 2>nul
if not errorlevel 1 (
    echo [INFO] Cloning PyNuWriter from %PYNUWRITER_REPO% ...
    git clone --depth 1 "%PYNUWRITER_REPO%" "%PYNUWRITER_DIR%"
    if not errorlevel 1 goto :install_deps
    echo [WARN] git clone failed; falling back to HTTPS ZIP download...
)

echo [INFO] Downloading PyNuWriter archive from %PYNUWRITER_ZIP% ...
%PYTHON_CMD% -c "import io,pathlib,shutil,urllib.request,zipfile; raw=urllib.request.urlopen('%PYNUWRITER_ZIP%',timeout=60).read(); dst=pathlib.Path('PyNuWriter'); shutil.rmtree(dst,ignore_errors=True); tmp=pathlib.Path('_pynuwriter_tmp'); shutil.rmtree(tmp,ignore_errors=True); zipfile.ZipFile(io.BytesIO(raw)).extractall(tmp); shutil.move(str(next(tmp.iterdir())),str(dst)); shutil.rmtree(tmp,ignore_errors=True)"
if errorlevel 1 (
    echo [ERROR] Failed to download PyNuWriter.
    goto :fail
)

:install_deps
if not exist "%PYNUWRITER_DIR%\nuwriter.py" (
    echo [ERROR] "%PYNUWRITER_DIR%\nuwriter.py" not found.
    goto :fail
)

echo [INFO] Applying MA35 USB timing and CH341 port-filter compatibility guards...
%PYTHON_CMD% -c "import pathlib; Q=chr(34); p=pathlib.Path('PyNuWriter/nuwriter.py'); t=p.read_text('utf-8'); a='        self.info = dict(zip(MA35_INFO_FIELDS, MA35_INFO_STRUCT.unpack(self.transport.read(MA35_INFO_STRUCT.size))))\n        self.transport.read_word()\n        expected = Ma35Protocol.expected_pdid'; b='        self.info = dict(zip(MA35_INFO_FIELDS, MA35_INFO_STRUCT.unpack(self.transport.read(MA35_INFO_STRUCT.size))))\n        self.transport.read_word()\n        time.sleep(0.5)\n        expected = Ma35Protocol.expected_pdid'; t=t.replace(a,b,1) if a in t else t; c='    def send_chunks(self, data):\n        with TransferProgress('+Q+'Download'+Q+', len(data)) as progress:\n            for offset in range(0, len(data), TRANSFER_SIZE):\n                chunk = data[offset:offset + TRANSFER_SIZE]\n                self.write(chunk)\n                self.expect(len(chunk))'; d='    def send_chunks(self, data, allow_final_disconnect=False):\n        with TransferProgress('+Q+'Download'+Q+', len(data)) as progress:\n            for offset in range(0, len(data), TRANSFER_SIZE):\n                chunk = data[offset:offset + TRANSFER_SIZE]\n                is_last = (offset + len(chunk) == len(data))\n                try:\n                    self.write(chunk)\n                    self.expect(len(chunk))\n                except (OSError, NuWriterError):\n                    if is_last and allow_final_disconnect:\n                        progress.update(len(data))\n                        break\n                    raise'; t=t.replace(c,d,1) if c in t else t; e='        stage = '+Q+'data transfer'+Q+'\n        try:\n            self.transport.send_chunks(data)\n            stage = '+Q+'completion acknowledgement'+Q+'\n            self.transport.read_word()\n        except (OSError, NuWriterError) as error:\n            raise NuWriterError'; f='        stage = '+Q+'data transfer'+Q+'\n        is_ram_exec = (self.config.mode == '+Q+'SDRAM'+Q+' and option == Ma35Protocol.EXECUTE)\n        try:\n            self.transport.send_chunks(data, allow_final_disconnect=is_ram_exec)\n            stage = '+Q+'completion acknowledgement'+Q+'\n            status = self.transport.read_word()\n            if self.config.mode != '+Q+'SDRAM'+Q+' and status == 0xFFFF:\n                raise NuWriterError(f'+Q+'device reported write failure (status=0x{status:08x})'+Q+')\n        except (OSError, NuWriterError) as error:\n            if is_ram_exec and stage == '+Q+'completion acknowledgement'+Q+':\n                return\n            raise NuWriterError'; t=t.replace(e,f,1) if e in t else t; g='        if self.config.operation == '+Q+'program_verify'+Q+':\n            self.command(start, len(data), Ma35Protocol.READ)'; h='        if self.config.operation == '+Q+'program_verify'+Q+':\n            time.sleep(1)\n            self.command(start, len(data), Ma35Protocol.READ)'; t=t.replace(g,h,1) if g in t else t; j='                    for start, kind, payload in records:\n                        self.program(start, payload, kind)'; k='                    for index, (start, kind, payload) in enumerate(records):\n                        if index > 0:\n                            time.sleep(1)\n                        self.program(start, payload, kind)'; t=t.replace(j,k,1) if j in t else t; p.write_text(t,'utf-8'); q=pathlib.Path('PyNuWriter/ch341_reset_uart.py'); u=q.read_text('utf-8') if q.is_file() else ''; old=Q+'VID:PID=1A86'+Q+' in hwid'; new=Q+'VID:PID=1A86:5523'+Q+' in hwid or '+Q+'VID:PID=1A86:7523'+Q+' in hwid'; u=u.replace(old,new) if old in u else u; q.write_text(u,'utf-8') if u else None"
if errorlevel 1 (
    echo [ERROR] Failed to apply MA35 compatibility guards.
    goto :fail
)

echo [INFO] Installing PyNuWriter Python dependencies...
%PYTHON_CMD% -m pip install -r "%PYNUWRITER_DIR%\requirements.txt"
if errorlevel 1 (
    echo [ERROR] Failed to install Python dependencies from requirements.txt.
    goto :fail
)

%PYTHON_CMD% "%PYNUWRITER_DIR%\nuwriter.py" -v
if errorlevel 1 (
    echo [ERROR] PyNuWriter self-check failed.
    goto :fail
)

echo [OK] PyNuWriter is ready at "%PYNUWRITER_DIR%".
if /I not "%~1"=="--no-pause" pause
exit /b 0

:fail
if /I not "%~1"=="--no-pause" pause
exit /b 1
