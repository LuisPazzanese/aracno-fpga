---
status: aceita
data: 2026-11-25 (Luiz aprovou o plano "mimica-pivo", que cria esta ADR; Felipe e professor pendentes)
decide: Luiz (Felipe e professor pendentes)
substitui (parte): [[10-Decisoes/ADR-011-pi-ros-visao-na-fpga]] (reconhecimento na FPGA, ROS 2, quadros pela ponte LW; o LiDAR era só proposta)
---
# ADR-012 — Mímica: pose e gestos no Pi, a aranha copia a pessoa

## Contexto
- **Demo mais simples e apresentável.** O caminho da ADR-011 (quadros da R200 pela Ethernet, cópia pela ponte LW, reconhecimento na FPGA, ROS 2 no Pi) ainda não produz um comportamento visível: a S10 ficou em rascunho e a visão da medula (S11) não tem consumidor. Uma aranha que copia gestos de uma pessoa é compreensível em segundos num vídeo.
- **A ADR-011 previa reabrir** "se o professor quiser o reconhecimento no Pi" ([[10-Decisoes/ADR-011-pi-ros-visao-na-fpga]], Consequências). O pedido do pivô vem do Luiz; Felipe e professor ainda não confirmaram.
- **O Pi roda pose.** Ubuntu 24.04, Python 3.12, 4 núcleos, R200 em `/dev/video4` YUYV 640×480 ([[30-Medicoes/2026-11-06-raspberry-pi-4]]); o PyPI tem `mediapipe==0.10.18` com wheel `cp312 manylinux2014_aarch64` e o modelo `pose_landmarker_lite.task` (5,78 MB) é público.
- **A DE0 já tem rede.** `eth0` sobe no boot com `udhcpc`, `sshd` e `lighttpd` ativos ([[30-Medicoes/dia-1-uart.log]], linhas 279–289).
- **A Terasic já tem o aceno.** `CSpider::ByeBye` (`docs/40-Fontes/spider-cd/DE0_NANO_SOC_SPIDER_LINUX_APP/CSpider.cpp:564-591`) levanta a pata da frente direita e acena; a demo da Terasic chama `Reset()` depois (`CSpider.cpp:715-716`).

## Decisão
A R200 no Pi 4 alimenta um modelo de pose (MediaPipe Pose Landmarker lite) e um classificador de gestos treinado por nós; o Pi envia o gesto por UDP à DE0 (cabo direto, IPs fixos); a DE0 decide e executa os movimentos com a camada de segurança e o watchdog da FPGA; a aranha espelha a pessoa.

```mermaid
flowchart LR
  R200["RealSense R200"] -->|"USB 3.0 (V4L2, cor 640×480)"| Pi["Raspberry Pi 4<br/>pose + classificador de gestos<br/>preview MJPEG :8080"]
  Pi -->|"UDP 5600: AJG1 (gesto, conf, seq)"| ARM["DE0 ARM / Linux 3.13<br/>aracno --mimica (laço 50 Hz, segurança)"]
  ARM -->|"UDP 5601: AJS1 (pose, movimento, link)"| Pi
  ARM -->|ponte LW| FPGA["FPGA<br/>PWM, cabeça, watchdog (S11)"]
  FPGA -->|PWM| Servos["18 servos"]
```

**Continua da ADR-011:** Pi em cima da aranha com bateria própria; R200 em USB 3.0 no Pi; a DE0 decide e move; sem o Pi a aranha fica parada e segura; a FPGA mantém PWM, cabeça e watchdog de servos (S11).

## Alternativas descartadas
- **Reconhecimento na FPGA (ADR-011):** a DE0 não tem câmera (R200 só USB 3.0, DE0 só USB 2.0), e o custo de levar quadros pela ponte LW e treinar/sintetizar uma rede para a FPGA é alto para uma demo de gestos.
- **ROS 2 no Pi:** sem ganho para um datagrama de 12 B por quadro; mais uma pilha para instalar e manter.
- **LiDAR Mapper:** peso, limite de ±3° de inclinação no mapeamento, e não participa da mímica. A proposta do acréscimo da ADR-011 fica sem efeito; a ADR-003 continua valendo para SLAM.

## Consequências
- **Specs:** S10 (enlace de profundidade) **substituída** pela [[20-Specs/S13-enlace-gestos-e-firmware-mimica]]. S11 **suspensa**: watchdog e caminho PWM continuam em uso; a visão da medula fica sem uso; o [LAB] do watchdog com servos continua pendente. Specs novas: [[20-Specs/S12-pose-e-gestos-no-pi]] (IA no Pi), [[20-Specs/S13-enlace-gestos-e-firmware-mimica]] (protocolo AJG1/AJS1, movimentos e cérebro `Mimica`), [[20-Specs/S14-montagem-minima-e-demo]].
- **Firmware:** três movimentos novos (`M_RAISE_RF`, `M_RAISE_LF`, `M_WAVE`, porte do `ByeBye`), receptor UDP não bloqueante e modo `--mimica`. Nenhuma `Action` nova (a política continua com `N_ACTIONS` fixo); os pedidos usam códigos especiais como os da `Demo`.
- **IA:** além da política de decisão (ADR-005), um classificador de gestos pequeno (MLP 38→32→4) treinado no PC com gravações nossas e inferido no Pi.
- **Hardware:** a cabeça pan/tilt não entra na demo. Montagem mínima: velcro e um suporte impresso para a R200.
- **Reabre esta decisão:** se o professor exigir o reconhecimento na FPGA (extensão possível: a cabeça seguir a pessoa pela medula com a profundidade da R200); se a pose no Pi ficar abaixo de ~5 quadros/s mesmo com as contingências da S12.
