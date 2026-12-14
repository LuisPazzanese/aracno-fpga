# Aviso de copyright — arquivos da Terasic

© Terasic Technologies Inc. Todos os direitos reservados.

Os 4 arquivos desta pasta vêm do CD do kit **DE0-Nano-SoC Spider** (Terasic) e estão reproduzidos **sem nenhuma alteração**:

| Arquivo | Origem no CD |
|---|---|
| `CSpider.cpp` | `DE0_NANO_SOC_SPIDER_LINUX_APP/` |
| `CMotor.cpp` | `DE0_NANO_SOC_SPIDER_LINUX_APP/` |
| `TERASIC_PWM_EX.v` | `DE0_NANO_SOC_SPIDER/ip/spider/` |
| `PWM_Delay.v` | `DE0_NANO_SOC_SPIDER/ip/spider/` |

Estão aqui **somente para referência**: o firmware deste projeto cita linhas deles nos comentários (`CSpider.cpp:564-591` = `ByeBye`, `Reset` = 537-563, `DEMO_Dance` = 680, `CMotor.cpp:132-135` = espelhamento dos motores 0-8) e as specs comparam o comportamento do PWM com `TERASIC_PWM_EX.v`.

Estes arquivos **não são cobertos pela licença MIT** do repositório (ver `LICENSE` na raiz), que vale apenas para o código original do projeto. O uso deles segue os termos da Terasic.

O CD completo (projeto Quartus, aplicativo Linux, Linux Image) está na página do produto na Terasic; o link está em [`../fontes-externas.md`](../fontes-externas.md). O `fpga/build.sh` precisa dele (variável `TERASIC_CD`).

## Outros materiais da Terasic neste repositório (referência, fora da licença MIT)

© Terasic Technologies Inc. Reproduzidos só para referência; o original está na página do produto (link em [`../fontes-externas.md`](../fontes-externas.md)).

| Arquivo | O quê |
|---|---|
| `docs/40-Fontes/de0-nano-soc-user-manual.md` | texto extraído (pdftotext) do manual do DE0-Nano-SoC |
| `docs/40-Fontes/spider-programming-guide.md` | texto extraído (pdftotext) do Programming Guide do Spider |
| `docs/40-Fontes/spider-user-manual.md` | texto extraído (pdftotext) do manual do Spider |
| `docs/40-Fontes/smk-servo-motor-card-manual.md` | texto extraído (pdftotext) do manual da Servo Motor Card |
| `docs/40-Fontes/de0-nano-soc/de0-nano-soc-schematic-revC1.pdf`, `ltc-j17-schematic.png` | esquemáticos |
| `docs/40-Fontes/spider-sd/spider-symbols.txt` | símbolos do binário `spider` do cartão SD |
