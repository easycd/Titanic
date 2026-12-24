"""TwinAstro.h 를 엔진 없이 빌드해 확인한다. 결과물은 임시 폴더에 둔다."""
import os, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "modeling"))
import native
with tempfile.TemporaryDirectory() as d:
    exe = os.path.join(d, "astro.exe")
    subprocess.check_call(f'"{native._vcvars()}" >nul && cl /nologo /utf-8 /std:c++17 /EHsc /W4 "{os.path.join(HERE, "astro_test.cpp")}" /Fe"{exe}" /Fo"{d}\\\\"', shell=True, cwd=d, stdout=subprocess.DEVNULL)
    sys.exit(subprocess.run([exe]).returncode)
