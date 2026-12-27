"""Range les sons fabriqués par sons.py dans assets/sons : les fichiers OGG et la liste, avec la durée et la forme d'onde de chacun.

    python outils/ranger_sons.py <dossier de sons.json> <dossier des OGG> <dossier des WAV relus> assets/sons
"""
import json, pathlib, shutil, sys
import numpy as np
from scipy.io import wavfile

source, oggs, wavs, target = map(pathlib.Path, sys.argv[1:5])
data = json.loads((source / "sons.json").read_text(encoding="utf-8"))
target.mkdir(parents=True, exist_ok=True)

for sound in data["sons"]:
    rate, x = wavfile.read(wavs / f"{sound['id']}.wav")
    level = np.abs(x.astype(np.float64)).reshape(len(x), -1).max(axis=1)
    peaks = np.array([part.max() for part in np.array_split(level, 72)])
    peaks = np.sqrt(peaks / max(peaks.max(), 1e-9))         # la racine garde les fins de sons visibles
    sound["duree"] = round(len(x) / rate, 3)
    sound["forme"] = "".join("0123456789abcdefghijklmnopqrstuvwxyz"[int(round(p * 35))] for p in peaks)
    shutil.copyfile(oggs / f"{sound['id']}.ogg", target / f"{sound['id']}.ogg")

wanted = {s["id"] + ".ogg" for s in data["sons"]}
for old in target.glob("*.ogg"):
    if old.name not in wanted:
        old.unlink()

(target / "sons.json").write_text(json.dumps(data, ensure_ascii=False, indent=1) + "\n", encoding="utf-8", newline="\n")
print(len(wanted), "sons rangés,", round(sum(f.stat().st_size for f in target.glob("*.ogg")) / 1e6, 2), "Mo")
