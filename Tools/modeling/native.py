"""C 소스를 공유 라이브러리로 빌드한다. gcc 가 있으면 gcc, 없으면 윈도우의 MSVC 를 쓴다."""
import glob
import os
import shutil
import subprocess


def _vcvars():
    roots = [os.environ.get("ProgramFiles", r"C:\Program Files"), os.environ.get("ProgramFiles(x86)", "")]
    for root in roots:
        found = sorted(glob.glob(os.path.join(root, "Microsoft Visual Studio", "*", "*", "VC", "Auxiliary", "Build",
                                              "vcvars64.bat")))
        if found:
            return found[-1]
    return None


def shared_lib(src, out, exports):
    """src 가 out 보다 새로우면 다시 빌드하고 out 경로를 돌려준다."""
    if os.path.exists(out) and os.path.getmtime(out) >= os.path.getmtime(src):
        return out
    os.makedirs(os.path.dirname(out), exist_ok=True)
    if shutil.which("gcc"):
        subprocess.check_call(["gcc", "-O3", "-shared", "-fPIC", "-o", out, src, "-lm"])
        return out
    vc = _vcvars()
    if vc is None:
        raise RuntimeError("gcc 또는 Visual Studio C++ 컴파일러가 필요합니다")
    work = os.path.dirname(out)
    flags = " ".join(f"/EXPORT:{e}" for e in exports)
    cmd = f'"{vc}" >nul && cl /nologo /O2 /LD "{src}" /Fe"{out}" /Fo"{work}\\\\" /link {flags}'
    subprocess.check_call(cmd, shell=True, cwd=work, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return out
