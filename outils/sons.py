# Posavoix - Copyright (C) 2026 - licence AGPL v3 ou ultérieure pour ce programme ; les sons qu'il fabrique sont en CC0.
"""Fabrique les sons de Posavoix, uniquement par calcul : aucun enregistrement, donc aucun droit à demander.

    python outils/sons.py <dossier> [début du nom...]

Il faut numpy et scipy. Le résultat est toujours le même au bit près (hasard fixé par le nom du son).
Les WAV sont ensuite convertis en OGG par « PosavoixOutils sons ».
"""
import json, os, sys, zlib
import numpy as np
from scipy import signal
from scipy.io import wavfile

SR = 44100
SONS = []           # (identifiant, nom, catégorie, mots pour la recherche, fonction)
TAU = 2 * np.pi

CATEGORIES = [('montees', 'Montées'), ('descentes', 'Descentes'), ('impacts', 'Impacts'), ('souffles', 'Souffles'), ('batterie', 'Batterie'),
              ('electro', 'Électronique'), ('objets', 'Objets et rue'), ('ambiances', 'Ambiances')]


def son(ident, nom, categorie, mots, **options):
    def ajoute(f):
        SONS.append(dict(id=ident, nom=nom, categorie=categorie, mots=mots, fait=f, **options))
        return f
    return ajoute


# ----------------------------------------------------------------------------- outils
def temps(s):
    return np.arange(int(round(s * SR))) / SR


def ligne(s, *points):
    """Courbe qui passe par des points (instant entre 0 et 1, valeur)."""
    t = np.linspace(0, 1, int(round(s * SR)))
    return np.interp(t, [p[0] for p in points], [p[1] for p in points])


def expo(s, a, b, forme=1.0):
    """Glisse de a à b de façon régulière à l'oreille."""
    return a * (b / a) ** (np.linspace(0, 1, int(round(s * SR))) ** forme)


def chute(s, duree):
    """Baisse naturelle : -60 dB au bout de « duree » secondes."""
    return 10 ** (-3 * temps(s) / duree)


def attaque(x, s):
    n = min(x.shape[-1], max(2, int(round(s * SR))))
    x = x.copy()
    x[..., :n] *= np.sin(np.linspace(0, np.pi / 2, n)) ** 2
    return x


def arret(x, s):
    """Arrête le son en douceur sur les « s » dernières secondes : jamais de claquement."""
    return attaque(x[..., ::-1], s)[..., ::-1]


def sinus(f, s=None, phase=0.0):
    f = np.full(int(round(s * SR)), float(f)) if np.isscalar(f) else f
    return np.sin(TAU * np.cumsum(f) / SR + phase)


def scie(f, s=None, phase=0.0, brillance=1.0):
    """Dent de scie sans repliement : on additionne seulement les harmoniques audibles."""
    f = np.full(int(round(s * SR)), float(f)) if np.isscalar(f) else f
    p = TAU * np.cumsum(f) / SR + phase
    x = np.zeros(len(f))
    for k in range(1, int(16000 / max(20, f.min())) + 1):
        w = np.clip((17000 - k * f) / 2000, 0, 1)
        if not w.any():
            break
        x += w * np.sin(k * p) / k ** (1 / brillance)
        if k > 220:
            break
    return x * 0.6


def carre(f, s=None, phase=0.0):
    f = np.full(int(round(s * SR)), float(f)) if np.isscalar(f) else f
    p = TAU * np.cumsum(f) / SR + phase
    x = np.zeros(len(f))
    for k in range(1, int(16000 / max(20, f.min())) + 1, 2):
        x += np.clip((17000 - k * f) / 2000, 0, 1) * np.sin(k * p) / k
        if k > 220:
            break
    return x


def bruit(r, s, voies=1):
    x = r.standard_normal((voies, int(round(s * SR)))) * 0.3
    if voies == 1:
        return x[0]
    centre = r.standard_normal(x.shape[1]) * 0.3        # une partie commune aux deux côtés : le son reste plein en mono
    return x * 0.68 + centre * 0.73


def filtre(x, genre, f, ordre=2):
    f = np.minimum(np.asarray(f, float), SR * 0.47)
    return signal.sosfilt(signal.butter(ordre, f, genre, fs=SR, output='sos'), x, axis=-1)


def passe(x, a, b, ordre=2):
    return filtre(filtre(x, 'highpass', a, ordre), 'lowpass', b, ordre)


def resonance(x, f, q):
    b, a = signal.iirpeak(f, q, fs=SR)
    return signal.lfilter(b, a, x, axis=-1)


def filtre_mobile(x, forme, taille=2048):
    """Filtre qui bouge : forme(f, t) donne le volume de chaque fréquence f à l'instant t (0 à 1)."""
    pas = taille // 4
    x = np.atleast_2d(x)
    n = x.shape[-1]
    y = np.pad(x, ((0, 0), (taille, taille)))
    w = np.hanning(taille + 1)[:-1]
    f = np.fft.rfftfreq(taille, 1 / SR)
    out = np.zeros_like(y)
    for i in range(0, y.shape[-1] - taille, pas):
        t = np.clip((i - taille / 2) / max(1, n), 0, 1)
        out[:, i:i + taille] += np.fft.irfft(np.fft.rfft(y[:, i:i + taille] * w) * forme(f, t), taille) * w / 1.5
    out = out[:, taille:taille + n]
    return out if len(out) > 1 else out[0]


def bande(centre, largeur):
    """Pour filtre_mobile : une bande autour de centre(t), large de « largeur » octaves."""
    return lambda f, t: np.exp(-0.5 * (np.log2(np.maximum(f, 1) / centre(t)) / (largeur(t) if callable(largeur) else largeur)) ** 2)


def coupe_haut(limite, pente=2.5):
    return lambda f, t: 1 / np.sqrt(1 + (np.maximum(f, 1) / limite(t)) ** (2 * pente))


def deux(x):
    return np.vstack([x, x]) if np.ndim(x) == 1 else x


def place(x, position):
    """Place un son mono entre la gauche (-1) et la droite (1), à puissance constante."""
    a = (np.asarray(position) + 1) * np.pi / 4
    return np.vstack([x * np.cos(a), x * np.sin(a)]) * np.sqrt(2)


def salle(r, x, duree, melange, clair=6000, avance=0.012, grave=150):
    """Réverbération : la réponse d'une salle fabriquée avec du bruit qui s'éteint, plus vite dans les aigus."""
    x = deux(x)
    n = int(duree * 1.15 * SR)
    t = np.arange(n) / SR
    rep = np.zeros((2, n))
    for a, b, v in ((grave, 700, 1.0), (700, 2500, 0.85), (2500, clair, 0.6)):
        if b > a:
            rep += passe(r.standard_normal((2, n)), a, b, 1) * 10 ** (-3 * t / (duree * v))
    rep = attaque(rep, 0.006)
    rep /= np.sqrt((rep ** 2).sum(-1, keepdims=True))
    d = int(avance * SR)
    y = np.pad(x, ((0, 0), (0, n + d)))
    mouille = np.vstack([signal.fftconvolve(x[c], rep[c]) for c in (0, 1)])
    y[:, d:d + mouille.shape[1]] += mouille * melange
    return y


def pousse(x, force):
    """Saturation douce, calculée à une fréquence 4 fois plus haute pour rester propre."""
    y = np.tanh(signal.resample_poly(x, 4, 1, axis=-1) * force) / np.tanh(force)
    return signal.resample_poly(y, 1, 4, axis=-1)[..., :x.shape[-1]]


def corde(r, f, s, duree, doux=0.5):
    """Corde pincée : un bruit très court qui tourne en rond et s'adoucit."""
    n = int(SR / f)
    g = 10 ** (-3 * n / SR / duree)
    a = np.zeros(n + 2)
    a[0], a[n], a[n + 1] = 1, -g * (1 - doux), -g * doux
    x = np.zeros(int(round(s * SR)))
    x[:n] = r.uniform(-1, 1, n)
    return signal.lfilter([1], a, x)


def ajoute(*sons):
    """Additionne des sons (son, instant de départ en secondes, volume)."""
    fin = max(int(d * SR) + np.shape(x)[-1] for x, d, _ in sons)
    y = np.zeros((2, fin))
    for x, d, v in sons:
        i = int(d * SR)
        y[:, i:i + np.shape(x)[-1]] += deux(x) * v
    return y


def cloche(f, s, partiels, duree):
    y = np.zeros(int(round(s * SR)))
    for rapport, volume, tient in partiels:
        if f * rapport < 17000:
            y += volume * sinus(f * rapport, s, rapport) * chute(s, duree * tient)
    return y


# ----------------------------------------------------------------------------- montées
def _montee(r, s, fin=9000, tenue=True):
    b = filtre_mobile(bruit(r, s, 2), bande(lambda t: 300 * (fin / 300) ** t, lambda t: 0.5 + 0.7 * t))
    v = np.linspace(0, 1, b.shape[-1]) ** 2.2
    return arret(b * v * 2, 0.025)


@son('montee-souffle-courte', 'Montée souffle courte', 'montees', 'riser bruit blanc transition build up 2 secondes')
def _(r):
    return salle(r, _montee(r, 2.0), 0.9, 0.25)


@son('montee-souffle', 'Montée souffle', 'montees', 'riser bruit blanc transition build up 4 secondes')
def _(r):
    return salle(r, _montee(r, 4.0, 11000), 1.2, 0.25)


@son('montee-synthe', 'Montée synthé', 'montees', 'riser uplifter tension transition build up')
def _(r):
    s, x = 4.0, 0
    f = expo(s, 110, 880, 1.4)
    for d, p in ((-0.12, -0.7), (-0.05, 0.4), (0.0, 0.0), (0.06, -0.4), (0.13, 0.7)):
        x = x + place(scie(f * 2 ** (d / 12), phase=r.uniform(0, 6)), p)
    x = filtre_mobile(x, coupe_haut(lambda t: 400 * 30 ** t))
    tremble = 1 - 0.45 * (0.5 + 0.5 * np.sin(TAU * np.cumsum(expo(s, 3, 16)) / SR)) * np.linspace(0.3, 1, x.shape[-1])
    return salle(r, arret((x * 0.35 * tremble + _montee(r, s) * 0.5) * np.linspace(0.02, 1, x.shape[-1]) ** 1.6, 0.03), 1.4, 0.3)


@son('montee-longue', 'Montée longue', 'montees', 'riser tension épique cinéma 8 secondes build up')
def _(r):
    s, x = 8.0, 0
    for note, p in ((45, 0), (52, -0.5), (57, 0.5), (60, -0.8), (64, 0.8)):
        f = 440 * 2 ** ((note - 69 + ligne(s, (0, 0), (0.55, 1.5), (1, 12))) / 12)
        x = x + place(scie(f * 2 ** (r.uniform(-0.08, 0.08) / 12), phase=r.uniform(0, 6)), p)
    x = filtre_mobile(x, coupe_haut(lambda t: 250 * 45 ** t))
    return salle(r, arret((x * 0.3 + _montee(r, s, 12000) * 0.55) * np.linspace(0.01, 1, x.shape[-1]) ** 1.8, 0.03), 2.0, 0.35)


@son('montee-caisse-claire', 'Roulement qui monte', 'montees', 'snare roll caisse claire riser build up drop')
def _(r):
    s, sons, t, coup = 4.0, [], 0.0, 0
    while t < s - 0.02:
        a = t / s
        c = _claire(r, 0.18, 190 * (1 + 0.5 * a))
        sons.append((filtre(c, 'lowpass', 2500 + 9000 * a), t, 0.15 + 0.85 * a ** 1.3))
        t += 0.25 if a < 0.5 else 0.125 if a < 0.75 else 0.0625
    return salle(r, ajoute(*sons), 0.8, 0.18)


@son('cymbale-inversee', "Cymbale à l'envers", 'montees', 'reverse cymbal crash transition aspiration')
def _(r):
    x = _crash(r, 2.6)[:, ::-1]
    return x * np.linspace(0, 1, x.shape[-1]) ** 1.2


@son('montee-inversee', 'Aspiration', 'montees', 'reverse inversé suck transition voix refrain')
def _(r):
    accord = sum(corde(r, 440 * 2 ** ((n - 69) / 12), 0.5, 2.0) for n in (57, 60, 64, 69)) * 0.25
    x = salle(r, attaque(accord, 0.003), 2.4, 1.3, 5000)[:, ::-1]
    return x[:, -int(2.5 * SR):] * ligne(2.5, (0, 0), (0.85, 0.8), (0.985, 1), (1, 0.4))


# ----------------------------------------------------------------------------- descentes
@son('descente-souffle', 'Descente souffle', 'descentes', 'downlifter bruit blanc transition après refrain')
def _(r):
    s = 4.0
    b = filtre_mobile(bruit(r, s, 2), bande(lambda t: 10000 * 0.025 ** t, lambda t: 1.1 - 0.4 * t))
    return salle(r, b * ligne(s, (0, 0), (0.01, 1), (0.4, 0.55), (1, 0)) * 2, 1.6, 0.35)


@son('descente-synthe', 'Descente synthé', 'descentes', 'downlifter chute transition electro')
def _(r):
    s, x = 3.0, 0
    f = expo(s, 1200, 70, 0.8)
    for d, p in ((-0.1, -0.6), (0, 0), (0.11, 0.6)):
        x = x + place(scie(f * 2 ** (d / 12), phase=r.uniform(0, 6)), p)
    x = filtre_mobile(x, coupe_haut(lambda t: 9000 * 0.05 ** t))
    return salle(r, attaque(x * 0.5 * ligne(s, (0, 1), (0.6, 0.7), (1, 0)), 0.01), 1.6, 0.35)


@son('chute-de-basse', 'Chute de basse', 'descentes', 'sub drop bass drop 808 grave trap transition')
def _(r):
    s = 3.2
    f = expo(s, 95, 28, 0.7)
    x = sinus(f) + 0.3 * sinus(f * 2) + 0.16 * sinus(f * 3) + 0.08 * sinus(f * 4)       # les harmoniques le font entendre sur un téléphone
    return attaque(pousse(x * 0.8, 2.0) * ligne(s, (0, 1), (0.5, 0.85), (1, 0)), 0.012)


@son('arret-de-bande', 'Arrêt de bande', 'descentes', 'tape stop ralentissement vinyle platine coupure')
def _(r):
    s, n = 2.0, int(2.0 * SR)
    source = np.zeros(n)
    for i, k in enumerate((0, 7, 12, 7, 3, 7, 12, 15)):
        d = int(i * 0.125 * SR)
        x = scie(220 * 2 ** (k / 12), 0.25) * chute(0.25, 0.5)
        source[d:d + len(x)] += attaque(x, 0.004)
    for note in (45, 57, 60, 64):
        source += scie(440 * 2 ** ((note - 69) / 12), s, r.uniform(0, 6)) * 0.35
    source = filtre(source, 'lowpass', 5000)
    vitesse = np.clip(ligne(1.5, (0, 1), (0.12, 1), (1, 0)), 0, 1) ** 1.3
    lu = np.interp(np.cumsum(vitesse), np.arange(n), source) * ligne(1.5, (0, 1), (0.85, 0.8), (1, 0))
    return attaque(deux(lu), 0.01)


@son('chute-aigue', 'Chute aiguë', 'descentes', 'laser zap dessin animé tombe')
def _(r):
    s = 1.3
    f = expo(s, 2600, 180, 0.9) * (1 + 0.012 * np.sin(TAU * 7 * temps(s)))
    return salle(r, attaque((sinus(f) + 0.25 * sinus(2 * f)) * ligne(s, (0, 0.9), (0.7, 0.7), (1, 0)), 0.008), 0.9, 0.2)


@son('extinction', 'Machine qui s\'éteint', 'descentes', 'power down courant coupure robot panne')
def _(r):
    s = 2.2
    f = expo(s, 420, 30, 1.5)
    x = scie(f, brillance=0.9) * 0.6 + carre(f * 0.5) * 0.4
    x = filtre_mobile(x, coupe_haut(lambda t: 5000 * 0.03 ** t))
    return salle(r, attaque(x * ligne(s, (0, 1), (0.8, 0.6), (1, 0)), 0.01), 0.8, 0.15)


# ----------------------------------------------------------------------------- impacts
def _boum(r, s, f1, f2, duree, clic=0.3):
    f = f2 + (f1 - f2) * np.exp(-temps(s) * 22)
    x = sinus(f) * chute(s, duree)
    c = passe(bruit(r, 0.03), 800, 6000) * chute(0.03, 0.02)
    x[:len(c)] += c * clic * 3
    return attaque(x, 0.0015)


@son('impact-cinema', 'Impact cinéma', 'impacts', 'hit trailer bande annonce épique boom gros')
def _(r):
    s = 3.0
    grave = _boum(r, s, 130, 38, 2.4, 0.6)
    corps = passe(bruit(r, 1.2, 2), 60, 900) * chute(1.2, 0.8) * 2.2
    eclat = passe(bruit(r, 0.5, 2), 1500, 9000) * chute(0.5, 0.25) * 0.6
    x = pousse(ajoute((grave, 0, 0.9), (corps, 0, 0.7), (eclat, 0, 0.6)) * 0.7, 1.8)
    return salle(r, x, 3.2, 0.55, 5000, 0.02, 80)


@son('impact-court', 'Impact court', 'impacts', 'hit punch coup sec transition')
def _(r):
    x = ajoute((_boum(r, 0.6, 170, 55, 0.5, 0.8), 0, 1), (passe(bruit(r, 0.25, 2), 200, 5000) * chute(0.25, 0.16), 0, 1.2))
    return salle(r, pousse(x * 0.7, 1.6), 0.7, 0.2)


@son('boum-grave', 'Boum grave', 'impacts', 'sub boom 808 profond basse')
def _(r):
    return pousse(_boum(r, 2.6, 110, 41, 2.6, 0.15) * 0.95 + 0.08, 2.6)


@son('impact-metal', 'Impact métal', 'impacts', 'hit métallique ferraille industriel choc')
def _(r):
    s = 2.6
    part = [(k, 0.7 / (1 + i * 0.35), 1 / (1 + i * 0.22)) for i, k in enumerate((1, 1.483, 1.93, 2.47, 2.95, 3.42, 4.16, 5.31, 6.27, 7.93, 9.1))]
    x = ajoute((cloche(211, s, part, 1.7), 0, 0.45), (cloche(223.7, s, part, 1.4), 0, 0.3), (_boum(r, 0.5, 160, 60, 0.4, 1.0), 0, 0.8),
               (passe(bruit(r, 0.12), 2000, 12000) * chute(0.12, 0.05), 0, 1.0))
    return salle(r, x * 0.6, 2.2, 0.4)


@son('explosion', 'Explosion', 'impacts', 'bombe boom guerre film destruction')
def _(r):
    s = 3.6
    b = filtre_mobile(bruit(r, s, 2), coupe_haut(lambda t: 60 + 7000 * np.exp(-t * 7), 1.6))
    gronde = 1 + 0.5 * filtre(r.standard_normal(int(round(s * SR))), 'lowpass', 9) * 12
    x = b * chute(s, 3.0) * np.clip(gronde, 0.3, 2.2) * 2.6
    x = ajoute((x, 0, 1), (_boum(r, 1.8, 120, 32, 1.6, 1.0), 0, 0.9))
    debris = np.zeros((2, int(round(s * SR))))
    for _ in range(70):
        i = int(r.beta(1.4, 3) * (s - 0.2) * SR) + int(0.12 * SR)
        g = passe(bruit(r, 0.05), r.uniform(700, 2500), r.uniform(3000, 8000)) * chute(0.05, 0.03)
        g = place(attaque(g, 0.001), r.uniform(-1, 1)) * r.uniform(0.05, 0.4)
        debris[:, i:i + g.shape[1]] += g[:, :debris.shape[1] - i]
    return salle(r, pousse(ajoute((x, 0, 0.6), (debris, 0, 0.35)), 1.7), 2.6, 0.35, 3500, 0.03, 70)


@son('coup-sourd', 'Coup sourd', 'impacts', 'thud chute corps porte étouffé')
def _(r):
    x = ajoute((_boum(r, 0.45, 105, 58, 0.35, 0.1), 0, 1), (filtre(bruit(r, 0.2), 'lowpass', 420, 2) * chute(0.2, 0.12), 0, 2.2))
    return salle(r, x, 0.45, 0.18, 1800)


@son('impact-inverse', 'Aspiration et impact', 'impacts', 'reverse hit suck boom transition drop')
def _(r):
    avant = _montee(r, 1.4, 5000) * 0.5
    coup = salle(r, pousse(ajoute((_boum(r, 2.0, 150, 42, 1.8, 0.7), 0, 0.9), (passe(bruit(r, 0.8, 2), 80, 4000) * chute(0.8, 0.45), 0, 1.4)) * 0.7, 1.7), 2.2, 0.4)
    return ajoute((avant * ligne(1.4, (0, 1), (0.98, 1), (1, 0)), 0, 0.8), (coup, 1.42, 1))


# ----------------------------------------------------------------------------- souffles
def _souffle(r, s, bas, haut, sommet=0.45, largeur=0.7):
    centre = lambda t: bas * (haut / bas) ** np.sin(np.pi * np.clip(t / (2 * sommet) if t < sommet else 0.5 + (t - sommet) / (2 * (1 - sommet)), 0, 1))
    b = filtre_mobile(bruit(r, s, 2), bande(centre, largeur), 1024)
    t = np.linspace(0, 1, b.shape[-1])
    v = np.where(t < sommet, (t / sommet) ** 2.4, np.clip((1 - t) / (1 - sommet), 0, 1) ** 1.9)
    return b * v * 3


@son('souffle-rapide', 'Souffle rapide', 'souffles', 'whoosh swish passage transition vidéo')
def _(r):
    return _souffle(r, 0.45, 500, 4200)


@son('souffle-leger', 'Souffle léger', 'souffles', 'whoosh doux air texte titre')
def _(r):
    return _souffle(r, 0.7, 1200, 7500, 0.5, 0.6)


@son('souffle-grave', 'Souffle grave', 'souffles', 'whoosh lourd profond passage')
def _(r):
    s = 1.3
    return salle(r, _souffle(r, s, 90, 750, 0.5, 0.8) + deux(sinus(expo(s, 50, 85)) * np.sin(np.linspace(0, np.pi, int(round(s * SR)))) ** 2 * 0.35), 1.0, 0.2)


@son('souffle-long', 'Souffle long', 'souffles', 'whoosh cinéma transition lent')
def _(r):
    return salle(r, _souffle(r, 2.4, 220, 3000, 0.6, 0.9), 1.6, 0.3)


@son('passage-gauche-droite', 'Passage gauche à droite', 'souffles', 'whoosh stéréo pan traverse voiture flyby')
def _(r):
    s = 1.5
    x = _souffle(r, s, 260, 2600, 0.5, 0.8)[0]
    moteur = scie(expo(s, 150, 96, 1.0), phase=1) * np.sin(np.linspace(0, np.pi, int(round(s * SR)))) ** 3
    x = x + filtre(moteur, 'lowpass', 1200) * 0.35
    return salle(r, place(x, np.tanh(np.linspace(-3, 3, len(x)))), 0.8, 0.15)


@son('fouet', 'Fouet', 'souffles', 'whip swish claquement rapide')
def _(r):
    air = _souffle(r, 0.28, 700, 5200, 0.85, 0.5)
    clac = passe(bruit(r, 0.06, 2), 1500, 13000) * chute(0.06, 0.018) * 4
    return salle(r, ajoute((air, 0, 0.8), (attaque(clac, 0.0004), 0.235, 1)), 0.5, 0.12)


# ----------------------------------------------------------------------------- batterie
def _claire(r, s, f=185):
    ton = (sinus(f + 90 * np.exp(-temps(s) * 60)) + 0.6 * sinus(f * 1.78 + 60 * np.exp(-temps(s) * 60))) * chute(s, 0.16)
    timbre = passe(bruit(r, s), 1400, 11500) * (chute(s, 0.19) + 0.35 * chute(s, 0.05))
    return attaque(ton * 0.55 + timbre * 2.0, 0.0006)


def _metal(s, base=(205.3, 304.4, 369.6, 522.7, 540.0, 800.0)):
    return sum(carre(f * 1.72, s, i) for i, f in enumerate(base)) / 6


def _crash(r, s):
    m = np.vstack([_metal(s, (217, 311, 395, 533, 561, 823)), _metal(s, (223, 302, 401, 519, 577, 811))])
    b = bruit(r, s, 2)
    x = passe(m, 4200, 12500) * 0.9 + passe(b, 2600, 9500, 1) * 1.7
    x = x * (0.75 * chute(s, s * 0.95) + 0.6 * chute(s, 0.25)) + passe(b, 500, 2500) * chute(s, 0.4) * 0.35
    return attaque(x, 0.001)


@son('grosse-caisse-808', 'Grosse caisse 808', 'batterie', 'kick trap basse drum rap')
def _(r):
    s = 1.1
    f = 47 + 125 * np.exp(-temps(s) * 38)
    x = sinus(f) * chute(s, 1.15)
    x[:180] += (passe(bruit(r, 0.02), 1000, 7000) * chute(0.02, 0.008))[:180] * 0.8
    return attaque(pousse(x * 0.9, 1.7), 0.0012)


@son('grosse-caisse-seche', 'Grosse caisse sèche', 'batterie', 'kick boom bap punch drum hip hop')
def _(r):
    s = 0.35
    f = 58 + 160 * np.exp(-temps(s) * 55)
    x = sinus(f) * chute(s, 0.3) + filtre(bruit(r, s), 'lowpass', 3500) * chute(s, 0.03) * 1.2
    return attaque(pousse(x * 0.9, 1.9), 0.0008)


@son('caisse-claire', 'Caisse claire', 'batterie', 'snare drum hip hop boom bap')
def _(r):
    return salle(r, pousse(_claire(r, 0.35) * 0.8, 1.4), 0.35, 0.12)


@son('caisse-claire-trap', 'Caisse claire trap', 'batterie', 'snare 808 drum claquante')
def _(r):
    x = _claire(r, 0.28, 235) * 0.8
    return salle(r, pousse(filtre(x, 'highpass', 150), 2.2), 0.28, 0.1, 9000)


@son('clap', 'Clap', 'batterie', 'mains 808 trap drum')
def _(r):
    s = 0.4
    b = passe(bruit(r, s, 2), 750, 7500)
    v = np.zeros(int(round(s * SR)))
    for d in (0.0, 0.0105, 0.0215):
        i = int(d * SR)
        v[i:] = np.maximum(v[i:], 10 ** (-3 * temps(s)[:len(v) - i] / 0.045))
    i = int(0.031 * SR)
    v[i:] = np.maximum(v[i:], chute(s, 0.26)[:len(v) - i])
    return salle(r, attaque(resonance(b, 1150, 1.2) * v * 3 + b * v, 0.0006), 0.4, 0.14)


@son('charleston-ferme', 'Charleston fermé', 'batterie', 'hi hat closed hh trap drum')
def _(r):
    s = 0.11
    return attaque((passe(_metal(s), 5600, 13000, 3) * 1.4 + passe(bruit(r, s), 6200, 13000) * 0.9) * chute(s, 0.075), 0.0004)


@son('charleston-ouvert', 'Charleston ouvert', 'batterie', 'hi hat open drum')
def _(r):
    s = 0.55
    m = np.vstack([_metal(s), _metal(s, (207, 301, 373, 517, 545, 793))])
    return attaque((passe(m, 5200, 13000, 3) * 1.4 + passe(bruit(r, s, 2), 5800, 13000)) * chute(s, 0.5), 0.0006)


@son('cymbale', 'Cymbale', 'batterie', 'crash refrain drum accent')
def _(r):
    return _crash(r, 2.8)


@son('rimshot', 'Coup de bois', 'batterie', 'rimshot rim click stick drum trap')
def _(r):
    s = 0.12
    x = (sinus(1720, s) * 0.8 + sinus(480, s) * 0.7) * chute(s, 0.05) + passe(bruit(r, s), 2000, 9000) * chute(s, 0.012) * 1.5
    return salle(r, attaque(x, 0.0004), 0.25, 0.08)


@son('shaker', 'Shaker', 'batterie', 'maracas percussion afro latin')
def _(r):
    x = passe(bruit(r, 0.16), 5200, 13000) * np.interp(np.linspace(0, 1, int(0.16 * SR)), [0, 0.25, 0.4, 1], [0, 0.5, 1, 0]) ** 1.6
    return place(x * 2, 0.0)


@son('claquement-doigts', 'Claquement de doigts', 'batterie', 'snap finger rnb')
def _(r):
    s = 0.1
    b = bruit(r, s)
    x = (resonance(b, 2350, 5) * 2.6 + passe(b, 1700, 7000) * 0.7) * chute(s, 0.034)
    return salle(r, ajoute((attaque(x, 0.0005), 0.012, 1), (attaque(x[:int(0.006 * SR)], 0.001) * 0.25, 0, 1)), 0.5, 0.2)


@son('cloche-808', 'Cloche 808', 'batterie', 'cowbell phonk drum memphis')
def _(r):
    s = 0.55
    x = carre(540, s) + carre(800, s, 1)
    x = passe(x, 520, 5200) * (0.6 * chute(s, 0.05) + 0.5 * chute(s, 0.42))
    return attaque(pousse(x * 0.8, 1.5), 0.001)


@son('tom-grave', 'Tom grave', 'batterie', 'drum fill percussion')
def _(r):
    s = 0.8
    x = sinus(82 + 60 * np.exp(-temps(s) * 16)) * chute(s, 0.75) + filtre(bruit(r, s), 'lowpass', 2200) * chute(s, 0.04)
    return salle(r, attaque(x, 0.001), 0.6, 0.12)


# ----------------------------------------------------------------------------- électronique
@son('bip-censure', 'Bip de censure', 'electro', 'beep gros mot clean version radio 1000 hz')
def _(r):
    return attaque(sinus(1000, 0.8), 0.004)


@son('laser', 'Laser', 'electro', 'zap pistolet jeu vidéo pew')
def _(r):
    s = 0.4
    f = 220 + 3400 * np.exp(-temps(s) * 14)
    return salle(r, attaque((carre(f) * 0.6 + sinus(f) * 0.5) * chute(s, 0.42), 0.002), 0.5, 0.15)


@son('piece', 'Pièce gagnée', 'electro', 'coin jeu vidéo rétro 8 bits argent')
def _(r):
    a = carre(988, 0.08) * ligne(0.08, (0, 1), (0.9, 0.8), (1, 0))
    return ajoute((attaque(a, 0.002), 0, 0.5), (attaque(carre(1319, 0.5) * chute(0.5, 0.55), 0.002), 0.08, 0.5))


@son('niveau-gagne', 'Niveau gagné', 'electro', 'level up victoire jeu vidéo réussite')
def _(r):
    sons = [(attaque(carre(440 * 2 ** ((n - 69) / 12), 0.16) * chute(0.16, 0.3), 0.002), i * 0.085, 0.35) for i, n in enumerate((67, 71, 74, 79, 83))]
    fin = sum(carre(440 * 2 ** ((n - 69) / 12), 0.8, n) for n in (79, 83, 86)) / 3 * chute(0.8, 0.9)
    return salle(r, ajoute(*sons, (attaque(fin, 0.002), 0.425, 0.5)), 0.7, 0.18)


@son('erreur', 'Erreur', 'electro', 'buzzer faux perdu refus wrong')
def _(r):
    x = filtre(scie(112, 0.2) + scie(119, 0.2, 2), 'lowpass', 3200) * ligne(0.2, (0, 1), (0.93, 1), (1, 0))
    y = filtre(scie(112, 0.45) + scie(119, 0.45, 2), 'lowpass', 3200) * ligne(0.45, (0, 1), (0.95, 1), (1, 0))
    return ajoute((attaque(x, 0.004), 0, 0.5), (attaque(y, 0.004), 0.27, 0.5))


@son('notification', 'Notification', 'electro', 'message téléphone ding alerte')
def _(r):
    p = [(1, 1, 1), (2.0, 0.35, 0.7), (3.01, 0.18, 0.45), (4.2, 0.08, 0.3)]
    return salle(r, ajoute((attaque(cloche(880, 0.9, p, 0.8), 0.002), 0, 0.5), (attaque(cloche(1318.5, 1.1, p, 1.0), 0.002), 0.13, 0.55)), 0.8, 0.15)


@son('validation', 'Validation', 'electro', 'ok succès correct bouton')
def _(r):
    return ajoute((attaque(sinus(660, 0.09) * chute(0.09, 0.14), 0.003), 0, 0.7), (attaque((sinus(990, 0.32) + 0.2 * sinus(1980, 0.32)) * chute(0.32, 0.3), 0.003), 0.08, 0.7))


@son('clic', 'Clic', 'electro', 'bouton interface souris menu')
def _(r):
    s = 0.05
    return attaque(sinus(1900, s) * chute(s, 0.016) + sinus(620, s) * chute(s, 0.028) * 0.7 + passe(bruit(r, s), 3000, 12000) * chute(s, 0.006), 0.0004)


def _glitch(r, s, morceaux):
    y, i = np.zeros((2, int(round(s * SR)))), 0
    while i < y.shape[1] - 600:
        n = int(r.uniform(0.018, 0.085) * SR)
        genre, f = r.integers(0, 5), r.choice((110, 220, 440, 880, 1760, 3520)) * 2 ** (r.integers(0, 5) / 12)
        d = n / SR
        x = (carre(f, d) * 0.6 if genre == 0 else sinus(expo(d, f * 4, f)) if genre == 1 else
             passe(bruit(r, d), 1500, 12000) * 1.6 if genre == 2 else np.sign(sinus(f, d)) * passe(bruit(r, d), 300, 7000) * 1.8 if genre == 3 else np.zeros(int(round(d * SR))))
        x = attaque(attaque(x, 0.0012)[::-1], 0.0012)[::-1]
        for _ in range(int(r.integers(1, 1 + morceaux))):
            m = min(len(x), y.shape[1] - i)
            if m > 0:
                y[:, i:i + m] += place(x[:m], r.uniform(-0.7, 0.7)) * attaque(np.ones(m)[::-1], 0.0012)[::-1]
            i += len(x)
    return y


@son('glitch-court', 'Glitch court', 'electro', 'bug numérique parasite erreur transition')
def _(r):
    return _glitch(r, 0.45, 3)


@son('glitch-long', 'Glitch long', 'electro', 'bug numérique parasite bégaiement hyperpop')
def _(r):
    return _glitch(r, 1.4, 6)


@son('radio', 'Recherche de station', 'electro', 'radio tuning parasites fm intro')
def _(r):
    s = 2.4
    b = passe(bruit(r, s), 350, 3600)
    siffle = sinus(np.interp(temps(s), np.linspace(0, s, 9), r.uniform(500, 2800, 9)))
    v = np.interp(temps(s), np.linspace(0, s, 14), r.uniform(0.0, 1.0, 14)) ** 2
    accord = filtre(sum(scie(f, s) for f in (262, 330, 392)), 'lowpass', 2400) * np.interp(temps(s), [0, 1.0, 1.1, 1.5, 1.6, s], [0, 0, 1, 1, 0, 0]) * 0.4
    x = passe(b * (0.5 + 0.7 * (1 - v)) * 1.5 + siffle * v * 0.35 + accord, 350, 3600)
    return pousse(x * ligne(s, (0, 0), (0.01, 1), (0.98, 1), (1, 0)), 1.5)


@son('robot', 'Robot', 'electro', 'droïde machine parle futur')
def _(r):
    sons, t = [], 0.0
    for _ in range(9):
        d = r.uniform(0.05, 0.14)
        f = expo(d, r.uniform(500, 2600), r.uniform(500, 2600))
        x = np.sin(TAU * np.cumsum(f) / SR + 2.2 * sinus(f * 0.5)) * np.sin(np.linspace(0, np.pi, len(f))) ** 0.5
        sons.append((x, t, r.uniform(0.5, 0.9)))
        t += d + r.uniform(0.0, 0.035)
    return salle(r, ajoute(*sons), 0.4, 0.1)


# ----------------------------------------------------------------------------- objets et rue
@son('klaxon-dancehall', 'Klaxon dancehall', 'objets', 'air horn airhorn dj reggae soirée corne')
def _(r):
    def coup(s):
        t, x = temps(s), 0
        for f, p in ((466.2, -0.3), (554.4, 0.3), (698.5, 0.0)):
            glisse = f * (1 - 0.05 * np.exp(-t * 45)) * (1 + 0.0025 * np.sin(TAU * 31 * t + f))
            x = x + place(scie(glisse, phase=f, brillance=1.35), p)
        x = resonance(x, 1500, 1.2) * 0.9 + passe(x, 400, 9000) * 0.6
        return attaque(x * ligne(s, (0, 1), (0.93, 1), (1, 0)), 0.006)
    sons = [(coup(0.12), 0, 1), (coup(0.12), 0.17, 1), (coup(0.12), 0.34, 1), (coup(1.0), 0.51, 1)]
    return salle(r, pousse(ajoute(*sons) * 0.45, 1.7), 0.9, 0.12)


@son('sirene', 'Sirène', 'objets', 'police alerte rue urgence')
def _(r):
    s = 4.0
    f = 640 * 2 ** (0.62 * (0.5 - 0.5 * np.cos(TAU * temps(s) / 2.0)) * 1.6)
    x = filtre(scie(f, brillance=0.75) * 0.6 + sinus(f) * 0.6, 'lowpass', 4200)
    return salle(r, x * ligne(s, (0, 0), (0.04, 1), (0.9, 1), (1, 0)), 1.8, 0.35, 4000)


@son('sirene-club', 'Sirène dub', 'objets', 'dub siren reggae sound system alarme')
def _(r):
    s = 1.6
    f = 520 + 420 * signal.sawtooth(TAU * 5.0 * temps(s), 0.5)
    x = filtre(carre(f), 'lowpass', 3800) * ligne(s, (0, 1), (0.95, 1), (1, 0))
    x = attaque(x, 0.005)
    return ajoute(*[(filtre(x, 'lowpass', 3800 * 0.72 ** k), k * 0.33, 0.55 ** k) for k in range(6)])


@son('appareil-photo', 'Appareil photo', 'objets', 'déclic camera flash shutter paparazzi')
def _(r):
    def clac(f, d):
        return attaque((passe(bruit(r, 0.05), f, 11000) * chute(0.05, d) * 2.4 + sinus(f * 0.9, 0.05) * chute(0.05, d * 0.8) * 0.4), 0.0003)
    moteur = passe(bruit(r, 0.13), 1500, 6000) * (0.5 + 0.5 * carre(130, 0.13)) * np.sin(np.linspace(0, np.pi, int(0.13 * SR))) * 0.35
    return salle(r, ajoute((clac(1800, 0.02), 0, 1), (clac(2700, 0.014), 0.028, 0.7), (clac(1500, 0.022), 0.085, 0.9), (moteur, 0.1, 1)), 0.25, 0.08)


@son('caisse-enregistreuse', 'Caisse enregistreuse', 'objets', 'argent money cha ching cash tiroir')
def _(r):
    p = [(1, 1, 1), (1.505, 0.6, 0.8), (2.31, 0.5, 0.6), (3.12, 0.35, 0.45), (4.4, 0.25, 0.35)]
    c = lambda v: attaque(passe(bruit(r, 0.045), 1200, 9000) * chute(0.045, 0.02), 0.0004) * v
    tiroir = passe(bruit(r, 0.22), 500, 5000) * ligne(0.22, (0, 0), (0.3, 0.4), (0.85, 1), (1, 0)) * 0.8
    pieces = [(cloche(r.uniform(4200, 7200), 0.12, [(1, 1, 1), (1.4, 0.6, 0.8)], 0.09) * r.uniform(0.08, 0.2), 0.42 + r.uniform(0, 0.25), 1) for _ in range(10)]
    return salle(r, ajoute((c(3), 0, 0.6), (c(3.5), 0.075, 0.7), (tiroir, 0.1, 1), (c(4), 0.31, 0.7), (attaque(cloche(2093, 1.5, p, 1.3), 0.0008), 0.13, 0.5),
                           (attaque(cloche(2637, 1.4, p, 1.2), 0.0008), 0.15, 0.35), *pieces), 0.6, 0.1)


@son('verre-casse', 'Verre qui casse', 'objets', 'bris vitre glass éclat')
def _(r):
    sons = [(attaque(passe(bruit(r, 0.09, 2), 2500, 15000) * chute(0.09, 0.04) * 3, 0.0004), 0, 1)]
    for i in range(75):
        t = 0.0 if i < 14 else r.gamma(1.6, 0.16)
        f, d = r.uniform(2300, 11000), r.uniform(0.04, 0.32)
        x = cloche(f, d * 1.1, [(1, 1, 1), (1.52, 0.6, 0.7), (2.27, 0.4, 0.5)], d)
        sons.append((place(attaque(x, 0.0004), r.uniform(-0.9, 0.9)), t, r.uniform(0.05, 0.3) * np.exp(-t * 1.2)))
    return salle(r, ajoute(*sons), 0.7, 0.14, 11000)


@son('horloge', 'Horloge', 'objets', 'tic tac temps suspense montre seconde')
def _(r):
    def tic(f):
        x = (sinus(f, 0.07) * 0.6 + sinus(f * 2.63, 0.07) * 0.4) * chute(0.07, 0.03) + passe(bruit(r, 0.07), 2500, 9000) * chute(0.07, 0.008) * 1.4
        return ajoute((attaque(x, 0.0004), 0, 1), (attaque(x, 0.0004), 0.021, 0.3))
    return salle(r, ajoute(*[(tic(2350 if k % 2 == 0 else 1870), 0.02 + k * 0.5, 1) for k in range(8)]), 0.4, 0.12)[:, :4 * SR]


@son('battement-coeur', 'Battement de cœur', 'objets', 'heartbeat coeur suspense tension peur')
def _(r):
    def coup(f, d):
        return attaque(sinus(f + 28 * np.exp(-temps(0.3) * 30)) * chute(0.3, d) + filtre(bruit(r, 0.3), 'lowpass', 130) * chute(0.3, d * 0.6) * 1.5, 0.006)
    return pousse(ajoute(*[(coup(52, 0.24), k * 0.92, 1) for k in range(4)], *[(coup(61, 0.17), k * 0.92 + 0.27, 0.65) for k in range(4)]) * 0.8, 1.5)


@son('cloche-eglise', "Cloche d'église", 'objets', 'bell glas village grave')
def _(r):
    p = [(0.5, 0.7, 1.3), (1, 1, 1), (1.19, 0.75, 0.75), (1.5, 0.5, 0.6), (2, 0.85, 0.65), (2.52, 0.35, 0.4), (3.01, 0.3, 0.32), (4.17, 0.22, 0.22), (5.43, 0.16, 0.15)]
    x = cloche(311, 5.0, p, 4.6) + cloche(311.9, 5.0, p[:5], 4.3) * 0.5
    return salle(r, attaque(ajoute((x, 0, 0.3), (passe(bruit(r, 0.05), 900, 6000) * chute(0.05, 0.02), 0, 0.5)), 0.001), 2.5, 0.25, 5000)


@son('sonnerie', 'Sonnerie de téléphone', 'objets', 'phone ring appel allo ancien')
def _(r):
    s = 1.1
    marteau = 0.5 + 0.5 * signal.square(TAU * 21 * temps(s), 0.35)
    marteau = filtre(marteau, 'lowpass', 90)
    x = cloche(1180, s, [(1, 1, 50), (2.41, 0.6, 50), (4.1, 0.3, 50)], 1) * marteau + cloche(1420, s, [(1, 0.8, 50), (2.37, 0.5, 50), (3.9, 0.3, 50)], 1) * (1.05 - marteau)
    x = attaque(x * ligne(s, (0, 1), (0.9, 1), (1, 0)), 0.008)
    return salle(r, ajoute((x, 0, 0.4), (x, 1.45, 0.4)), 0.7, 0.15)


@son('machine-a-ecrire', 'Machine à écrire', 'objets', 'clavier touche typewriter texte frappe')
def _(r):
    sons, t = [], 0.0
    for k in range(11):
        f = r.uniform(1500, 2400)
        x = passe(bruit(r, 0.06), f, 9000) * chute(0.06, 0.018) * 2.4 + sinus(r.uniform(260, 340), 0.06) * chute(0.06, 0.03) * 0.5
        sons.append((place(attaque(x, 0.0004), r.uniform(-0.25, 0.25)), t, r.uniform(0.7, 1)))
        t += r.uniform(0.09, 0.2)
    ding = cloche(2349, 0.9, [(1, 1, 1), (2.7, 0.4, 0.5), (5.1, 0.15, 0.3)], 0.9)
    return salle(r, ajoute(*sons, (attaque(ding, 0.001), t + 0.05, 0.35)), 0.35, 0.1)


@son('foule-applaudit', 'Applaudissements', 'objets', 'foule public concert bravo mains live')
def _(r):
    s, n = 4.5, int(4.5 * SR)
    y = np.zeros((2, n + SR))
    modeles = []
    for _ in range(26):
        d = 0.045
        b = bruit(r, d)
        modeles.append(attaque(resonance(b, r.uniform(900, 2400), r.uniform(1.0, 2.6)) * 2 * chute(d, r.uniform(0.014, 0.03)) + passe(b, 700, 8000) * chute(d, 0.008), 0.0004))
    for _ in range(95):
        debut, rythme, pos, v = abs(r.normal(0, 0.45)), r.uniform(0.17, 0.27), r.uniform(-1, 1), r.uniform(0.25, 1) ** 1.6
        fin, m = s - abs(r.normal(0, 0.9)), modeles[r.integers(0, len(modeles))]
        t = debut
        while t < fin:
            i = int(t * SR)
            y[:, i:i + len(m)] += place(m, pos) * v * r.uniform(0.7, 1)
            t += rythme * r.uniform(0.92, 1.08)
    y = y[:, :n] * ligne(s, (0, 0.3), (0.12, 1), (0.6, 1), (1, 0))
    return salle(r, y * 0.35, 1.5, 0.45, 5000)


# ----------------------------------------------------------------------------- ambiances (elles tournent en boucle sans raccord audible)
def boucle(x, raccord=1.0):
    """La fin se fond dans le début : le son peut être répété bout à bout."""
    n = int(raccord * SR)
    a = np.sin(np.linspace(0, np.pi / 2, n))
    y = x[:, :-n].copy()
    y[:, :n] = y[:, :n] * a + x[:, -n:] * a[::-1]
    return y


def lent(r, s, f, bas, haut):
    """Un volume qui varie doucement au hasard entre bas et haut."""
    x = filtre(r.standard_normal(int(round(s * SR)) + SR * 4), 'lowpass', f, 1)[SR * 4:]
    x = (x - x.min()) / (x.max() - x.min())
    return bas + (haut - bas) * x


@son('pluie', 'Pluie', 'ambiances', 'rain eau calme lofi météo', boucle=True)
def _(r):
    s = 13.0
    fond = passe(bruit(r, s, 2), 500, 9000, 1) * lent(r, s, 0.3, 0.8, 1.0) * 0.55
    gouttes = np.zeros((2, int(round(s * SR))))
    for _ in range(int(s * 150)):
        i, d = int(r.uniform(0, s - 0.05) * SR), 0.03
        f = r.uniform(900, 6500)
        g = place(attaque(sinus(expo(d, f, f * r.uniform(1.0, 1.35))) * chute(d, r.uniform(0.006, 0.022)), 0.0006), r.uniform(-1, 1)) * r.exponential(0.11)
        gouttes[:, i:i + g.shape[1]] += g[:, :gouttes.shape[1] - i]
    return boucle(fond + np.clip(gouttes, -0.8, 0.8))


@son('orage', 'Orage', 'ambiances', 'tonnerre thunder pluie éclair')
def _(r):
    s = 9.0
    pluie = passe(bruit(r, s, 2), 400, 7000, 1) * 0.22
    x = np.zeros((2, int(round(s * SR))))
    for d, v, vif in ((0.6, 1.0, 1.0), (1.25, 0.55, 0.3), (2.1, 0.7, 0.2), (3.6, 0.4, 0.1)):
        l = s - d
        b = filtre_mobile(bruit(r, l, 2), coupe_haut(lambda t, k=vif: 70 + 260 * np.exp(-t * 4) + 3500 * k * np.exp(-t * 40), 1.7))
        b *= np.clip(lent(r, l, 5, -0.2, 1.5), 0.05, 1.5) * chute(l, 6.5) * v * 4
        x[:, int(d * SR):int(d * SR) + b.shape[1]] += attaque(b, 0.03)[:, :x.shape[1] - int(d * SR)]
    return (pousse(x * 0.6, 1.5) + pluie) * ligne(s, (0, 0), (0.05, 1), (0.75, 1), (1, 0))


@son('vent', 'Vent', 'ambiances', 'wind tempête froid désert souffle', boucle=True)
def _(r):
    s = 13.0
    y = 0
    for f, l, v, p in ((240, 0.5, 1.0, -0.4), (480, 0.32, 0.8, 0.5), (900, 0.2, 0.35, 0.0)):
        c = lent(r, s, 0.35, 0.72, 1.4)
        points = c[::SR // 50]
        b = filtre_mobile(bruit(r, s), bande(lambda t, c=points, f=f: f * c[min(len(c) - 1, int(t * len(c)))], l))
        y = y + place(b * c ** 2 * v * 2, p)
    return boucle(y + passe(bruit(r, s, 2), 60, 300, 1) * 0.5, 2.0)


@son('vagues', 'Vagues', 'ambiances', 'mer océan plage eau été', boucle=True)
def _(r):
    s = 15.0
    y = passe(bruit(r, s, 2), 200, 2500, 1) * 0.12
    for d, l, v in ((-1.0, 6.5, 0.8), (3.4, 7.0, 1.0), (8.2, 6.8, 0.85)):
        b = filtre_mobile(bruit(r, l, 2), coupe_haut(lambda t: 350 + 6500 * np.exp(-((t - 0.42) / 0.2) ** 2), 1.3))
        b *= np.interp(np.linspace(0, 1, b.shape[1]), [0, 0.38, 0.5, 1], [0, 1, 0.75, 0]) ** 1.7 * v * 1.4
        i = int(d * SR)
        for depart in (i, i + int(14 * SR)):        # la vague coupée par la fin revient au début
            a, z = max(0, depart), min(y.shape[1], depart + b.shape[1])
            if z > a:
                y[:, a:z] += b[:, a - depart:z - depart]
    return boucle(y)


@son('feu', 'Feu de camp', 'ambiances', 'fire cheminée crépitement bois', boucle=True)
def _(r):
    s = 13.0
    y = passe(bruit(r, s, 2), 60, 420, 1) * lent(r, s, 1.5, 0.5, 1.1) * 0.6 + passe(bruit(r, s, 2), 1500, 6000, 1) * 0.045
    for _ in range(int(s * 15)):
        i, d = int(r.uniform(0, s - 0.06) * SR), r.uniform(0.004, 0.03)
        c = passe(bruit(r, 0.05), r.uniform(600, 2500), r.uniform(4000, 12000)) * chute(0.05, d) * min(2.5, r.exponential(0.8))
        y[:, i:i + len(c)] += place(attaque(c, 0.0004), r.uniform(-0.8, 0.8))
    return boucle(y)


@son('vinyle', 'Vinyle', 'ambiances', 'craquements disque lofi vieux platine crackle', boucle=True)
def _(r):
    s = 9.0
    y = passe(bruit(r, s, 2), 200, 6000, 1) * 0.05 + filtre(bruit(r, s, 2), 'lowpass', 90) * 0.12
    for _ in range(int(s * 28)):
        i, fort = int(r.uniform(0, s - 0.02) * SR), min(0.4, r.exponential(0.13))
        c = passe(bruit(r, 0.012), r.uniform(700, 1800), r.uniform(3500, 9000)) * chute(0.012, r.uniform(0.002, 0.006)) * fort * 4
        y[:, i:i + len(c)] += place(attaque(c, 0.0002), r.uniform(-0.6, 0.6))
    return boucle(y)


@son('nuit', "Nuit d'été", 'ambiances', 'grillons cigales campagne calme', boucle=True)
def _(r):
    s = 13.0
    y = passe(bruit(r, s, 2), 150, 1500, 1) * 0.05
    for f, periode, pos, v in ((4350, 0.62, -0.7, 0.5), (4720, 0.71, 0.6, 0.4), (3980, 0.93, 0.1, 0.25), (5230, 0.55, -0.2, 0.15)):
        t = r.uniform(0, periode)
        while t < s - 0.3:
            for k in range(3):
                d = 0.026
                g = sinus(f * r.uniform(0.997, 1.003), d) * np.sin(np.linspace(0, np.pi, int(round(d * SR)))) ** 2
                i = int((t + k * 0.042) * SR)
                y[:, i:i + len(g)] += place(g, pos) * v
            t += periode * r.uniform(0.96, 1.05)
    return boucle(salle(r, y, 0.8, 0.12)[:, :int(round(s * SR))])


@son('oiseaux', 'Oiseaux', 'ambiances', 'birds matin forêt nature printemps', boucle=True)
def _(r):
    s = 13.0
    y = np.zeros((2, int(round(s * SR))))
    for f, pos, v, n in ((3300, -0.6, 0.5, 6), (4300, 0.5, 0.35, 5), (2600, 0.1, 0.3, 3)):
        for t in np.sort(r.uniform(0.2, s - 1.6, n)):
            motif = [(r.uniform(0.75, 1.35), r.uniform(0.75, 1.35), r.uniform(0.04, 0.13)) for _ in range(r.integers(2, 5))]
            for _ in range(r.integers(1, 4)):
                for a, b, d in motif:
                    g = sinus(expo(d, f * a, f * b) * (1 + 0.015 * np.sin(TAU * 38 * temps(d))))
                    i = int(t * SR)
                    g = place(g * np.sin(np.linspace(0, np.pi, len(g))) ** 1.3, pos) * v
                    y[:, i:i + g.shape[1]] += g[:, :max(0, y.shape[1] - i)]
                    t += d + 0.02
    fond = passe(bruit(r, s, 2), 250, 3000, 1) * lent(r, s, 0.4, 0.03, 0.06)
    return boucle(salle(r, y, 1.6, 0.35, 7000)[:, :int(round(s * SR))] + fond)


# ----------------------------------------------------------------------------- mesure et mise à niveau
def loudness(x):
    """Volume ressenti (norme BS.1770) : le plus fort sur 0,4 s, en LUFS."""
    b = signal.lfilter([1.5308412300, -2.6509799951, 1.1690790799], [1, -1.6636551132, 0.7125954280], x, axis=-1)
    b = signal.lfilter([1.0, -2.0, 1.0], [1, -1.9891696736, 0.9891990357], b, axis=-1)
    n = int(0.4 * SR)
    p = np.pad((b ** 2).sum(0), (n, n))
    c = np.cumsum(p)
    return -0.691 + 10 * np.log10(max(1e-12, (c[n:] - c[:-n]).max() / n))


def vraie_crete(x):
    return 20 * np.log10(max(1e-9, np.abs(signal.resample_poly(x, 4, 1, axis=-1)).max()))


def finir(s, x):
    x = deux(np.asarray(x, float))
    bord = SR // 2
    x = np.pad(x, ((0, 0), (bord, bord)), 'wrap' if s.get('boucle') else 'constant')
    x = signal.sosfiltfilt(signal.butter(2, 18, 'highpass', fs=SR, output='sos'), x, axis=-1)
    x = signal.sosfiltfilt(signal.butter(3, 17500, 'lowpass', fs=SR, output='sos'), x, axis=-1)[:, bord:-bord]
    if not s.get('boucle'):
        fort = np.nonzero(np.abs(x).max(0) > np.abs(x).max() * 10 ** (-62 / 20))[0]
        x = x[:, max(0, fort[0] - 8):min(x.shape[1], fort[-1] + int(0.03 * SR))]
        n = min(int(0.03 * SR), x.shape[1] // 5)
        x[:, -n:] *= np.cos(np.linspace(0, np.pi / 2, n)) ** 2
        x[:, :16] *= np.linspace(0, 1, 16)
        x = np.pad(x, ((0, 0), (0, 256)))          # un peu de silence : la conversion en OGG a la place de finir
    but = -26.0 if s['categorie'] == 'ambiances' else -16.0
    gain = min(but - loudness(x), -2.0 - vraie_crete(x))        # -2 dB : il reste de la place pour la conversion en OGG
    return x * 10 ** (gain / 20)


def main():
    dossier, debuts = sys.argv[1], sys.argv[2:]
    os.makedirs(dossier, exist_ok=True)
    for s in SONS:
        if debuts and not any(s['id'].startswith(d) for d in debuts):
            continue
        r = np.random.default_rng(zlib.crc32(s['id'].encode()))
        x = finir(s, s['fait'](r))
        assert np.isfinite(x).all(), s['id']
        bruit_fin = r.uniform(-0.5, 0.5, x.shape) + r.uniform(-0.5, 0.5, x.shape)
        wavfile.write(os.path.join(dossier, s['id'] + '.wav'), SR, np.clip(np.round(x.T * 32767 + bruit_fin.T), -32768, 32767).astype(np.int16))
        print(f"{s['id']:26} {x.shape[1] / SR:5.2f} s  {loudness(x):6.1f} LUFS  crête {vraie_crete(x):5.1f} dB", flush=True)
    if not debuts:
        liste = [dict(id=s['id'], nom=s['nom'], categorie=s['categorie'], mots=s['mots'], boucle=bool(s.get('boucle'))) for s in SONS]
        with open(os.path.join(dossier, 'sons.json'), 'w', encoding='utf-8', newline='\n') as f:
            json.dump(dict(categories=[dict(id=i, nom=n) for i, n in CATEGORIES], sons=liste), f, ensure_ascii=False, indent=1)


if __name__ == '__main__':
    main()
