---
status: aceita
data: 2026-12-14 (Luiz aprovou explicitamente)
decide: Luiz
---
# ADR-013 — Encerramento: repositório público sob MIT, com o material da Terasic reduzido

## Contexto
- **O projeto acabou.** A demo da [[10-Decisoes/ADR-012-mimica-pose-no-pi]] funciona na aranha (testada em 2026-12-02: espelho, aceno com cada mão, dança, standby; evidência em [[20-Specs/S13-enlace-gestos-e-firmware-mimica]], [[20-Specs/S03-firmware-base-e-seguranca]] e [[20-Specs/S14-montagem-minima-e-demo]]). Falta o vídeo e o critério [LAB] da S14 de `get_throttled = 0x0` com a carga a bordo (em 2026-12-02 deu `0x50000`/`0x50005`); a frente da aranha com `--demo walk 2` não tem registro.
- **O repositório vai ficar público** para o professor poder compartilhá-lo, e não tinha licença.
- **O `README.md` descrevia a arquitetura antiga** (ROS, LiDAR e reconhecimento na FPGA, anteriores à ADR-012) e o HANDOFF parava em 2026-11-25.
- **O repositório carregava material que não é nosso e não é usado:** o CD inteiro da Terasic (app Linux, Android, Bluetooth, projeto Quartus, binários do cartão: 109 arquivos), mais código sem uso na demo final (leitor do LiDAR, captura da R200 pelo SDK, simulador estático de equilíbrio e seu programa de apoio, notas do Inbox já absorvidas pela ADR-011).
- **O firmware na aranha é o commit `0e2a49b`** (md5 `fb1184e4…`) e não pode ser invalidado: sem lab nesta etapa.

## Decisão
O repositório fica **público sob licença MIT** (código original do projeto, autor Luiz Pazzanese). O que é da Terasic é reduzido a **4 arquivos de código** (`CSpider.cpp`, `CMotor.cpp`, `TERASIC_PWM_EX.v`, `PWM_Delay.v`) em `docs/40-Fontes/terasic/`, copiados sem alteração, mais os **manuais extraídos e o esquemático** que já estavam em `docs/40-Fontes/` (manuais da DE0-Nano-SoC, do Spider e da SMK em texto, o esquemático da DE0-Nano-SoC e a lista de símbolos do app `spider`), como referência. Tudo é listado em `docs/40-Fontes/terasic/NOTICE.md`, que traz o aviso de copyright e o link do CD completo, e fica **fora da licença MIT**. O código legado (política Q-learning, rosto no display, câmera OV7670, visão na FPGA) é **mantido compilável e testado**, mas marcado como legado. **Nenhum código do firmware, da FPGA ou do Pi mudou de comportamento** neste encerramento: só comentários e caminhos.

## Alternativas descartadas
- **Manter o repositório privado** — o pedido é compartilhar com o professor e com quem quiser aprender com o projeto.
- **Publicar o CD da Terasic inteiro** — é material de terceiros sob copyright, grande e sem uso aqui; as citações de linha só precisam de 4 arquivos.
- **Apagar toda a base da Terasic** — as citações de linha do firmware e das specs ficariam sem fonte para conferir; o `fpga/build.sh` precisa do projeto original (agora pela variável `TERASIC_CD`, com o CD baixado do site da Terasic).
- **Remover também o legado (política, rosto, câmera, medula)** — compila e foi testado; a visão da `medula` até hospeda o watchdog em uso. Apagar exigiria mexer em firmware e FPGA, e portanto em lab, o que está fora desta etapa.
- **Manter o simulador de equilíbrio, o LiDAR e o SDK da R200** — o simulador era um modelo estático com geometria não calibrada que o lab superou; o LiDAR saiu do plano na ADR-012; a mímica usa só a cor da R200 por V4L2.

## Consequências
- **Removidos:** o leitor do LiDAR, a captura da R200 pelo SDK, o simulador estático de equilíbrio (e o programa de apoio dele nos testes do firmware), as notas consumidas do Inbox, o CD da Terasic (menos os 4 arquivos de código; dos 109 arquivos, 105 apagados e 4 movidos) e os binários do cartão (fica só a lista de símbolos citada pela nota `30-Medicoes/dia-1.md`). A história continua no `git log`.
- **`fpga/build.sh`** não copia mais o projeto Quartus de dentro do repositório: exige `TERASIC_CD` apontando para o CD baixado e falha com mensagem clara se faltar. O `.rbf` S11 já está no cartão da DE0, então a demo não depende disso.
- **Documentação:** `README.md` novo para um leitor sem contexto; `docs/HANDOFF.md` vira o estado final (com as pendências honestas: sessão s2 e MLP, vídeo, `--costas`, baixada cortada pela segurança, teste do watchdog com servos); `docs/Home.md` e os diários de 2026-12-02 e 2026-12-14 atualizados.
- **O binário na aranha continua válido** (`0e2a49b`, md5 `fb1184e4…`; push conferido, ver a Evidência da S13).
- **Reabre esta decisão:** pedido da Terasic para retirar o material dela; se for preciso reativar o simulador ou o LiDAR (recuperáveis pelo `git log`); se alguém quiser continuar o projeto (o HANDOFF §7 lista o que falta).
