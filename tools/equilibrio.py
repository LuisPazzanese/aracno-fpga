#!/usr/bin/env python3
"""Simulador ESTÁTICO de equilíbrio da aranha nos passos de Spider::build() (S13, mímica).

Lê as tabelas de passos despejadas por `make -C firmware dump-steps` (tests/build/steps.json) e a geometria
tools/aranha_geometria.json. Para cada passo de cada movimento: acumula os ângulos das 18 juntas a partir da pose em pé
(hip0 = -20/0/+20, joelho 45, tornozelo 45), calcula os 6 pés no referencial do corpo (quadril gira no plano horizontal;
joelho e tornozelo no plano vertical), decide quais pés estão no chão, ajusta um plano aos pés no chão (mínimos quadrados =
chão; o corpo inclina), projeta o centro de massa total ao longo da normal desse plano e dá a MARGEM = distância do CoM
projetado à aresta mais próxima do polígono de apoio (negativa = fora = a aranha tomba).

ATENÇÃO: a geometria em tools/aranha_geometria.json é PLACEHOLDER (só as 4 alturas medidas em 2026-12-02 são reais). As
margens só valem depois das medidas do Luiz (`--medidas` lista quais). Estático: ignora inércia, atrito e a flexibilidade
dos servos; o pé de uma pata "no chão" é o que o firmware considera (joelho <= tornozelo) e que não fica mais de 5 mm
acima do plano ajustado.

Uso: tools/equilibrio.py [--motion M_RAISE_RF,WAVE,...] [--apoio 1,2,3] [--powerbank-x MM] [--powerbank-y MM]
                         [--resumo] [--json] [--passos steps.json] [--geometria geo.json] [--apos M_X,...]
                         [--verifica] [--medidas]
Sem --passos, roda `make -C firmware dump-steps` e lê tests/build/steps.json (sempre o firmware atual).
"""
import argparse
import json
import math
import subprocess
import sys
from pathlib import Path

import numpy as np

RAIZ = Path(__file__).resolve().parent.parent
GEOMETRIA_PADRAO = Path(__file__).resolve().parent / "aranha_geometria.json"
PASSOS_PADRAO = RAIZ / "tests" / "build" / "steps.json"

PERNAS = ["RF", "RM", "RB", "LF", "LM", "LB"]
HIP0 = [-20, 0, 20, -20, 0, 20]
EM_PE = (45, 45)       # joelho, tornozelo
DEITADA = (90, 45)

MOTIONS_PADRAO = ["M_RAISE_RF", "M_RAISE_LF", "M_WAVE", "M_WAVE_LF", "M_LOWER_RF", "M_LOWER_LF"]
# Movimentos que partem da pose deitada (servos soltos/deitada) em vez da pose em pé.
PARTEM_DEITADOS = {"M_STAND", "M_LIE", "M_ZERO"}
# Pose de partida de um movimento = pose em pé + estes movimentos (mesmo apoio) aplicados até o fim. Substituível por --apos.
PRECEDENTES = {"M_LOWER_RF": ["M_WAVE"], "M_LOWER_LF": ["M_WAVE_LF"]}

AVISO = ("GEOMETRIA PLACEHOLDER: só as 4 alturas medidas em 2026-12-02 são reais; as margens só valem depois das "
         "medidas do Luiz (tools/equilibrio.py --medidas).")


# ---------------------------------------------------------------- geometria

def desembrulha(obj):
    """{"valor": v, "_inferencia": ...} -> v; dicts aninhados recursivamente; chaves iniciadas por _ são descartadas."""
    if isinstance(obj, dict):
        if "valor" in obj:
            return obj["valor"]
        return {k: desembrulha(v) for k, v in obj.items() if not k.startswith("_")}
    return obj


def conta_valores(obj):
    """(total, inferidos): folhas {"valor":...} do JSON bruto e quantas têm _inferencia true."""
    if isinstance(obj, dict):
        if "valor" in obj:
            return 1, 1 if obj.get("_inferencia") else 0
        t = i = 0
        for k, v in obj.items():
            if not k.startswith("_"):
                a, b = conta_valores(v)
                t += a
                i += b
        return t, i
    return 0, 0


def carrega_geometria(caminho=GEOMETRIA_PADRAO):
    with open(caminho, encoding="utf-8") as f:
        bruto = json.load(f)
    g = desembrulha(bruto)
    g["_contagem"] = conta_valores(bruto)
    return g


# ---------------------------------------------------------------- cinemática

def angulos_pose(joelho, tornozelo):
    """Vetor de 18 ângulos (motor = perna*3 + junta) da pose com este joelho/tornozelo e os quadris em hip0."""
    ang = np.zeros(18)
    for leg in range(6):
        ang[leg * 3:leg * 3 + 3] = (HIP0[leg], joelho, tornozelo)
    return ang


def fk_perna(g, leg, hip, joelho, tornozelo):
    """Pontos da perna no referencial do corpo (mm): quadril H, joelho S1, tornozelo S2, pé P.

    Ângulo de cada elo = graus a partir da horizontal para fora, positivo para BAIXO. Joelho +1° = fêmur sobe 1°;
    tornozelo +1° = tíbia desce 1° em relação ao fêmur. Quadril: negativo = para a frente (mesmo valor nos 2 lados).
    """
    q = g["quadris"][PERNAS[leg]]
    e = g["elos"]
    lado = -1.0 if leg < 3 else 1.0
    th = math.radians(hip + q["montagem_deg"])
    u = np.array([-math.sin(th), lado * math.cos(th), 0.0])       # horizontal, para fora da perna
    z = np.array([0.0, 0.0, 1.0])
    H = np.array([q["pos_mm"][0], q["pos_mm"][1], 0.0])
    S1 = H + e["coxa_mm"] * u - e["coxa_abaixo_mm"] * z
    psi2 = math.radians(e["femur_ang_deg"] - (joelho - 45.0))
    S2 = S1 + e["femur_mm"] * (math.cos(psi2) * u - math.sin(psi2) * z)
    psi3 = math.radians(e["tibia_ang_deg"] - (joelho - 45.0) + (tornozelo - 45.0))
    P = S2 + e["tibia_mm"] * (math.cos(psi3) * u - math.sin(psi3) * z)
    return H, S1, S2, P


def pes_do_corpo(g, ang):
    """(6,3) posições dos pés para o vetor de 18 ângulos."""
    return np.array([fk_perna(g, l, ang[3 * l], ang[3 * l + 1], ang[3 * l + 2])[3] for l in range(6)])


def centro_de_massa(g, ang, powerbank_dx=0.0, powerbank_dy=0.0):
    """(massa_total_g, CoM (3,) mm): corpo + cargas + os 3 trechos de cada perna (massa no ponto médio do trecho)."""
    massas, pontos = [], []
    massas.append(g["corpo"]["massa_g"])
    pontos.append(np.array(g["corpo"]["com_mm"], float))
    for nome, c in g["cargas"].items():
        p = np.array(c["pos_mm"], float)
        if nome == "powerbank":
            p = p + np.array([powerbank_dx, powerbank_dy, 0.0])
        massas.append(c["massa_g"])
        pontos.append(p)
    m = g["massa_elos_g"]
    for l in range(6):
        H, S1, S2, P = fk_perna(g, l, ang[3 * l], ang[3 * l + 1], ang[3 * l + 2])
        for mass, a, b in ((m["coxa"], H, S1), (m["femur"], S1, S2), (m["tibia"], S2, P)):
            massas.append(mass)
            pontos.append((a + b) / 2.0)
    massas = np.array(massas, float)
    pontos = np.array(pontos)
    total = massas.sum()
    return total, (massas[:, None] * pontos).sum(axis=0) / total


# ---------------------------------------------------------------- plano, polígono, margem

def ajusta_plano(pts):
    """Mínimos quadrados de z = a*x + b*y + c sobre pts (N,3). Devolve (a, b, c)."""
    pts = np.asarray(pts, float)
    A = np.c_[pts[:, 0], pts[:, 1], np.ones(len(pts))]
    sol, *_ = np.linalg.lstsq(A, pts[:, 2], rcond=None)
    return float(sol[0]), float(sol[1]), float(sol[2])


def altura_sobre_plano(pts, plano):
    """Distância (mm, com sinal; + = acima do plano, no lado do corpo) de cada ponto ao plano (a,b,c)."""
    a, b, c = plano
    pts = np.asarray(pts, float)
    return (pts[:, 2] - (a * pts[:, 0] + b * pts[:, 1] + c)) / math.sqrt(1.0 + a * a + b * b)


def _base_plano(plano):
    """(normal para cima, e1, e2): base ortonormal destro; e1,e2 no plano, e1 aponta para a frente (x do corpo)."""
    a, b, _ = plano
    n = np.array([-a, -b, 1.0])
    n /= np.linalg.norm(n)
    e1 = np.array([1.0, 0.0, 0.0]) - n[0] * n
    e1 /= np.linalg.norm(e1)
    e2 = np.cross(n, e1)
    return n, e1, e2


def casco_convexo(p2):
    """Índices do casco convexo (anti-horário) de pontos 2D (cadeia monotônica de Andrew)."""
    idx = sorted(range(len(p2)), key=lambda i: (p2[i][0], p2[i][1]))

    def cruz(o, a, b):
        return (p2[a][0] - p2[o][0]) * (p2[b][1] - p2[o][1]) - (p2[a][1] - p2[o][1]) * (p2[b][0] - p2[o][0])

    def cadeia(ordem):
        c = []
        for i in ordem:
            while len(c) >= 2 and cruz(c[-2], c[-1], i) <= 1e-9:
                c.pop()
            c.append(i)
        return c

    baixo = cadeia(idx)
    cima = cadeia(reversed(idx))
    return baixo[:-1] + cima[:-1]


def margem_apoio(pes, com, plano=None):
    """Margem estática (mm) do CoM sobre o polígono de apoio dos `pes` (N,3), no referencial do corpo.

    O chão é o plano de mínimos quadrados dos pés (ou `plano`); o CoM é projetado ao longo da normal (= vertical).
    Devolve (margem, (i, j), plano): distância do CoM projetado à aresta mais próxima do casco convexo dos pés
    (i, j = índices em `pes`), negativa se o CoM está fora. Casco degenerado (<3 pés não colineares): (-inf, None, plano).
    """
    pes = np.asarray(pes, float)
    if plano is None:
        plano = ajusta_plano(pes)
    _, e1, e2 = _base_plano(plano)
    p2 = [(float(p @ e1), float(p @ e2)) for p in pes]
    c2 = (float(np.asarray(com, float) @ e1), float(np.asarray(com, float) @ e2))
    casco = casco_convexo(p2)
    if len(casco) < 3:
        return -math.inf, None, plano
    melhor, aresta = math.inf, None
    for k in range(len(casco)):
        i, j = casco[k], casco[(k + 1) % len(casco)]
        ex, ey = p2[j][0] - p2[i][0], p2[j][1] - p2[i][1]
        d = (ex * (c2[1] - p2[i][1]) - ey * (c2[0] - p2[i][0])) / math.hypot(ex, ey)
        if d < melhor:
            melhor, aresta = d, (i, j)
    return melhor, aresta, plano


def escolhe_chao(g, pes, ang):
    """Índices dos pés no chão e o plano ajustado a eles.

    Candidatos = pés com joelho <= tornozelo (critério do firmware: joelho > tornozelo = no ar). Ajusta o plano por mínimos
    quadrados e descarta, um por vez (o mais alto primeiro), o pé que fica mais que `pe_no_ar_acima_do_plano_mm` acima do
    plano, até sobrarem só pés dentro do limite ou 3. Com menos de 3 candidatos: ([], None) = sem apoio dos pés.
    """
    lim = g["criterios"]["pe_no_ar_acima_do_plano_mm"]
    chao = [l for l in range(6) if ang[3 * l + 1] <= ang[3 * l + 2]]
    while len(chao) >= 3:
        plano = ajusta_plano(pes[chao])
        if len(chao) == 3:
            return chao, plano
        h = altura_sobre_plano(pes[chao], plano)
        k = int(np.argmax(h))
        if h[k] <= lim:
            return chao, plano
        del chao[k]
    return [], None


def cantos_barriga(g):
    """4 cantos da barriga (face de baixo do corpo, a 'barriga_abaixo_acrilico_mm' abaixo do acrílico) e seus nomes."""
    cx, cy = g["corpo"]["acrilico_mm"]
    zb = -g["corpo"]["barriga_abaixo_acrilico_mm"]
    pts = np.array([[cx / 2, -cy / 2, zb], [cx / 2, cy / 2, zb], [-cx / 2, cy / 2, zb], [-cx / 2, -cy / 2, zb]])
    return pts, ["bFD", "bFE", "bTE", "bTD"]


def analisa_pose(g, ang, powerbank_dx=0.0, powerbank_dy=0.0):
    """Margem de uma pose. modo = 'pes' (>=3 pés no chão) ou 'barriga' (sem apoio dos pés: corpo deitado sobre a barriga)."""
    pes = pes_do_corpo(g, ang)
    _, com = centro_de_massa(g, ang, powerbank_dx, powerbank_dy)
    chao, plano = escolhe_chao(g, pes, ang)
    cantos, nomes_cantos = cantos_barriga(g)
    if chao:
        pts, nomes = pes[chao], [PERNAS[l] for l in chao]
        modo = "pes"
        barriga_toca = bool(altura_sobre_plano(cantos, plano).min() < 0.0)
    else:
        pts, nomes, plano = cantos, nomes_cantos, (0.0, 0.0, cantos[0][2])
        modo = "barriga"
        barriga_toca = True
    margem, aresta, plano = margem_apoio(pts, com, plano)
    n, _, _ = _base_plano(plano)
    return {
        "modo": modo,
        "no_chao": [PERNAS[l] for l in chao],
        "margem_mm": margem,
        "aresta": None if aresta is None else "%s-%s" % (nomes[aresta[0]], nomes[aresta[1]]),
        "inclinacao_deg": math.degrees(math.acos(max(-1.0, min(1.0, n[2])))),
        "barriga_toca": barriga_toca,
    }


# ---------------------------------------------------------------- movimentos

def aplica_passo(ang, passo):
    for motor, deg in passo["set"]:
        ang[motor] = deg


def carrega_passos(caminho):
    """{(nome, apoio): [passos]} do JSON do dump_steps."""
    with open(caminho, encoding="utf-8") as f:
        d = json.load(f)
    return {(m["name"], m["apoio"]): m["steps"] for m in d["motions"]}


def normaliza_nome(s):
    s = s.strip().upper()
    return s if s.startswith("M_") else "M_" + s


def roda_motion(g, tabela, nome, apoio, antes=None, powerbank_dx=0.0, powerbank_dy=0.0):
    """Linhas {passo, pausa_ms, ...analisa_pose} de `nome` (passo 0 = pose inicial). `antes` = movimentos já feitos (mesmo apoio)."""
    if antes is None:
        antes = PRECEDENTES.get(nome, [])
    ang = angulos_pose(*(DEITADA if nome in PARTEM_DEITADOS else EM_PE))
    for a in antes:
        for passo in tabela[(a, apoio)]:
            aplica_passo(ang, passo)
    inicio = ang.copy()
    linhas = []
    r = analisa_pose(g, ang, powerbank_dx, powerbank_dy)
    r.update(passo=0, pausa_ms=None)
    linhas.append(r)
    for i, passo in enumerate(tabela[(nome, apoio)], start=1):
        aplica_passo(ang, passo)
        r = analisa_pose(g, ang, powerbank_dx, powerbank_dy)
        r.update(passo=i, pausa_ms=passo["pause_ms"])
        linhas.append(r)
    return inicio, linhas


def minimo(linhas):
    k = min(range(len(linhas)), key=lambda i: linhas[i]["margem_mm"])
    return {"passo": linhas[k]["passo"], "margem_mm": linhas[k]["margem_mm"], "aresta": linhas[k]["aresta"]}


def analisa(g, tabela, motions, apoios, antes=None, powerbank_dx=0.0, powerbank_dy=0.0):
    """Resultados agrupados: movimentos/apoios com pose inicial e passos idênticos aparecem uma vez (campo `apoios`)."""
    resultados, vistos = [], {}
    for nome in motions:
        for apoio in apoios:
            if (nome, apoio) not in tabela:
                raise KeyError("%s apoio %d não está no dump (nomes: %s)" % (
                    nome, apoio, ", ".join(sorted({n for n, _ in tabela}))))
            ant = antes if antes is not None else PRECEDENTES.get(nome, [])
            inicio, linhas = roda_motion(g, tabela, nome, apoio, ant, powerbank_dx, powerbank_dy)
            chave = (nome, tuple(inicio), json.dumps(tabela[(nome, apoio)], sort_keys=True))
            if chave in vistos:
                vistos[chave]["apoios"].append(apoio)
                continue
            res = {"motion": nome, "apoios": [apoio], "antes": list(ant), "linhas": linhas, "minimo": minimo(linhas)}
            vistos[chave] = res
            resultados.append(res)
    return resultados


# ---------------------------------------------------------------- relatório

def fmt_mm(v):
    return "  -inf" if v == -math.inf else "%+7.1f" % v


def imprime_tabela(res, g):
    alerta = g["criterios"]["margem_alerta_mm"]
    apo = ",".join(str(a) for a in res["apoios"])
    ant = (" (após %s)" % "+".join(res["antes"])) if res["antes"] else ""
    print("\n== %s  apoio %s%s  [%d passos]" % (res["motion"], apo, ant, len(res["linhas"]) - 1))
    print("passo pausa  modo     pés no chão            incl°  margem mm  pior aresta")
    for r in res["linhas"]:
        chao = " ".join(r["no_chao"]) if r["modo"] == "pes" else "(barriga)"
        marca = ""
        if r["margem_mm"] < 0:
            marca = "  <-- FORA: tomba"
        elif r["margem_mm"] < alerta:
            marca = "  <-- justa"
        print("%4s %6s  %-7s  %-21s %5.1f  %s  %s%s" % (
            "ini" if r["passo"] == 0 else r["passo"],
            "" if r["pausa_ms"] is None else r["pausa_ms"],
            r["modo"], chao, r["inclinacao_deg"], fmt_mm(r["margem_mm"]), r["aresta"] or "-", marca))


def imprime_resumo(resultados):
    print("\n== RESUMO: margem mínima por movimento/apoio (mm; negativa = CoM fora do polígono = tomba) ==")
    print("%-12s %-7s %9s  %5s  %s" % ("movimento", "apoio", "mín mm", "passo", "pior aresta"))
    for res in resultados:
        m = res["minimo"]
        print("%-12s %-7s %9s  %5s  %s" % (res["motion"], ",".join(str(a) for a in res["apoios"]),
                                          fmt_mm(m["margem_mm"]).strip(), m["passo"], m["aresta"] or "-"))


def verifica(g):
    """Compara o modelo com as 4 alturas medidas (e mostra o que o modelo diz do resto)."""
    print("Verificação da calibração (mm): modelo × medido")
    em_pe, deit = g["medido"]["em_pe"], g["medido"]["deitada"]
    pe = angulos_pose(*EM_PE)
    de = angulos_pose(*DEITADA)
    # perna do meio (quadril 0): altura do pé abaixo do acrílico = altura do acrílico em pé; joelho = tornozelo S2
    _, _, s2_pe, p_pe = fk_perna(g, 1, pe[3], pe[4], pe[5])
    _, _, s2_de, p_de = fk_perna(g, 1, de[3], de[4], de[5])
    linhas = [
        ("acrílico em pé (= pé abaixo do acrílico)", em_pe["acrilico_mm"], -p_pe[2]),
        ("'joelho' em pé", em_pe["joelho_mm"], em_pe["acrilico_mm"] + s2_pe[2]),
        ("'joelho' deitada (acrílico deitada medido)", deit["joelho_mm"], deit["acrilico_mm"] + s2_de[2]),
    ]
    for nome, med, mod in linhas:
        print("  %-58s medido %6.1f  modelo %6.1f  Δ %+5.2f" % (nome, med, mod, mod - med))
    h, _, _, p = fk_perna(g, 1, pe[3], pe[4], pe[5])
    alc = float(np.hypot(p[0] - h[0], p[1] - h[1]))
    print("  %-58s placeholder %6.1f  modelo %6.1f  Δ %+5.2f" % (
        "alcance horizontal do pé da perna do meio, em pé", g["elos"]["alcance_pe_em_pe_mm"], alc,
        alc - g["elos"]["alcance_pe_em_pe_mm"]))
    barriga = g["corpo"]["barriga_abaixo_acrilico_mm"]
    print("  folga da barriga em pé: %.1f mm; pé da perna do meio deitada: %.1f mm acima do chão (> 0 = pé no ar, barriga no chão)" % (
        em_pe["acrilico_mm"] - barriga, p_de[2] + barriga))
    ang = pe.copy()
    ang[4] = 60
    _, _, _, p_up = fk_perna(g, 1, ang[3], ang[4], ang[5])
    print("  KNEE_UP (joelho 60, tornozelo 45) ergue o pé da perna do meio %.1f mm" % (p_up[2] - p_pe[2]))
    t, i = g["_contagem"]
    print("  valores do JSON de geometria ainda placeholder: %d de %d" % (i, t))


MEDIDAS = """\
MEDIDAS que o Luiz precisa fazer (régua, paquímetro, balança) para trocar os placeholders de tools/aranha_geometria.json.
Referencial: origem = centro da face de CIMA do acrílico; x positivo = FRENTE, y positivo = ESQUERDA, z positivo = CIMA.
Em mm e g. Anote o valor, a pose (ex.: "em pé = M_SLEEP_POSE") e o lado (direita/esquerda) de cada medida.

 1. Peso da aranha pelada INTEIRA (DE0 + SMK + bateria + acrílico + as 6 patas com os 18 servos), SEM power bank, Pi e R200. Balança, em g.
 2. Peso de UMA pata inteira (3 servos + suportes), solta do corpo, em g. (O corpo sem patas = item 1 − 6 × item 2. Se não quiser
    desmontar: peso de 1 servo MG996R com o suporte e diga quantos suportes cada pata tem.)
 3. Peso do R200 com o suporte, em g. (O power bank, 356 g, e o Pi, 46 g, já estão.)
 4. Onde está o centro de massa da aranha pelada, vista de cima: coloque-a deitada (barriga no chão, M_LIE), sem patas se
    puder, equilibre o corpo sobre uma régua em pé (aresta) atravessada no corpo e anote a distância da régua ao centro do
    acrílico: uma vez para x (frente-trás) e outra para y (esquerda-direita). Diga também a altura aproximada (z) do centro:
    metade da altura da pilha DE0 + SMK + bateria, a partir da face de cima do acrílico para baixo.
 5. Posição de cada um dos 6 eixos de quadril (o parafuso/eixo central de cada servo do quadril) em relação ao centro do
    acrílico: x e y de cada um (RF, RM, RB, LF, LM, LB). Régua em cima, olhando de cima.
 6. Com TODOS os 18 servos em 0° (movimento M_ZERO, só para medir), o ângulo de cada perna vista de cima em relação à direção
    perpendicular ao corpo (0° = a perna sai reta para o lado; use o celular/transferidor numa foto de cima). Diga se
    a perna aponta para a frente ou para trás. É o ângulo de montagem do quadril.
 7. Coxa: distância horizontal, vista de cima, entre o eixo do servo do quadril e o eixo do servo do JOELHO (mm).
 8. Altura do eixo do servo do JOELHO e do eixo do servo do TORNOZELO em relação ao chão, nas duas poses: em pé (M_SLEEP_POSE)
    e deitada (M_LIE). São 4 números. Isso confirma qual ponto o Luiz chamou de "joelho" nas medidas de 18/15,5 cm e
    14,5/14 cm.
 9. Altura do eixo do servo do joelho em relação à face de cima do acrílico (abaixo = negativo), em pé.
10. Fêmur: distância entre o eixo do servo do joelho e o eixo do servo do tornozelo (mm).
11. Tíbia: distância do eixo do servo do tornozelo até a ponta do pé que encosta no chão (mm).
12. Alcance do pé em pé (M_SLEEP_POSE): distância horizontal, vista de cima, do eixo do quadril até a ponta do pé, nas 3
    patas de um lado (RF, RM, RB) — e se a ponta do pé fica mais para dentro ou para fora que o joelho.
13. Folga da barriga em pé: distância do fundo do corpo (face de baixo, onde está a DE0/bateria) até o chão, em pé e deitada
    (deitada deve dar ~0; em pé o simulador espera ~35).
14. Power bank: posição do centro dele (x, y, z) e as 3 dimensões; se passa da borda do acrílico, quanto.
15. Pi 4: posição do centro (x, y, z) e em cima de quê está montado.
16. R200 com o suporte: posição do centro (x, y, z); o simulador supõe na borda da frente e 40 mm acima do acrílico.
17. Validação do modelo (3 minutos, sem balança): com a aranha em pé, rode M_TILT_F, depois M_TILT_B (foot 65/25 da Terasic)
    e meça com o nível do celular em cima do acrílico quantos graus ele inclina; e rode M_RAISE_RF e meça a altura da ponta
    da pata RF levantada ao chão. Compare com o `incl°` e a altura que o simulador calcula.
"""


# ---------------------------------------------------------------- CLI

def lista_inteiros(s):
    return [int(x) for x in s.split(",") if x.strip()]


def principal(argv=None):
    ap = argparse.ArgumentParser(description="Simulador estático de equilíbrio dos passos da mímica (geometria PLACEHOLDER).")
    ap.add_argument("--motion", default=",".join(MOTIONS_PADRAO), help="movimentos, separados por vírgula (M_ opcional); padrão: RAISE/WAVE/LOWER")
    ap.add_argument("--apoio", default="1,2,3", help="níveis de apoio (1..3), separados por vírgula")
    ap.add_argument("--apos", help="movimentos já feitos antes (de pé + estes), separados por vírgula; 'nenhum' = de pé. Padrão: LOWER_x vem depois de WAVE/WAVE_LF")
    ap.add_argument("--powerbank-x", type=float, default=0.0, help="desloca o power bank em x (mm; + = frente)")
    ap.add_argument("--powerbank-y", type=float, default=0.0, help="desloca o power bank em y (mm; + = esquerda)")
    ap.add_argument("--resumo", action="store_true", help="só o resumo")
    ap.add_argument("--json", action="store_true", help="saída em JSON (tudo)")
    ap.add_argument("--passos", help="JSON do dump_steps (sem isso roda `make -C firmware dump-steps`)")
    ap.add_argument("--geometria", default=str(GEOMETRIA_PADRAO), help="JSON da geometria")
    ap.add_argument("--verifica", action="store_true", help="confere o modelo com as alturas medidas e sai")
    ap.add_argument("--medidas", action="store_true", help="lista as medidas que faltam e sai")
    a = ap.parse_args(argv)

    if a.medidas:
        print(MEDIDAS, end="")
        return 0
    g = carrega_geometria(a.geometria)
    if a.verifica:
        verifica(g)
        return 0

    if a.passos:
        caminho = Path(a.passos)
    else:
        caminho = PASSOS_PADRAO
        r = subprocess.run(["make", "-C", str(RAIZ / "firmware"), "-s", "dump-steps"], capture_output=True, text=True)
        if r.returncode != 0:
            sys.stderr.write(r.stdout + r.stderr)
            sys.stderr.write("equilibrio: `make -C firmware dump-steps` falhou\n")
            return 2
    tabela = carrega_passos(caminho)

    motions = [normaliza_nome(s) for s in a.motion.split(",") if s.strip()]
    antes = None
    if a.apos is not None:
        antes = [] if a.apos.strip().lower() in ("", "nenhum") else [normaliza_nome(s) for s in a.apos.split(",")]
    try:
        resultados = analisa(g, tabela, motions, lista_inteiros(a.apoio), antes, a.powerbank_x, a.powerbank_y)
    except KeyError as e:
        sys.stderr.write("equilibrio: %s\n" % e.args[0])
        return 2

    if a.json:
        for r in resultados:
            for l in r["linhas"]:
                if l["margem_mm"] == -math.inf:
                    l["margem_mm"] = None
            if r["minimo"]["margem_mm"] == -math.inf:
                r["minimo"]["margem_mm"] = None
        t, i = g["_contagem"]
        json.dump({"aviso": AVISO, "valores_placeholder": i, "valores_total": t,
                   "powerbank_dx_mm": a.powerbank_x, "powerbank_dy_mm": a.powerbank_y, "resultados": resultados},
                  sys.stdout, indent=1, ensure_ascii=False)
        print()
        return 0

    print("AVISO: " + AVISO)
    print("Passos de %s; geometria %s (%d de %d valores são placeholder). Power bank deslocado: x %+g mm, y %+g mm." % (
        caminho, a.geometria, g["_contagem"][1], g["_contagem"][0], a.powerbank_x, a.powerbank_y))
    if not a.resumo:
        for r in resultados:
            imprime_tabela(r, g)
    imprime_resumo(resultados)
    print("\n" + AVISO)
    return 0


if __name__ == "__main__":
    sys.exit(principal())
