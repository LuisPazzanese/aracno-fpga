---
data: 2026-12-14
modelo: orquestrador (Fable) + Sonnet (task: Redator, Limpeza) + Opus (reviewer)
specs: [[20-Specs/S13-enlace-gestos-e-firmware-mimica]], [[20-Specs/S14-montagem-minima-e-demo]]
---
# Sessão 2026-12-14 — encerramento: limpeza, licença MIT e README para humanos

Decisão: [[10-Decisoes/ADR-013-encerramento-open-source]] (aprovada pelo Luiz em 2026-12-14). Nenhum arquivo de `firmware/src`, `fpga/*.v` ou `pi/mimica/mimica` mudou de comportamento; o firmware na aranha continua o `0e2a49b` (md5 `fb1184e4…`).

## Feito
- Commit `21a57b8` — nome antigo do projeto trocado por `aracno-fpga` em comentários, `AUTHOR` dos componentes Qsys e specs.
- **Removido do repositório** (a história continua no `git log`):
  - `pi/mapper/` — leitor do LiDAR SLAMTEC; fora do plano desde a ADR-012.
  - `pi/r200/` — captura da R200 pelo SDK `librealsense` (profundidade); a mímica usa só a cor por V4L2.
  - `tools/equilibrio.py`, `tools/test_equilibrio.py`, `tools/aranha_geometria.json`, `tests/dump_steps.cpp` e a regra `dump-steps` do `firmware/Makefile` — simulador estático de equilíbrio com geometria não calibrada; o lab (balanço + corpo baixo) decidiu o resultado, não ele.
  - `docs/00-Inbox/_consumidas/` — notas já absorvidas pela ADR-011.
  - `docs/40-Fontes/spider-cd/` (109 arquivos do CD da Terasic, 105 apagados e 4 movidos para `terasic/`: app Linux, Android, Bluetooth, projeto Quartus, binários) e os binários do cartão em `docs/40-Fontes/spider-sd/` (só ficou `spider-symbols.txt`, citado por `30-Medicoes/dia-1.md`).
- **Terasic reduzida** a `docs/40-Fontes/terasic/` (código de referência; os manuais em texto, o esquemático da DE0-Nano-SoC e `spider-symbols.txt` ficam em `docs/40-Fontes/`, todos listados no `NOTICE.md`): `CSpider.cpp`, `CMotor.cpp`, `TERASIC_PWM_EX.v`, `PWM_Delay.v` (cópias sem alteração, só para as citações de linha do firmware e das specs) + `NOTICE.md` com o aviso de copyright e o link do CD. Comentários e specs apontam para o novo caminho. O `fpga/build.sh` deixou de copiar o projeto Quartus de dentro do repo: lê o CD da pasta apontada por `TERASIC_CD` e falha com mensagem clara se ela não existir.
- `LICENSE` MIT (2026, Luiz Pazzanese); o material da Terasic fica de fora dela, como diz o `NOTICE.md`.
- Varredura de caminhos pessoais (`/home/<usuario>`) trocados por `~` ou caminhos relativos; `.gitignore` consolida os `.venv` e `*.log`.
- **Documentação:** `README.md` reescrito para quem nunca viu o projeto (o antigo descrevia ROS, LiDAR e reconhecimento na FPGA, de antes do pivô); `docs/HANDOFF.md` reescrito como estado final; `docs/Home.md`; diário de [[50-Diario/2026-12-02-mimica-rapida-standby-danca]]; `CLAUDE.md` com o objetivo final; `sim/` e `tools/face/` marcados como legado.

## Verificado
- `make -C firmware test` → `testes ok`; `tools/cross-build.sh` → ELF 32-bit ARM estático.
- 62 testes do Pi (`unittest`) → OK.
- `git diff 0e2a49b -- firmware/src` → vazio.
- Links `.md` conferidos; `fpga/build.sh` com `TERASIC_CD` inválido → mensagem clara e exit 1.

## Pendente para humano
- Tornar o repositório público (GitHub → Settings → Danger zone), ação do Luiz.
- ~~Gravar o vídeo da demo e trocar "em breve" no README.~~ Feito no mesmo dia: <https://youtu.be/i5KNog_xmvk>.
- Confirmar a ADR-012 com Felipe e professor; pendências técnicas restantes no [[HANDOFF]] §7.

## Aprendido
- Um CD de fornecedor inteiro não deve ir para um repositório público: guardar só o que as citações precisam, com aviso, e dar o link do resto.
- README descritivo da arquitetura antiga confunde quem chega; o estado final tem de estar na primeira tela.
