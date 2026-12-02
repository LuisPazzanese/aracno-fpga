// Suporte da RealSense R200 para a aranha (ADR-012, S14).
// Ponte de dois pés (M3) nos furos do acrílico + travessa + berço em U inclinado.
//
// Eixos (montagem): X = largura da aranha (a R200 fica com o lado longo ao longo de X),
//                   Y = frente da aranha (a R200 olha para +Y), Z = para cima.
// Origem: no meio dos dois pés, no chão do acrílico (z = 0), y = 0 no centro dos pés.
//
// ORIENTAÇÃO DE IMPRESSÃO (sem suporte): PARA_IMPRESSAO = true (padrão) já exporta a peça
// deitada com a face de trás (y mínimo) na mesa. A ponte vira só o contorno de cada camada
// (os dois pés e a travessa são camadas; nada fica em balanço) e o berço sobe em camadas.
// Para ver a peça na posição de montagem: openscad -D 'PARA_IMPRESSAO=false' ...
// PLA, 4 perímetros, 30 % de preenchimento, camada 0,2 mm.

PARA_IMPRESSAO = true;

// ---- Furos do acrílico (M3) ------------------------------------------------
// Duas medidas do Luiz com paquímetro (2026-11-26) discordam um pouco:
//  (a) vão interno entre as bordas dos furos do acrílico = 59 mm, furos Ø4 mm → 59 + 4 = 63 mm centro a centro;
//  (b) acrílico com 70,5 mm de largura e 2,5 mm da borda até a borda de cada furo → 70,5 − 2×(2,5 + 2) = 61,5 mm.
// (a) é leitura direta do paquímetro e tende a ser mais confiável que (b), que soma 3 medidas. 62,5 mm fica a no
// máximo 0,5 mm do centro a centro real nos dois casos: desalinhamento ≤ 0,25 mm por furo se (a), ≤ 0,5 mm se (b),
// dentro da folga de ~0,8 mm por furo ((3,6 − 3,0)/2 + (4,0 − 3,0)/2, furo da peça + furo do acrílico + M3).
// A 1ª impressão com 60 mm (régua, 2026-11-25) não alinhou; ela mediu 56,5 mm de vão (modelo: 56,6) → escala certa.
FURO_DIST   = 62.5;
FURO_D      = 3.6;    // furo passante M3: 3,0 + folga maior, porque furo impresso sai menor que o modelado
CABECA_D    = 6.6;    // furo largo para a cabeça do parafuso M3 (cilíndrica 5,5 + folga) e a chave
OMBRO       = 4;      // altura do ombro de apoio da cabeça, medida a partir do chão (z)
// Parafuso M3 de baixo para cima? Não: a cabeça fica no ombro, DENTRO do pé, acessada de cima
// pelo furo largo (que atravessa a travessa e o berço); porca M3 embaixo do acrílico.
// Comprimento ≈ OMBRO + acrílico (3 mm) + porca (2,4 mm) ≈ M3x12; M3x16 sobra com folga.

// ---- Ponte ------------------------------------------------------------------
PE_ALTURA   = 25;     // altura dos pés (z do topo da travessa)
PE_L        = 12;     // largura de cada pé (ao longo de X)
PE_P        = 16;     // profundidade dos pés e da travessa (ao longo de Y)
TRAV_E      = 8;      // espessura da travessa (ao longo de Z)
REFORCO     = 6;      // cantoneira a 45° entre pé e travessa

// ---- R200 (medido pelo Luiz em 2026-11-25: 13 × 2 × 1 cm) ------------------
R200_L      = 130;    // comprimento (lado longo, ao longo de X)
R200_W      = 20;     // altura (lado curto, vertical)
R200_H      = 10;     // espessura (eixo óptico, ao longo de Y)
FOLGA       = 0.6;    // folga total somada às três medidas

// ---- Berço -------------------------------------------------------------------
TILT        = 10;     // graus: a R200 aponta para cima (anula a altura do suporte)
PAREDE      = 3;      // parede das pontas do berço
PAREDE_ALT  = 14;     // altura das paredes (a R200 tem 20; as lentes ficam livres no topo)
FRENTE_X    = 2;      // quanto as paredes/piso passam da face frontal da R200
DZ          = 2;      // sobe o piso do berço para que ele fique acima da travessa em todo y
DY          = 1.6;    // desloca o berço para frente: parede de trás ≥ 3 mm no topo
// Rasgo do cabo USB: o Luiz viu o cabo sair na ponta direita. "dir" = ponta +X, vista de trás da câmera
// (atrás da aranha, olhando para a frente). Se o lado sair trocado, gire a R200 180° no berço e use --rotate 180.
CABO_LADO   = "dir";  // "tras" (rasgo na parede de trás), "dir", "esq" (rasgo na parede da ponta) ou "nenhum"
CABO_X      = 40;     // posição do rasgo de trás ao longo de X, a partir do centro (+ = direita)
CABO_W      = 14;     // largura do rasgo

// ---- derivadas ---------------------------------------------------------------
PL = R200_L + FOLGA;
PH = R200_H + FOLGA;
YB = -PE_P/2;                    // plano de trás da peça (face na mesa ao imprimir)
XB = FURO_DIST/2 + PE_L/2;       // meia largura da ponte
$fn = 48;

module perfil_ponte() {  // plano XZ
    for (s = [-1, 1]) translate([s*FURO_DIST/2 - PE_L/2, 0]) square([PE_L, PE_ALTURA]);
    translate([-XB, PE_ALTURA - TRAV_E]) square([2*XB, TRAV_E]);
    // cantoneiras internas
    for (s = [-1, 1])
        polygon([[s*(FURO_DIST/2 - PE_L/2), PE_ALTURA - TRAV_E],
                 [s*(FURO_DIST/2 - PE_L/2 - REFORCO), PE_ALTURA - TRAV_E],
                 [s*(FURO_DIST/2 - PE_L/2), PE_ALTURA - TRAV_E - REFORCO]]);
}

module ponte() {  // extrudada de y = -PE_P/2 até +PE_P/2
    translate([0, PE_P/2, 0]) rotate([90, 0, 0]) linear_extrude(PE_P) perfil_ponte();
}

module berco() {
    intersection() {
        translate([0, DY, PE_ALTURA + DZ]) rotate([TILT, 0, 0])
        difference() {
            // bloco externo: desce 40 mm (cortado em z = PE_ALTURA abaixo) para fundir com a travessa
            translate([-PL/2 - PAREDE, -50, -40])
                cube([PL + 2*PAREDE, 50 + PH/2 + FRENTE_X, 40 + PAREDE_ALT]);
            // cavidade da R200: aberta em cima e na frente
            translate([-PL/2, -PH/2, 0]) cube([PL, PH + FRENTE_X + 1, 100]);
            // rasgo do cabo
            if (CABO_LADO == "tras")
                translate([CABO_X - CABO_W/2, -60, 1]) cube([CABO_W, 60 - PH/2 + 0.01, 100]);
            if (CABO_LADO == "dir")
                translate([PL/2 - 0.01, -PH/2 + 1, 1]) cube([PAREDE + 1, CABO_W, 100]);
            if (CABO_LADO == "esq")
                translate([-PL/2 - PAREDE - 1, -PH/2 + 1, 1]) cube([PAREDE + 1, CABO_W, 100]);
        }
        // limites: sobre a travessa (z) e na face de trás (y)
        translate([-200, YB, PE_ALTURA]) cube([400, 200, 200]);
    }
}

module peca() {
    difference() {
        union() { ponte(); berco(); }
        for (s = [-1, 1]) translate([s*FURO_DIST/2, 0, 0]) {
            translate([0, 0, -1]) cylinder(d = FURO_D, h = OMBRO + 2);
            translate([0, 0, OMBRO]) cylinder(d = CABECA_D, h = PE_ALTURA + 100);
        }
    }
}

if (PARA_IMPRESSAO)
    translate([0, 0, 0]) rotate([90, 0, 0]) translate([0, -YB, 0]) peca();  // y mínimo → z = 0
else
    peca();
