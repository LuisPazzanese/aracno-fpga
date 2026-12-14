---
status: encerrada
origem: [[10-Decisoes/ADR-012-mimica-pose-no-pi]]
depende: [[20-Specs/S03-firmware-base-e-seguranca]], [[20-Specs/S11-medula-fpga]], [[20-Specs/S12-pose-e-gestos-no-pi]]
---
# S13 — Enlace de gestos Pi → DE0 e firmware de mímica

Encerrada em 2026-12-14 (ADR-013): estado final em HANDOFF.md

## Objetivo
A DE0 recebe do Pi, por UDP em cabo direto (IPs fixos 10.0.0.1 ↔ 10.0.0.2), o gesto reconhecido (protocolo AJG1) e a aranha o copia como um espelho — levanta a pata da frente correspondente ou acena com ela — passando sempre pela camada de segurança e com o watchdog da FPGA intacto; sem link, a pata volta ao chão e a aranha fica parada e segura. Substitui a [[20-Specs/S10-enlace-pi-de0]] (enlace de profundidade), agora `substituída`.

## Fora de escopo
- Reconhecimento do gesto (câmera, pose, classificador): [[20-Specs/S12-pose-e-gestos-no-pi]].
- Montagem física e vídeo: [[20-Specs/S14-montagem-minima-e-demo]].
- Qualquer caminho em que o link mande a aranha **andar**; a cabeça pan/tilt; o alvo da medula ([[20-Specs/S11-medula-fpga]] fica só com watchdog e PWM).
- `scp` pela rede no lugar do `tools/uart.py push` (a senha de root do Yocto não foi confirmada; melhoria opcional no passo 6 se `ssh root@10.0.0.2` entrar sem senha).
- Acrescentar `Action` ao enum (veja Fatos de entrada).

## Fatos de entrada
- **DE0** (`docs/30-Medicoes/dia-1-uart.log:279-289`, [[30-Medicoes/dia-1]]): `eth0` sobe com `udhcpc` no boot ("No lease, failing" sem cabo), `sshd` (OpenSSH) e `lighttpd` ativos; BusyBox sem evidência de `nc`. `/etc/network/interfaces` **não lido** (placa sem UART nesta sessão): `unverified — confirm first` no passo 6.
- **Firmware** (leitura do código na sessão do plano): nenhuma entrada de comando externa (só `argv`); `Cmd{action,speed}`; `Action` termina em `N_ACTIONS` e `policy.cpp:9` tem `static_assert(WEIGHTS_N_ACTIONS == N_ACTIONS)` → **não acrescentar `Action`**; usar códigos especiais como `Demo::STAND_REQUEST=0xFE`, `ZERO_REQUEST=0xFD`, `LIE_REQUEST=0xFC` (`firmware/src/app/demo.h:60-62`), tratados em `main.cpp:217-244` (viram `probe.action = CROUCH` para a segurança e disparam o `Motion`). `Spider::start(m, repeats, now)`; `MAX_STEPS=48`; `Step{n, a[18], pause_ms}`; `Builder` com `begin(pause)`, `set(leg,joint,deg)`, `foot(leg,a)`; constantes `spider.cpp:6-13`; `reset_pose` = pose em pé (`M_SLEEP_POSE`). `safety::filter` com `--no-sensors` libera tudo; com `--sensors 0x20` só a trava de tombo vale. Laço em `main.cpp:199-290`; `--max-s` em `:116,122-124`; Makefile compila `src/*/*.cpp` automaticamente; testes `tests/*.cpp` com `CHECK`. Segurança e base: [[20-Specs/S03-firmware-base-e-seguranca]].
- **Terasic `CSpider.cpp`** (`docs/40-Fontes/terasic/CSpider.cpp`): `ByeBye` (564–591) = 6 passos por ciclo: (1) LB.hip 0, RB.hip 0, LM.hip 20, RM.hip 20; (2) foot LM 45, LB 65, RM 45, RB 65; (3) RF.knee 60; (4) RF.ankle −45; (5) RF.hip 10; (6) RF.hip −30. Depois a demo chama `Reset()` (537–563; `CSpider.cpp:715-716`).
- Watchdog e PWM da FPGA: [[20-Specs/S11-medula-fpga]] (em uso; [LAB] do watchdog com servos pendente).
- `[INFERÊNCIA]` O reset_pose leva ~1,1 s a `--speed 30` (base do critério "pata no chão ≤ 3 s"); medir no lab.

## Contrato

### Protocolo (datagramas UDP, little-endian)
- **AJG1** (Pi → DE0, porta **5600**, 12 B): `b"AJG1"` + `<IBBBB` = `seq u32`, `gesture u8` (0 neutro, 1 braco_esq, 2 braco_dir, 3 oi), `conf u8` (0..100), `flags u8` (bit0 = `person_seen`), `reserved u8 = 0`. Exemplo literal: seq=1, gesto=3, conf=90, flags=1 → `41 4A 47 31 01 00 00 00 03 5A 01 00`. Emissor: ≤ 10 Hz; `seq` começa em 1 e só cresce (reinício do emissor volta a 1).
- **AJS1** (DE0 → Pi, porta **5601**, 12 B): `b"AJS1"` + `<IBBBB` = `seq u32` (= `last().seq` ecoado), `pose u8`, `motion u8` (`spider.current()`), `linked u8`, `0`. Sem peer, não envia.

### Movimentos (`firmware/src/motor/spider.h/.cpp`)
`firmware/src/motor/spider.h`: acrescentar a `Motion`, antes de `N_MOTIONS`: `M_RAISE_RF`, `M_RAISE_LF`, `M_WAVE` com comentários citando `CSpider::ByeBye` (`CSpider.cpp:564-591`). `firmware/src/motor/spider.cpp`, namespace anônimo:
- `void wave_prep(Builder& b)`: `b.begin(); b.set(LB,HIP,0); b.set(RB,HIP,0); b.set(LM,HIP,20); b.set(RM,HIP,20); b.begin(); b.foot(LM,45); b.foot(LB,65); b.foot(RM,45); b.foot(RB,65);`
- `void raise_front(Builder& b, int leg)`: `b.begin(); b.set(leg,KNEE,60); b.begin(); b.set(leg,ANKLE_J,-45);`
- `case M_RAISE_RF: wave_prep(b); raise_front(b, RF); break;` (4 passos) · `case M_RAISE_LF: wave_prep(b); raise_front(b, LF); break;` · `case M_WAVE: wave_prep(b); raise_front(b, RF); b.begin(); b.set(RF,HIP,10); b.begin(); b.set(RF,HIP,-30); break;` (6 passos = um ciclo do ByeBye; `start(M_WAVE, 3)` = `ByeBye(3)`). Voltar à pose em pé = `M_SLEEP_POSE` (já existe). Nenhum muda `last_gait_` nem a velocidade.
- `tools/log2csv.py`: `MOTIONS` ganha `'ZERO','LIE','RAISE_RF','RAISE_LF','WAVE'` na ordem do enum.
- `tests/pwm.cpp`: `build(M_RAISE_RF)` = 4 passos com exatamente as atribuições acima (motor = perna*3+junta, graus); `build(M_RAISE_LF)` igual trocando RF→LF nos passos 3–4 e idêntico nos 1–2; `build(M_WAVE)` = 6 passos, os 4 primeiros iguais ao RAISE_RF, depois `{RF.hip 10}` e `{RF.hip −30}`; o laço existente sobre todos os `Motion` cobre os limites ±90 e `MAX_STEPS`.

### Socket UDP (`firmware/src/hal/udp.h/.cpp`; não há socket no repo)
`class UdpSocket { bool open(uint16_t bind_port /*0 = sem bind*/); int recv(void* buf, int cap); /* MSG_DONTWAIT; -1 se nada */ bool send_to(uint32_t ip_be, uint16_t port, const void* buf, int n); void close(); }` com `SOCK_DGRAM`, `SO_REUSEADDR`, `fcntl O_NONBLOCK`; helper `uint32_t ipv4_from_text(const char*)` (retorna 0 se inválido). Sem alocação.

### Enlace (`firmware/src/net/gesture_link.h/.cpp`)
`struct GesturePacket { uint32_t seq; uint8_t gesture; uint8_t conf; uint8_t flags; };` `enum Gesture { G_NEUTRO=0, G_BRACO_ESQ, G_BRACO_DIR, G_OI };` `class GestureLink { bool open(uint16_t port=5600); void poll(uint32_t now_ms); bool linked(uint32_t now_ms) const; /* último pacote válido há < LINK_TIMEOUT_MS = 1000 */ const GesturePacket& last() const; uint32_t rx() const; uint32_t drops() const; bool have_peer() const; void send_status(uint8_t pose, uint8_t motion, uint8_t linked); }`.
- `poll`: no máximo **16 `recv` por ciclo**; aceita só 12 B com magic `"AJG1"`; `gesture > 3` vira `G_NEUTRO`.
- **Resincronização**: `int32_t d = (int32_t)(seq - last_seq_); if (d <= 0 && d > -100) descarta (drops_++); senão aceita e last_seq_ = seq` (cobre reinício do emissor e volta do u32).
- Guarda o endereço de origem (`recvfrom`) do último pacote válido como *peer*.
- `send_status` responde ao peer na porta **5601** com `"AJS1" + seq u32 (= last().seq ecoado) + pose + motion + linked + 0`; sem peer, não envia.

### Cérebro `Mimica` (`firmware/src/app/mimica.h`)
`class Mimica` no padrão de `Demo`: `Mimica(uint8_t speed)`; `Cmd next(const motor::Spider& sp, const net::GesturePacket& g, bool linked)`; `uint8_t pose() const` (`POSE_STAND=0, POSE_RAISED_L=1, POSE_RAISED_R=2`), **derivada de `sp.last_completed()`** (`M_RAISE_LF→RAISED_L`, `M_RAISE_RF→RAISED_R`, `M_SLEEP_POSE|M_STAND→STAND`, outro → mantém); códigos especiais `RAISE_L_REQUEST=0xFB` (→ `M_RAISE_LF`), `RAISE_R_REQUEST=0xFA` (→ `M_RAISE_RF`), `WAVE_REQUEST=0xF9` (→ `M_WAVE` ×3), `LOWER_REQUEST=0xF8` (→ `M_SLEEP_POSE`). Estado: `stood_`, `target_` (gesto estável), `cand_`/`cand_n_`/`cand_seq_` (debounce), `wave_armed_` (inicial `true`), `wave_pending_lower_`. Regras, nesta ordem, a cada ciclo:
1. Se `sp.aborted()` (tombo/trava): `stood_ = false`, `wave_pending_lower_ = false`, `wave_armed_ = true`; devolve `STOP` (o `main` faz o `wake()` escalonado). Enquanto `!stood_`: `STAND_REQUEST`; `stood_ = true` quando `sp.last_completed() == M_STAND`.
2. Gesto efetivo do pacote: `flags bit0 ? gesture : G_NEUTRO`; se `!linked` → `G_NEUTRO`. Um gesto ≠ `G_NEUTRO` só vira `target_` depois de **3 pacotes consecutivos** com o mesmo gesto, `seq` diferentes e `conf >= 60`; `G_NEUTRO` vira `target_` depois de 3 pacotes consecutivos `neutro` **sem exigir `conf`**; `!linked` vira `target_ = G_NEUTRO` na hora. Se `target_ != G_OI` → `wave_armed_ = true`.
3. Se `sp.busy()`: devolve o **código especial do movimento em curso** (`sp.current()`: `M_STAND→STAND_REQUEST`, `M_RAISE_LF→0xFB`, `M_RAISE_RF→0xFA`, `M_WAVE→0xF9`, `M_SLEEP_POSE→0xF8`; outro → `STOP`). Nunca `STOP` durante o WAVE: `STOP` faria `stop_after_cycle()` (`main.cpp:246-248`) e cortaria os 3 ciclos.
4. Se `wave_pending_lower_` e `sp.last_completed() == M_WAVE`: `LOWER_REQUEST`, `wave_pending_lower_ = false` (o `Reset()` que a Terasic sempre faz após o `ByeBye`, `CSpider.cpp:715-716`) — **antes de qualquer outro pedido**, independente do alvo.
5. **Espelho:** `G_BRACO_DIR` quer `POSE_RAISED_L`; `G_BRACO_ESQ` quer `POSE_RAISED_R`; `G_NEUTRO` e `G_OI` querem `POSE_STAND`.
6. Se `pose() != POSE_STAND` e a pose desejada é diferente: `LOWER_REQUEST`.
7. Se `pose() == POSE_STAND` e a pose desejada é `POSE_RAISED_x`: `RAISE_x_REQUEST`.
8. Se `pose() == POSE_STAND` e `target_ == G_OI` e `wave_armed_` e `!wave_pending_lower_`: `WAVE_REQUEST`, `wave_armed_ = false`, `wave_pending_lower_ = true`.
9. Senão `STOP`.

**Invariante a preservar na implementação e no teste:** a regra 4 (LOWER pendente após o WAVE) vem **antes** das regras 5–8, porque entre o fim do `M_WAVE` e o fim do `M_SLEEP_POSE` a `pose()` derivada já vale `STAND` com a RF ainda no ar.

### Desvios aceitos na revisão (passo 7, Opus)
- **`M_LOWER_LF` / `LOWER_L_REQUEST = 0xF7`** (bloqueio da 1ª revisão): o `M_SLEEP_POSE` (`CSpider::Reset`, pares (RF,LB), (RM,LM), (RB,LF)) levanta RF antes de baixar LF e deixa a aranha em 3 apoios; com a pose `RAISED_L`, toda descida (regras 4 e 6, link perdido, troca de braço) usa `M_LOWER_LF` = `reset_pose` com os pares espelhados (LF,RB), (LM,RM), (LB,RF). Com a pose `RAISED_R` e após o WAVE continua `M_SLEEP_POSE` (igual à Terasic após o `ByeBye`). `M_LOWER_LF` conta como pose em pé.
- **Resincronização:** além da regra `d <= 0 && d > -100` → descarta, qualquer `seq` é aceito quando o link já está perdido (≥ 1000 ms sem pacote válido). Sem isso, "5, 6, 7 e depois 1" seria descartado e um emissor reiniciado em < 100 pacotes deixaria o link morto. Reinício em < 1 s: recupera sozinho em ≤ 1 s.
- **Pendência do WAVE:** `wave_pending_lower_` e `wave_armed_ = false` são marcados quando o `Mimica` vê o `M_WAVE` em curso (não no pedido); o LOWER sai assim que o stepper fica ocioso. Um WAVE barrado é pedido de novo; um WAVE cortado também termina em LOWER.
- **RAISE cortado** pela segurança → LOWER do lado certo (`pending_left_`).
- **Após tombo:** "em pé" só depois de ver um `M_STAND` em curso e concluído; o alvo volta a `G_NEUTRO` e o debounce zera.

### Opção `--costas` (2026-12-02; câmera montada atrás da aranha)
Com a R200 no suporte da traseira, a pessoa vê a aranha **de costas**, e o espelho de frente fica invertido. `aracno --mimica --costas` (só vale com `--mimica`; senão `return 2`) troca o mapeamento da regra 5 e o lado do aceno; sem `--costas`, nada muda.
- `G_BRACO_DIR` → `POSE_RAISED_R` (`M_RAISE_RF`, baixa com `M_SLEEP_POSE`); `G_BRACO_ESQ` → `POSE_RAISED_L` (`M_RAISE_LF`, baixa com `M_LOWER_LF`). Visto de trás, a pata levantada fica do mesmo lado do braço da pessoa.
- `G_OI` → **`M_WAVE_LF`** ×3: o `M_WAVE` com RF→LF nos passos 3–6 (mesmos graus: os servos < 9 são espelhados no PWM, `CMotor.cpp:132-135`, `firmware/src/motor/pwm.cpp`); `wave_prep` idêntico. Depois do aceno, a regra 4 pede `LOWER_L_REQUEST` (`M_LOWER_LF`), não `M_SLEEP_POSE`. Durante o aceno o código devolvido continua `WAVE_REQUEST` (0xF9).
- `M_WAVE_LF` entra no enum `Motion` imediatamente antes de `N_MOTIONS` (os códigos antigos do AJS1 e do log não mudam); `MOTION_NAMES`, `tools/log2csv.py` e `pi/mimica/tools/gesture_send.py` atualizados.
- `[INFERÊNCIA]` A Terasic não tem ByeBye da LF; o espelho exato do balanço do quadril (10° → −30°) se confere no lab.
- Pendente (já existia, vale para `M_WAVE` também; achado da revisão Opus de 2026-12-02): se a segurança cortar o `M_SLEEP_POSE`/`M_LOWER_LF` **depois** de um aceno, `wave_pending_lower_` já foi zerado e o `inflight_` só acompanha os movimentos de levantar → a pata pode ficar no ar até o próximo gesto. Correção proposta: acompanhar também as baixadas em `inflight_` e repetir a baixada se `last_completed()` não for ela.

### Levantar e acenar rápido com "balanço" (`--apoio 1..3`; 2026-12-02 tarde; **substitui** o porte direto do ByeBye e a 1ª transferência de peso)
Histórico: o ByeBye com Pi + power bank + R200 a bordo cortava a SMK (5 quedas); a 1ª transferência de peso (5 patas de apoio reposicionadas uma por vez, commit `2b27c46`) fez o roteiro sem queda mas levava 7–9 s por movimento, a aranha pendia para o lado da pata levantada e caía depois do aceno. Pedido do Luiz: rápido, com equilíbrio síncrono. Notação: X = pata da frente que sobe; MX = meio do mesmo lado; O = outra da frente; MO = meio do outro lado; BX = trás do lado de X; BO = trás diagonal oposta.
- `prep(X)` (3 passos, só a MX): joelho 60 → quadril `HIP_F` (a MX assume o lugar de pata da frente; formulação independente do sinal do quadril) → pousa em 45. As outras 4 não se mexem.
- `lean(X, d)` (1 passo, 6 patas no chão, nenhum quadril): `LEAN_BASE = 55`: O, MX e X → 55, MO e BX → 55+d/2, BO → 55+d (corpo mais baixo com a pata no ar: alavanca do joelho ≈ 20 % menor e CoM mais baixo; a X sai aliviada) → o corpo inclina para a diagonal oposta à X, 0,3 s antes de a pata sair do chão. `--apoio` 1/2/3 → d = 8/12/16 (padrão 2). Desfeito (`unlean`) junto com o pouso.
- `raise(X)`: joelho 60; tornozelo −45 (**velocidade de passo 80**). `M_RAISE_RF/LF` = prep + lean + raise = 6 passos.
- `M_WAVE`/`M_WAVE_LF` = prep + lean + raise + 3 balanços `HIP_F±20` (40°, como a Terasic; velocidade 80) = 12 passos, `start(…, 1)`.
- `M_LOWER_RF/LF` (6 passos): quadril base + tornozelo 45 no ar (vel. 80); pousa em 45 (altura das vizinhas O e MX); `unlean`; MX volta (joelho 60 → `HIP_M` → pousa). Pose final = `reset_pose`. `M_SLEEP_POSE` inalterado.
- **Velocidade por passo:** `Step.speed` (0 = a do Spider); `issue_step` escreve `set_speed(m, …)` por atribuição. Só passos que mexem exclusivamente na X no ar usam 80; nunca pata carregada.
- Tempos medidos num harness com a rampa do IP a `--speed 30`, apoio 2: **RAISE 2,04 s, WAVE 3,70 s, LOWER 2,04 s** (eram 7,6 / 8,9 / 7,0 no lab).
- `[INFERÊNCIA]` O efeito de d no equilíbrio é pequeno no modelo estático (modelo estático de equilíbrio, não calibrado, removido no encerramento — histórico no git; dava ~1–3 mm de margem por nível com a geometria placeholder); o que mais muda o polígono é a MX avançar. Lab decide; se pender, mover o power bank para trás e/ou subir o `--apoio`.
- Pendente (Opus, já existia): corte da segurança logo após o 1º passo do LOWER deixa a X no ar até o próximo gesto (correção: acompanhar as baixadas em `inflight_`).

### Standby: dormindo até o "oi" (`--dorme-s N`, padrão 15; 0 = nunca dorme, começa em pé como antes)
- `--mimica` começa **DORMINDO**: depois do `arm_dark`, `Spider::sleep()` (ABORT nos 18, `asleep_`; nada se move; zero corrente nos servos). AJS1 `pose=3`.
- Só `G_OI` (debounce normal, `linked`) acorda → **ACORDANDO** (`pose=4`): `M_STAND` completo (dobra, levanta, testa cada pata; o fold_pose solta um servo por passo) → **ATIVA** com `wake_wave_`: acena uma vez assim que estiver em pé e ociosa, mesmo que o oi tenha parado durante o boot; link perdido durante o boot cancela o aceno. Braços não acordam.
- ATIVA: regras 1–9. `idle_ms` zera a cada pacote novo com pessoa vista e link; `idle_ms ≥ dorme_s` com pose em pé, ociosa e sem pendência → **DEITANDO** (`pose=5`): `SLEEP_REQUEST` (0xF6) → `M_LIE_DOWN` (novo, fim do enum: joelhos das 6 patas 45→90 de 5 em 5, tornozelo 45; ~0,5 s) → `sleep()` → DORMINDO (alvo, debounce e pendências zerados). Pata no ar antes disso: as regras 4/6 baixam primeiro (sem pessoa o alvo é NEUTRO).
- `wake()` dormindo só limpa `aborted_`/`fault_` (não energiza); `start()` dormindo só aceita `M_STAND`. Tombo em ATIVA/DEITANDO → ACORDANDO (levanta de novo); dormindo → fica.
- Logs: `mimica: dormindo` / `acordando (oi)` / `deitando (sem pessoa ha N s)`. `gesture_send.py`: token `sem_pessoa:N` (flags=0) e nomes das poses 3–5.
- Latência esperada do "oi" ao aceno a partir do sono: ~1 s de detecção + ~6 s de boot + 2 s de subida; gestos seguintes ~3 s.

### Aceno com lado e dança (2026-12-02 noite)
- Gestos: 0 neutro, 1 braco_esq, 2 braco_dir, **3 oi = mão direita acenando**, **4 oi_esq = mão esquerda**, **5 danca = os dois braços levantados e parados**; `gesture > 5` → NEUTRO. Espelho do aceno: `oi` → `M_WAVE_LF` (`WAVE_L_REQUEST` 0xF5), `oi_esq` → `M_WAVE` (0xF9); `--costas` inverte; trocar de mão acena de novo com a outra pata (`wave_armed_` re-arma quando o alvo muda; ao começar um aceno desarma só se o alvo atual é o oi que o gerou — bloqueio da revisão Opus). Os dois ois acordam; `danca` não.
- `M_DANCE` (29 passos, no lugar; `DEMO_Dance` da Terasic sem Rollover/andar/girar): stomp RF/LF ×2, tilt F/N/B/N, tilt R/N/L/N ×2, pulo foot 60/45 ×2, quadris hip0±10 ×2 e volta; ~8,6 s a `--speed 30`. `DANCE_REQUEST` 0xF4; regra 7b (em pé, ociosa, sem pendência, 1× por gesto); ao terminar com link → tchau `WAVE_L_REQUEST` → LOWER_L. `--demo dancar` (0xF3; M_STAND → M_DANCE → segura; após abort exige novo M_STAND). Opus APROVADO (2 ressalvas aplicadas).
- Pi: `--pessoas N` (padrão 1: 8,2 fps; 2–3: 4,0 fps); `danca` tem prioridade sobre `braco_*`; aceno de um lado vence braço parado do outro.

### Integração (`firmware/src/app/main.cpp`)
- Flag `--mimica [--port 5600]` (padrão literal; o endereço do Pi é o peer do último pacote, sem flag de IP); rejeitar `--mimica` junto com `--demo` ou `--policy` (`return 2`); `main.cpp:122` passa a `if (mode == STAND && max_s == 0 && !use_mimica) max_s = 30;` (`--mimica` sem limite de tempo); linha de uso: `--mimica [--port N]: copia gestos recebidos por UDP do Pi (S13); use --sensors 0x20`.
- Abre `GestureLink` **antes de `bridge.open()`** (falha → `return 1` com `mimica: porta 5600 ocupada/indisponível`, sem tocar no hardware).
- No ciclo: `link.poll(now_ms)` **antes** do cérebro; `desired = mimica.next(spider, link.last(), link.linked(now_ms))`.
- Os 4 códigos novos entram no mesmo bloco dos especiais (`probe.action = CROUCH`; despacho `start(M_RAISE_LF,1)`, `start(M_RAISE_RF,1)`, `start(M_WAVE,3)`, `start(M_SLEEP_POSE,1)` só com `!spider.busy()`; durante `busy` o código especial é ignorado, como o `STAND_REQUEST` já é).
- A cada 5 ciclos: `link.send_status(mimica.pose(), spider.current(), linked)`.
- Imprime `mimica: link ok` / `mimica: link perdido` nas transições e `mimica: start <nome do Motion>` a cada despacho (com `now_ms`).
- Watchdog da medula, kick e saída inalterados.

### Emissor de bancada (`pi/mimica/tools/gesture_send.py`; vai no `deploy.sh`; só stdlib; roda no Pi ou no PC)
`gesture_send.py --de0 10.0.0.2 [--port 5600] braco_dir:3 oi:2 neutro:2 …` envia o gesto a 10 Hz pelo tempo indicado (conf 90, flags 1), imprimindo os status `AJS1` recebidos na 5601 com o instante local. Para o lab sem câmera.

### Testes de host (`tests/mimica.cpp`, padrão `CHECK`)
- (a) `GestureLink` com um socket real em `127.0.0.1:56000`: pacote válido → `last()`; magic errado e 11 B → ignorados e `drops()` conta; seq 5,6,7 e depois **seq 1 aceito** (reinício); seq 7 e depois 6 **descartado**; 40 datagramas enfileirados → `poll` consome 16 por chamada; `linked()` vira falso após 1000 ms simulados; `send_status` sem peer não envia e com peer entrega `"AJS1"` com o seq ecoado.
- (b) `Mimica` com `Spider` + `FakeRegs` (extrair de `tests/pwm.cpp` para `tests/fake_regs.h` e usar nos dois) num **harness que emula o despacho do `main`**: a cada ciclo, `cmd = mimica.next(...)`; se `cmd.action` é código especial e `!spider.busy()`, `spider.start(motion correspondente, repeats, t)`; `regs.settle(); t += 20; spider.tick(t)`. Casos: levanta primeiro; `G_BRACO_DIR` ×3 → `RAISE_L_REQUEST`, depois o código `0xFB` (não `STOP`) enquanto `busy`; `G_NEUTRO` ×3 (`flags=0`, `conf=0`) → `LOWER_REQUEST`; `G_BRACO_ESQ` ×3 com pose L → `LOWER_REQUEST` e, quando `last_completed()==M_SLEEP_POSE`, `RAISE_R_REQUEST`; `G_OI` ×3 → `WAVE_REQUEST` uma vez, `0xF9` durante os 18 passos (o `Spider` completa 3 ciclos), depois `LOWER_REQUEST`, e nenhum novo WAVE enquanto `G_OI` continua; `BRACO_ESQ` → pose R, depois `G_OI` → `LOWER` e **depois `WAVE`** (acena após braço levantado); alvo muda para `BRACO_DIR` durante o WAVE → primeiro `LOWER`, só depois `RAISE_L`; `linked=false` com pose levantada → `LOWER_REQUEST`; 2 pacotes iguais + 1 diferente → nada muda; `aborted()` → `STOP` e depois `STAND_REQUEST`.

### Rede da DE0 (passo 6; orquestrador, pela UART)
1. `tools/uart.py run 'cat /etc/network/interfaces'` — `unverified — confirm first`.
2. Se tiver `iface eth0 inet dhcp`: `cp /etc/network/interfaces /etc/network/interfaces.orig` e trocar por `iface eth0 inet static` + `address 10.0.0.2` + `netmask 255.255.255.0` (sem gateway); `ifdown eth0; ifup eth0`; conferir `ifconfig eth0` = `10.0.0.2`.
3. Se o arquivo não existir ou a rede subir por outro script: não editar o boot; criar `tools/board-net.sh` que roda `ifconfig eth0 10.0.0.2 netmask 255.255.255.0 up` pela UART, e documentar que ele deve ser rodado a cada boot da placa.
4. Em todos os casos, `tools/board-net.sh status` imprime `ifconfig eth0`. Teste: do Pi, `ping -c3 10.0.0.2` com o cabo ligado Pi `eth0` ↔ DE0 RJ45.

### Revisão (passo 7)
`reviewer` (Opus) com `.claude/agents/reviewer-seguranca.md` sobre o `git diff` dos passos 4–5. Pontos obrigatórios: ângulos dentro de ±90 e pulsos 25 000–125 000; o aceno/levantar só dispara com a aranha ociosa e em pé; nenhum caminho em que o link mande a aranha andar; link perdido → pata baixa; `recv` não bloqueante e sem alocação no laço; tratamento de pacotes malformados; códigos especiais passam pela `safety.filter` como `CROUCH`. REPROVADO → correções por `task` (Sonnet) → rechecagem dos bloqueios → repetir até APROVADO.

## Critérios de aceite
- [PC] `make -C firmware clean && make -C firmware test` → `pwm/spider: 0 falhas`, `mimica: 0 falhas`, `testes ok`; as 3 mutações da Verificação 4 são acusadas.
- [PC] `tools/cross-build.sh` → `ELF 32-bit … ARM … statically linked`.
- [PC] `reviewer` (passo 7) termina com APROVADO.
- [LAB] Rede: do Pi, `ping -c3 10.0.0.2` → 0 % perda.
- [LAB] `gesture_send.py` faz a aranha levantar a pata certa (espelho: `braco_dir` → pata da frente **esquerda**; `braco_esq` → **direita**) e acenar 3× (18 passos; o status AJS1 mostra `M_WAVE` durante todo o aceno) e voltar.
- [LAB] **Link perdido com a pata no ar** (`Ctrl-C` no sender durante o último `braco_dir`): a placa imprime `mimica: link perdido` e `mimica: start M_LOWER_LF` (pata esquerda no ar; com a direita seria `M_SLEEP_POSE`) com `now_ms` **≤ 1,1 s** após o último pacote enviado, e a pata chega ao chão em **≤ 3 s** (a `--speed 30`, o `reset_pose` leva ~1,1 s).
- [LAB] Rodar o sender de novo (seq volta a 1) → a aranha obedece sem reiniciar o firmware.
- [LAB] Tempo de reação medido com o status AJS1: gesto estável → `start` do movimento (registrar).
- [LAB] `--costas`: `braco_dir` → pata da frente **direita**; `braco_esq` → **esquerda**; `oi` → acena 3× com a **esquerda** (balanço espelhado do da direita) e baixa com `M_LOWER_LF`.

## Verificação
Em `~/dev/aracno-fpga`, pelo orquestrador, ao fim de cada passo.
1. **Passos 4–5 (PC)**: `make -C firmware clean && make -C firmware test` → `pwm/spider: 0 falhas`, `mimica: 0 falhas`, `testes ok`. Mutações (restaurar depois): (a) em `M_RAISE_LF` usar `RF` → `pwm/spider` acusa; (b) debounce de 3 → 1 em `Mimica` → `mimica` acusa "2 pacotes + 1 diferente"; (c) `linked` ignorado → `mimica` acusa "link perdido → LOWER". `tools/cross-build.sh` → `ELF 32-bit … ARM … statically linked`.
2. **Passo 7**: `reviewer` termina com APROVADO.
3. **Passo 6 (LAB)**: do Pi, `ping -c3 10.0.0.2` → 0 % perda.
4. **Passo 5 (LAB, SMK ligada, bateria carregada, aranha no chão)**: placa com `./aracno --mimica --sensors 0x20 --speed 30`; do Pi, `python3 ~/mimica/tools/gesture_send.py --de0 10.0.0.2 braco_dir:3 neutro:2 braco_esq:3 oi:3 neutro:3 braco_dir:30` → a aranha levanta a pata **esquerda**, baixa, levanta a **direita**, acena 3× (18 passos; o status AJS1 mostra `M_WAVE` durante todo o aceno) e volta; durante o último `braco_dir` (pata esquerda no ar) dar `Ctrl-C` no sender → a placa imprime `mimica: link perdido` e `mimica: start M_LOWER_LF` com `now_ms` ≤ 1,1 s após o último pacote enviado (comparar com o instante impresso pelo sender) e a pata chega ao chão em ≤ 3 s. Depois rodar o sender de novo (seq volta a 1) → a aranha obedece sem reiniciar o firmware.

## Plano
Todos os passos de firmware são `núcleo` (ADR-008): servos, segurança e rede no laço; Sonnet escreve, Opus revisa; **nenhum commit de firmware antes do APROVADO do passo 7**.
4. `núcleo` — movimentos `M_RAISE_RF/M_RAISE_LF/M_WAVE`, `log2csv.py`, `tests/pwm.cpp`. Commit `firmware: movimentos de mímica M_RAISE_RF/M_RAISE_LF/M_WAVE (porte do ByeBye da Terasic)`.
5. `núcleo` — `hal/udp`, `net/gesture_link`, `app/mimica.h`, `--mimica` no `main.cpp`, `tests/mimica.cpp`, `tests/fake_regs.h`, `pi/mimica/tools/gesture_send.py`. Só depois do 4 (os dois mexem em `tests/pwm.cpp`; o 5 usa os nomes do enum do 4). Commit `firmware: --mimica — receptor UDP de gestos (AJG1), cérebro Mimica, status AJS1` + `pi: tools/gesture_send.py` (dois arquivos no mesmo commit).
6. Rede da DE0 (orquestrador, UART) — `tools/board-net.sh`. Commit `tools: board-net.sh — IP fixo 10.0.0.2 na eth0 da DE0`.
7. `núcleo` — revisão Opus dos passos 4–5 antes de qualquer commit de firmware.

## Contingências
- **`/etc/network/interfaces` da DE0 ausente/diferente** → `tools/board-net.sh` a cada boot (passo 6.3).
- **Aranha derruba a SMK ao levantar com a carga a bordo** → ver [[20-Specs/S14-montagem-minima-e-demo]].
- **Professor exige reconhecimento na FPGA** → a ADR-012 já registra que a FPGA mantém PWM/cabeça/watchdog; extensão fora deste plano: a cabeça seguir a pessoa pela medula com a profundidade da R200.

## Evidência
Pendente. Colar aqui: saída de `make -C firmware test` e das mutações; `file` do ELF cross; veredito do `reviewer`; `/etc/network/interfaces` lido (ou `board-net.sh`); `ping`; saída do `gesture_send.py` e do `--mimica` no lab (com `now_ms`); tempo de reação medido. Sem evidência, status não vira "concluída".

### [PC] 2026-11-25 — commits `6110e5d`, `a43191b`
Escrito por Sonnet (subagentes `task`); revisado por Opus (`reviewer`): **REPROVADO** (descer LF com `M_SLEEP_POSE` punha RF e LF no ar e depois 3 apoios) → `M_LOWER_LF` → **APROVADO**.
- `make -C firmware clean && make -C firmware test` → `mimica: 0 falhas`, `pwm/spider: 0 falhas`, `testes ok` (demais testes 0 falhas).
- Mutações (cópias restauradas): `M_RAISE_LF` com `RF` → `pwm/spider: 2 falhas`; debounce 3→1 → `mimica: 9 falhas` ("2 iguais + 1 diferente: nada"); `linked` ignorado → `mimica: 2 falhas` ("link perdido → LOWER_REQUEST"); `M_LOWER_LF` com a ordem original → `pwm/spider: 3 falhas`; `LOWER_REQUEST` com pose L → `mimica` acusa ("pose L baixa com M_LOWER_LF, não com M_SLEEP_POSE"); sem `stand_seen_` → `mimica: 3 falhas`. Na revisão, o Opus ainda mutou a ordem da regra 4, `STOP` durante `busy`, a pendência do WAVE, o filtro de seq, o limite de 16 `recv` e o tamanho do pacote: todas acusadas.
- `tools/cross-build.sh` → `firmware/build/aracno: ELF 32-bit LSB executable, ARM, EABI5 version 1 (SYSV), statically linked, stripped`.
- `gesture_send.py` contra um eco em 127.0.0.1: seq=1 sai como `41 4A 47 31 01 00 00 00 03 5A 01 00`.

### [LAB] 2026-11-25 — rede (passo 6) e 1ª tentativa do `--mimica`
- `tools/board-net.sh status`: `/etc/network/interfaces` tem `auto eth0` + `iface eth0 inet dhcp` → caminho 6.2. A placa tem `awk`, `mv`, `ifup`, `ifdown`. `tools/board-net.sh persist`: `iface eth0 inet static / address 10.0.0.2 / netmask 255.255.255.0`, com o original em `/etc/network/interfaces.orig`; `ifconfig eth0` → `inet addr:10.0.0.2`.
- Com o cabo Pi↔DE0: do Pi, `ping -c3 10.0.0.2` → **3/3, 0 % de perda**, rtt 0,78–1,57 ms. A DE0 mostra `UP BROADCAST RUNNING`. A internet do Pi pelo Wi-Fi continua ok. Depois de uma queda e religamento da placa, o IP fixo voltou sozinho (`ping` 2/2).
- Firmware `a43191b` (+ comentário) enviado por `tools/uart.py push`: 226 796 B, md5 `33861402…` igual ao do PC. `./aracno --mimica --demo stand` → `--mimica não combina com --demo nem --policy`.
- **Duas quedas de energia** ao iniciar `./aracno --mimica --sensors 0x20 --speed 30` (19:32 e 19:38). A DE0 era alimentada pela SMK/bateria (3 LEDs). A UART ficou muda e o `/dev/ttyUSB0` foi recriado. Na 2ª queda, **o Pi caiu junto**: ele também estava na energia da aranha. Nenhuma linha do `aracno` chegou pela UART, e o emissor não recebeu AJS1. Diagnóstico provável [INFERÊNCIA]: corte do CPLD da SMK no pico do `M_STAND` (mesma classe de 2026-10-29). **Não é falha do `--mimica`**: o firmware nem chegou a imprimir.

### [LAB] 2026-11-25 ~19:55 — `--mimica` na placa com servos, aranha **no chão**, outra bateria
O Pi ficou fora do ar depois das quedas, então o emissor rodou **na própria DE0**: um script perl de ~15 linhas, sem módulos (`socket(S,2,2,0)`, AJG1 `pack('V C C C C')`, 10 Hz para `127.0.0.1:5600`). O caminho de rede, debounce, link e despacho é o mesmo; só o peer é `127.0.0.1`, e o AJS1 vai para a 5601 local, onde ninguém escuta. Comando: `./aracno --mimica --sensors 0x20 --speed 30 --max-s 62`; emissor 1 `braco_dir:3 neutro:2 braco_esq:3 oi:3 neutro:4 braco_dir:8` (seq 1–230), pausa de 5 s, emissor 2 `neutro:2 braco_esq:4 neutro:4` (seq **1**–100). Log da placa (`aracno rev=d4705ea`, conteúdo de `a43191b`):
```
mimica: start M_STAND t=400771
[412751 ms] mimica: link ok
mimica: start M_RAISE_LF t=412951      <- braco_dir (espelho), 200 ms = 3 pacotes
mimica: start M_LOWER_LF t=415951      <- neutro
mimica: start M_RAISE_RF t=417951      <- braco_esq
mimica: start M_SLEEP_POSE t=420971    <- oi: baixa a RF primeiro
mimica: start M_WAVE t=422951          <- aceno x3 (4,3 s)
mimica: start M_SLEEP_POSE t=427271    <- regra 4 (Reset após o ByeBye)
mimica: start M_RAISE_LF t=429251      <- braco_dir
[436691 ms] mimica: link perdido
mimica: start M_LOWER_LF t=436691      <- emissor parou com a LF no ar
[440791 ms] mimica: link ok             <- emissor reiniciado em seq 1: aceito
mimica: start M_RAISE_RF t=443011
mimica: start M_SLEEP_POSE t=447011
[451711 ms] mimica: link perdido
tempo máximo atingido
ciclos=3100 periodo nominal=20000 us p50=20000 us p99=20000 us max=20025 us timeouts_passo=0 erros_i2c=0
```
- **Link perdido:** o emissor 1 durou 23 s (`t=…710` → `…733`) a partir do `link ok` em 412751, então o último pacote saiu em ≈ 435,7 s. `link perdido` + `start M_LOWER_LF` em 436691, **≈ 0,95 s** depois (critério ≤ 1,1 s: **ok**).
- **Visual (Luiz):** levantou; a 1ª pata a subir foi a da frente **esquerda**; depois a **direita**; **acenou 3×** com a direita e baixou; no fim a esquerda **baixou sozinha** quando o emissor parou, em "uns 2 segundos" (critério ≤ 3 s: **ok**). Nenhuma vez as duas dianteiras ficaram no ar; sem trancos. Aranha no chão, com outra bateria; sem queda de energia.

### [LAB] 2026-11-25 ~20:01 — comandada pelo Pi pelo cabo (AJS1 recebido no Pi)
Pi de volta na fonte própria (`get_throttled=0x0`); `ping 10.0.0.2` 2/2. A placa rodou `./aracno --mimica --sensors 0x20 --speed 30 --max-s 68` e o Pi rodou `python3 ~/mimica/tools/gesture_send.py --de0 10.0.0.2 braco_dir:3 neutro:2 braco_esq:3 oi:3 neutro:4 braco_dir:8`. Status recebido no Pi (trecho):
```
20:01:04.730 gesto=braco_dir por 3.0 s
20:01:04.771 AJS1 seq=1 pose=em_pe motion=M_NONE linked=1
20:01:04.971 AJS1 seq=3 pose=em_pe motion=M_RAISE_LF linked=1
20:01:06.571 AJS1 seq=19 pose=pata_esq_no_ar motion=M_NONE linked=1
20:01:07.731 gesto=neutro por 2.0 s
20:01:07.971 AJS1 seq=33 pose=pata_esq_no_ar motion=M_LOWER_LF linked=1
20:01:09.731 gesto=braco_esq por 3.0 s
20:01:09.971 AJS1 seq=53 pose=em_pe motion=M_RAISE_RF linked=1
20:01:11.571 AJS1 seq=69 pose=pata_dir_no_ar motion=M_NONE linked=1
20:01:12.471 AJS1 seq=78 pose=pata_dir_no_ar motion=M_NONE linked=1   <- último status
20:01:12.731 gesto=oi por 3.0 s
```
- **AJS1 ok:** chega no Pi pela 5601 a 10 Hz (a cada 5 ciclos), com o `seq` ecoado e `pose`/`motion`/`linked` coerentes com o roteiro.
- **Tempo de reação** (mudança de gesto no Pi → `motion` novo no AJS1): **~240 ms** nas três transições = debounce de 3 pacotes (200 ms) + até 100 ms do período do status. Um `RAISE` leva ~1,6 s até a pose ser confirmada (`pata_*_no_ar`).
- **Corte de energia** logo depois do `oi` (12,7 s), quando a aranha começou a baixar a RF (`M_SLEEP_POSE`): **LED WARN vermelho na SMK** (Luiz), DE0 reiniciou, Pi continuou de pé (fonte própria). Na tentativa anterior (20:00), a placa reiniciou já no `M_STAND`. A bateria usada às 19:55, que fez o roteiro inteiro, não aguentou mais 2 rodadas.
- **S13 [LAB]:** espelho, aceno, link perdido → `M_LOWER_LF` ≤ 1,1 s, pata no chão ≤ 3 s e reinício do emissor (19:55, emissor na placa), AJS1 e tempo de reação (20:01, emissor no Pi): **todos observados**. Falta um roteiro **inteiro** comandado pelo Pi com bateria cheia, que é o mesmo da demo (S14).

### [PC] 2026-12-02 — `--costas` e `M_WAVE_LF`
Escrito por Sonnet (`task`); revisado por Opus (`reviewer`): **APROVADO**, sem bloqueios.
- `make -C firmware clean && make -C firmware test` → `mimica: 0 falhas`, `pwm/spider: 0 falhas`, `testes ok`; testes antigos inalterados (só o harness `Rig` ganhou `costas=false` por padrão).
- Mutações (restauradas): em costas `BRACO_DIR → POSE_RAISED_L` → `mimica: 15 falhas`; `M_WAVE_LF` com RF → `pwm/spider: 6 falhas`; LOWER após o `M_WAVE_LF` virando `LOWER_REQUEST` → `mimica: 11 falhas`.
- O `make test` não recompilava o teste quando só um header mudava (a regra de link usava `$^`, que levava os headers ao `g++` e estragava o `.d`): corrigido em `firmware/Makefile` (`$< $(HOSTOBJ)`).
- `tools/cross-build.sh` → `ELF 32-bit LSB executable, ARM, EABI5 version 1 (SYSV), statically linked, stripped`.

### [LAB] 2026-12-02 — mímica ao vivo com a câmera (sem `--costas`)
Placa `./aracno --mimica --sensors 0x20 --speed 30 --max-s 300` (`rev=d4705ea`); Pi `run.py --preview 8080 --classifier rules --rotate 180` (R200 de ponta-cabeça no berço, cabo pelo rasgo). **Luiz: "levantou os braços certinho, e deu oi!"** — primeira vez com a pessoa na frente da câmera, sem emissor de bancada. Status no Pi: `braco_dir` → `M_SLEEP_POSE` (troca de pose), `neutro` → `M_WAVE` em curso.
- Durante um aceno a **DE0 reiniciou** (UART mostrou o boot; `ping 10.0.0.2` voltou; o `aracno` não estava mais rodando). O Pi continuou exibindo o último status (`M_WAVE`, `linked=1`) — o `run.py` não marca o status como velho. Causa provável `[INFERÊNCIA]`: sobrecarga das 5 patas de apoio com Pi + R200 + power bank a bordo ("ficou muito pesado quando ela levantou a pata", Luiz) e bateria com 2 de 4 LEDs. Mais 4 quedas no aceno no mesmo dia (uma com `--costas`, `M_WAVE_LF`). Pi com `get_throttled=0x50000`/`0x50005` (subtensão).

### [LAB] 2026-12-02 ~16:09 — transferência de peso (`2b27c46`, `--apoio 2`), roteiro inteiro sem queda
Bateria trocada (a anterior com 2 LEDs aguentou o `M_RAISE_LF` parada com a pata no ar). Placa `./aracno --mimica --sensors 0x20 --speed 30 --apoio 2 --max-s 150`; Pi `python3 ~/mimica/tools/gesture_send.py --de0 10.0.0.2 braco_dir:12 neutro:12 oi:15 neutro:12`. AJS1 no Pi (mudanças):
```
16:09:20.327 gesto=braco_dir por 12.0 s
16:09:20.562 AJS1 seq=3 pose=em_pe motion=M_RAISE_LF linked=1
16:09:28.162 AJS1 seq=79 pose=pata_esq_no_ar motion=M_NONE linked=1
16:09:32.327 gesto=neutro por 12.0 s
16:09:32.562 AJS1 seq=123 pose=pata_esq_no_ar motion=M_LOWER_LF linked=1
16:09:39.662 AJS1 seq=194 pose=em_pe motion=M_NONE linked=1
16:09:44.328 gesto=oi por 15.0 s
16:09:44.562 AJS1 seq=243 pose=em_pe motion=M_WAVE linked=1
16:09:53.463 AJS1 seq=332 pose=em_pe motion=M_LOWER_RF linked=1
16:10:00.463 AJS1 seq=402 pose=em_pe motion=M_NONE linked=1
```
- Tempos medidos: RAISE 7,6 s; LOWER_LF 7,1 s; WAVE 8,9 s; LOWER_RF 7,0 s (estimativas: 7,4 / 7,0 / 8,7 / 7,0). Reação ~235 ms.
- **Placa viva até o fim** (status até 16:10:11; `aracno` rodando depois). Primeiro aceno completo do dia sem queda, com a carga a bordo.

### [LAB] 2026-12-02 17:10 — mímica rápida + standby (`e970543`), bancada
`./aracno --mimica --sensors 0x20 --speed 30 --apoio 2`; Pi `gesture_send.py oi:4 neutro:14 braco_dir:6 neutro:6 sem_pessoa:22`. AJS1: `dormindo` → (oi) `acordando M_STAND` 17:10:20.2 → `em_pe M_WAVE` 26.2 (boot 6,0 s; aceno de boot) → `M_LOWER_RF` 29.9 (WAVE 3,7 s) → ocioso 31.9 (LOWER 2,0 s) → (braco_dir) `M_RAISE_LF` 38.2 → `pata_esq_no_ar` 40.3 (**RAISE 2,1 s**) → **DE0 reiniciou às 41.1**, parada com a LF no ar (o WAVE, com a pata no ar ~2,5 s, passou). Hipótese: > 65 W com 5 patas a joelho 45 → `LEAN_BASE = 55` (`a4b50aa`).

### [LAB] 2026-12-02 ~17:30–17:45 — com a câmera, corpo baixo (`a4b50aa`), 15 min sem queda
Pi `run.py --preview 8080 --classifier rules --rotate 180` (6 fps com 1 pessoa; com `num_poses=3` caía a 3 fps → padrão voltou a 1). Log da placa: 9 acenos (`M_WAVE` 3,8 s + `M_LOWER_RF` 2,1 s cada), **`M_RAISE_LF` segurado 4,6 s sem corte** (834030→838650), link perdido ao parar o Pi → 15 s → `M_LIE_DOWN` → `servos desligados` → `dormindo`; `max-s` 900 atingido com **45 000 ciclos, p99 20 000 µs, 0 timeouts**. Placa viva do início ao fim.
- Luiz: a aranha acenava só com a pata direita (por desenho); pedido de espelho por mão → `3d5f270` (oi = mão direita → LF; `oi_esq` = 4 → RF). **Luiz, 17:55: "funcionou! acenou com as duas patas."** Pendente: medir a latência oi → aceno com a câmera (esperado ~1 s + 6 s de boot).

### [PC] 2026-12-02 — firmware enviado à placa (conferido pelo orquestrador)
`python3 tools/uart.py push firmware/build/aracno /home/root/aracno`: `3d5f270` → md5 `a4eb5bc0641d964469d2e11891d72941` ok; **`0e2a49b` → 234988 bytes, md5 `fb1184e41453944e7d551349cb1d4387` ok** (binário que ficou na aranha; o `d5f1a83` seguinte só mudou o Pi).
