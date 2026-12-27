# Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure, voir LICENSE.
"""Mesure chaque son tel qu'il sera entendu (après conversion en OGG) et signale tout ce qui cloche.

    python outils/controle_sons.py <dossier relu par PosavoixOutils> <sons.json> [dossier pour les images]
"""
import json, os, struct, sys, zlib
import numpy as np
from scipy import signal
from scipy.io import wavfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sons import SR, loudness, vraie_crete

SECS = {'glitch-court', 'glitch-long', 'machine-a-ecrire', 'horloge', 'montee-caisse-claire', 'radio', 'robot'}     # faits de coups séparés


def mesure(s, x):
    """x : [2, n]. Renvoie les mesures et la liste des défauts."""
    d, m = [], x.mean(0)
    crete, volume = vraie_crete(x), loudness(x)
    n = x.shape[1]
    if crete > -1.0:
        d.append(f'crête {crete:.1f} dB')
    if (np.abs(x) >= 0.999).sum() > 0:
        d.append('écrêté')
    but = -26 if s['categorie'] == 'ambiances' else -16
    if volume > but + 0.7 or (volume < but - 0.7 and crete < -2.7):
        d.append(f'volume {volume:.1f} LUFS')
    if abs(x.mean(1)).max() > 0.004:
        d.append('décalage continu')
    if not np.isfinite(x).all():
        d.append('valeurs impossibles')
    haut = np.abs(x).max()
    if not s['boucle']:
        if np.abs(x[:, 0]).max() > 0.02 * haut:
            d.append(f'claque au début ({np.abs(x[:, 0]).max() / haut:.2f})')
        if np.abs(x[:, -1]).max() > 0.004 * haut or np.abs(x[:, -40:]).max() > 0.01 * haut:
            d.append('coupé net à la fin')
        debut = np.nonzero(np.abs(x).max(0) > (0.003 if s['categorie'] in ('montees', 'souffles') else 0.02) * haut)[0][0] / SR
        if debut > (0.35 if s['categorie'] in ('montees', 'souffles') else 0.03) and s['id'] not in ('orage', 'impact-inverse'):
            d.append(f'silence au début {debut:.2f} s')
    else:
        # Raccord de la boucle : l'écart entre la dernière et la première valeur doit ressembler aux écarts habituels.
        ecarts = np.abs(np.diff(x, axis=1))
        saut = np.abs(x[:, 0] - x[:, -1]).max()
        if saut > 6 * np.median(ecarts) + np.percentile(ecarts, 99.5):
            d.append(f'raccord de boucle ({saut:.4f})')
        e = np.sqrt((x ** 2).mean(0).reshape(1, -1)[:, :n // 2205 * 2205].reshape(-1, 2205).mean(1))
        if s['id'] in ('pluie', 'vinyle', 'feu') and 20 * np.log10(e[:6].mean() / e[-6:].mean()) ** 2 > 60:
            d.append('volume différent au raccord')
    # Saut isolé : une valeur qui ne ressemble pas à la suite prévue par ses voisines, dans un passage calme.
    if s['id'] not in SECS and s['categorie'] not in ('batterie', 'ambiances', 'objets', 'impacts'):
        r = np.abs(np.diff(m, 3))
        env = signal.lfilter(np.ones(441) / 441, 1, r)
        rapport = r[882:-882] / (np.maximum(env[441:441 + len(r) - 1764], env[1323:1323 + len(r) - 1764]) + 2e-5)
        if len(rapport) and rapport.max() > 45:
            d.append(f'claquement à {(np.argmax(rapport) + 882) / SR:.2f} s ({rapport.max():.0f})')
    e = np.sqrt(np.convolve((x ** 2).mean(0), np.ones(441) / 441, 'same'))
    trou = (e < 10 ** (-60 / 20) * haut)
    if s['id'] not in ('horloge', 'clic') and trou.mean() > 0.5:
        d.append('plus de la moitié du son est muette')
    cote = np.sqrt(((x[0] - x[1]) ** 2).mean()) / (np.sqrt(((x[0] + x[1]) ** 2).mean()) + 1e-9)
    if cote > 0.9:
        d.append(f'disparaît en mono ({cote:.2f})')
    f, p = signal.welch(m, SR, nperseg=min(8192, n))
    if p[f > 18500].sum() > 0.02 * p.sum():
        d.append('trop d\'aigus inaudibles')
    centre = (f * p).sum() / p.sum()
    return dict(duree=n / SR, crete=crete, volume=volume, centre=centre, cote=cote), d


def image(x, l=300, h=110):
    """Les fréquences en haut (graves en bas), l'onde dessous."""
    m = x.mean(0)
    n = 4096 if len(m) > 40000 else 1024
    pas = max(16, len(m) // (2 * l))
    f = np.geomspace(35, 18000, h)[::-1]
    S = np.abs(signal.stft(m, SR, nperseg=n, noverlap=n - min(n // 2, pas))[2])
    db = 20 * np.log10(S[(f / (SR / 2) * (S.shape[0] - 1)).round().astype(int)][:, np.linspace(0, S.shape[1] - 1, l).astype(int)] + 1e-7)
    v = np.clip((db - db.max() + 75) / 75, 0, 1)
    rgb = np.stack([np.clip(v * 2.2 - 0.6, 0, 1), np.clip(v * 1.8 - 0.75, 0, 1), np.clip(0.15 + v * 1.1 - np.clip(v - 0.6, 0, 1) * 2.4, 0, 1)], -1)
    onde = np.full((40, l, 3), 0.1)
    for i, c in enumerate(np.array_split(m, l)):
        if len(c):
            onde[int(20 - 19 * min(1, c.max())):int(20 - 19 * max(-1, c.min())) + 1, i] = (1, 0.65, 0.2)
    return (np.vstack([rgb, onde]) * 255).astype(np.uint8)


def png(chemin, a):
    bloc = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    lignes = np.hstack([np.zeros((a.shape[0], 1), np.uint8), a.reshape(a.shape[0], -1)]).tobytes()
    with open(chemin, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + bloc(b'IHDR', struct.pack('>IIBBBBB', a.shape[1], a.shape[0], 8, 2, 0, 0, 0)) + bloc(b'IDAT', zlib.compress(lignes)) + bloc(b'IEND', b''))


def main():
    dossier, liste = sys.argv[1], json.load(open(sys.argv[2], encoding='utf-8'))
    rates, vignettes, spectres = 0, [], {}
    for s in liste['sons']:
        sr, x = wavfile.read(os.path.join(dossier, s['id'] + '.wav'))
        x = x.T.astype(float)
        assert sr == SR and x.shape[0] == 2
        m, d = mesure(s, x)
        rates += bool(d)
        print(f"{'OK ' if not d else '!! '} {s['id']:26} {m['duree']:5.2f} s  {m['volume']:6.1f} LUFS  crête {m['crete']:5.1f}  centre {m['centre']:6.0f} Hz  {' ; '.join(d)}")
        if len(sys.argv) > 3:
            vignettes.append((s['nom'], image(x)))
    print(len(liste['sons']) - rates, 'sons sans défaut sur', len(liste['sons']))
    for p in range(0, len(vignettes), 20):
        os.makedirs(sys.argv[3], exist_ok=True)
        feuille = np.full((4 * 160, 5 * 310, 3), 60, np.uint8)
        for i, (_, v) in enumerate(vignettes[p:p + 20]):
            feuille[i // 5 * 160:i // 5 * 160 + 150, i % 5 * 310:i % 5 * 310 + 300] = v
        png(os.path.join(sys.argv[3], f'planche{p // 20 + 1}.png'), feuille)
    return rates


if __name__ == '__main__':
    sys.exit(1 if main() else 0)
