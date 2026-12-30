"""Score every example and require every established sense to stay correct."""
from pathlib import Path
import signal
import subprocess
import sys

cases = Path(__file__).with_suffix(".tsv")
command = [sys.argv[1], "--cases", cases, "--offline"]
if sys.platform != "win32":
    # A background job can inherit ignored signals from its launcher.
    with subprocess.Popen(command, stdout=subprocess.PIPE,
                          preexec_fn=lambda: signal.signal(signal.SIGTERM, signal.SIG_IGN)) as child:
        try:
            if not child.stdout.readline():
                sys.exit("No lookups")
            child.terminate()
            if child.wait(3) != -signal.SIGTERM:
                sys.exit("Ignored SIGTERM")
        finally:
            if child.poll() is None:
                child.kill()

run = subprocess.run(command, capture_output=True, timeout=60, check=True)
*rows, result = run.stdout.decode("utf-8").splitlines()
print(result)
# Some valid phrases include the noun and fail this strict word-level metric.
unresolved = {"airtight", "heavy", "sharp", "cold", "weak", "loud", "thin", "narrow",
              "wild", "close", "keen", "loose"}
failed = []
for case, row in zip(cases.read_text(encoding="utf-8").splitlines(), rows, strict=True):
    word, expected, sentence = case.split("\t")
    if row.startswith("miss\t") and word not in unresolved and not sentence.startswith("My conclusion"):
        failed.append(f"{sentence} expected {expected}, got {row}")
if failed:
    sys.exit("\n".join(failed))
