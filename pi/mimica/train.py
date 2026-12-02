#!/usr/bin/env python3
"""Treina o MLP de gestos no PC a partir dos CSV de record.py. Ver README.md e S12.

    .venv/bin/python train.py --train s1 --test s2 --out model/mlp.npz
"""
import argparse
import glob
import os
import sys

import numpy as np

QUI = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, QUI)

from mimica.features import GESTURES, WindowFeatures, frame_features, mirror, mirror_label  # noqa: E402

ACURACIA_MIN = 0.90


def parse_nome(caminho):
    """data/<sessao>_<pessoa>_<rotulo>.csv -> (sessao, pessoa, rotulo). O rótulo pode ter '_'."""
    base = os.path.basename(caminho)[:-len(".csv")]
    sessao, pessoa, rotulo = base.split("_", 2)
    if rotulo not in GESTURES:
        raise ValueError("rótulo desconhecido em %s" % caminho)
    return sessao, pessoa, rotulo


def ler_csv(caminho):
    """CSV -> ndarray (n,33,3) de landmarks."""
    dados = np.loadtxt(caminho, delimiter=",", skiprows=1, ndmin=2)
    return dados[:, 1:100].reshape(-1, 33, 3)


def features_arquivo(lms, W):
    """Janelas W dentro de UM arquivo (nunca atravessam arquivos) -> (n,38)."""
    wf = WindowFeatures(W)
    return np.stack([wf.push(frame_features(lm)) for lm in lms])


def montar(pasta, sessoes, W):
    """Features e rótulos (índices) das sessões, com cada arquivo + seu espelho."""
    X, y = [], []
    for caminho in sorted(glob.glob(os.path.join(pasta, "*.csv"))):
        sessao, _, rotulo = parse_nome(caminho)
        if sessao not in sessoes:
            continue
        lms = ler_csv(caminho)
        if len(lms) == 0:
            continue
        X.append(features_arquivo(lms, W))
        y += [GESTURES.index(rotulo)] * len(lms)
        X.append(features_arquivo(np.stack([mirror(lm) for lm in lms]), W))
        y += [GESTURES.index(mirror_label(rotulo))] * len(lms)
    if not X:
        raise SystemExit("train: nenhum CSV das sessões %s em %s" % (sorted(sessoes), pasta))
    return np.concatenate(X), np.array(y)


def treinar(Xtr, ytr, Xte, yte, out):
    from sklearn.neural_network import MLPClassifier
    from sklearn.preprocessing import StandardScaler

    if sorted(set(ytr.tolist())) != list(range(len(GESTURES))):
        raise SystemExit("train: o treino precisa ter as %d classes; tem %s" % (len(GESTURES), sorted(set(ytr.tolist()))))
    scaler = StandardScaler().fit(Xtr)  # só no treino
    clf = MLPClassifier(hidden_layer_sizes=(32,), activation="relu", max_iter=2000, random_state=0)
    clf.fit(scaler.transform(Xtr), ytr)
    pred = clf.predict(scaler.transform(Xte))

    n = len(GESTURES)
    conf = np.zeros((n, n), dtype=int)  # linha = real, coluna = previsto
    for r, p in zip(yte, pred):
        conf[r, p] += 1
    acc = float((pred == yte).mean())
    recall = [conf[k, k] / conf[k].sum() if conf[k].sum() else float("nan") for k in range(n)]

    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    np.savez(out, W1=clf.coefs_[0], b1=clf.intercepts_[0], W2=clf.coefs_[1], b2=clf.intercepts_[1],
             mu=scaler.mean_, sigma=scaler.scale_, classes=np.array(GESTURES))
    return acc, recall, conf


def relatorio(acc, recall, conf, args, n_tr, n_te):
    L = ["# Relatório do treino do classificador de gestos", "",
         "- treino: %s (%d janelas, com espelho)" % (args.train, n_tr),
         "- teste: %s (%d janelas, com espelho)" % (args.test, n_te),
         "- janela W=%d, MLP 38-32-%d" % (args.window, len(GESTURES)), "",
         "**Acurácia no teste: %.4f** (mínimo %.2f)" % (acc, ACURACIA_MIN), "",
         "## Recall por classe", ""]
    for k, g in enumerate(GESTURES):
        L.append("- %s: %.4f" % (g, recall[k]))
    L += ["", "## Matriz de confusão (linha = real, coluna = previsto)", "",
          "| real \\ previsto | " + " | ".join(GESTURES) + " |",
          "|---|" + "---|" * len(GESTURES)]
    for k, g in enumerate(GESTURES):
        L.append("| %s | " % g + " | ".join(str(v) for v in conf[k]) + " |")
    return "\n".join(L) + "\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--train", required=True, help="sessões de treino, separadas por vírgula (ex.: s1 ou s1,s3)")
    ap.add_argument("--test", required=True, help="sessões de teste (ex.: s2)")
    ap.add_argument("--out", default=os.path.join(QUI, "model", "mlp.npz"))
    ap.add_argument("--data", default=os.path.join(QUI, "data"))
    ap.add_argument("--window", type=int, default=10)
    args = ap.parse_args()

    tr = set(args.train.split(","))
    te = set(args.test.split(","))
    if tr & te:
        raise SystemExit("train: sessão em treino e teste ao mesmo tempo: %s" % sorted(tr & te))
    Xtr, ytr = montar(args.data, tr, args.window)
    Xte, yte = montar(args.data, te, args.window)
    acc, recall, conf = treinar(Xtr, ytr, Xte, yte, args.out)

    texto = relatorio(acc, recall, conf, args, len(ytr), len(yte))
    rel = os.path.join(os.path.dirname(os.path.abspath(args.out)), "report.md")
    with open(rel, "w") as f:
        f.write(texto)
    print(texto)
    print("train: modelo em %s, relatório em %s" % (args.out, rel))
    if acc < ACURACIA_MIN:
        print("train: acurácia %.4f < %.2f" % (acc, ACURACIA_MIN))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
