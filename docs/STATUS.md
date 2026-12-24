# Estado do port

Medido em 24/12/2026: Ryzen 7 5700X3D, RTX 5070, Windows 11, janela de 1280x720, entrada roteirizada (`MC3_INPUT`).

## Verificado

- Vídeos de abertura, tela de título, criação e carga de perfil, menu principal, compra do carro, garagem (ver e gerenciar veículos).
- Início da primeira corrida da carreira em San Diego (até uns 13 s), cidade no Tokyo Challenge e cidade no Arcade.
- D3D12, D3D11 e Vulkan desenham a mesma corrida sem diferença visível nas fotos.
- Velocidade certa: o relógio da corrida anda 4,0 s a cada 4 s reais.
- Som: o medidor do Windows mostra sinal saindo do jogo. Ninguém avaliou a qualidade de ouvido.
- 5 minutos em Tokyo sem travar, com saída limpa. O carro ficou parado depois de bater em uma parede, então isso mostra
  estabilidade, não cobertura do mapa.
- Compilação do zero em pasta separada.

## Desempenho

| Situação | FPS | Trabalho por quadro (mediana) | 99% |
| --- | --- | --- | --- |
| Menus | 30,00 | 2,2 a 3,1 ms | 5 a 6 ms |
| Corrida, três renderizadores | 30,00 | 4,1 a 5,0 ms | 7 a 8 ms |
| Tokyo, 75 a 300 s | 30,00 | 1,7 a 3,3 ms | 4 a 6 ms |

O orçamento é de 33,3 ms. Há engasgos nas trocas de tela: cerca de 260 ms, 550 ms ao carregar uma corrida, e até 1,2 s na carga do
perfil com três cópias do jogo abertas ao mesmo tempo.

## Não verificado

- Comparação lado a lado com um Xbox ou emulador. A fidelidade foi julgada só pelas fotos do port.
- Teclado e controle físicos. O teste com teclas reais não valeu: a janela do jogo não ficou em primeiro plano.
- Corrida completa, Atlanta e Detroit, motos, polícia, oficina de personalização, replay, editor de corridas, tela dividida.
- System link e Xbox Live. Jogar direto da ISO. Sessões de horas. Outras GPUs.
- MSAA, HDR, resoluções altas e troca de texturas com este jogo.

## Limitações conhecidas

- O runtime não reproduz 4 dos blocos de efeito do processador de som (aviso `dsound: ... not reproduced` no log).
- `tools/dave.py`: um caractere desconhecido (código 48) em 6 nomes de três cutscenes.

## Correções feitas no SDK (`sdk/`, base em `sdk/UPSTREAM_COMMIT`)

| Problema | Causa | Arquivo |
| --- | --- | --- |
| Veículos invisíveis | shaders apagados cedo; faltava contar referências e preencher os campos do device | `runtime/xdk/d3d8.cpp` |
| Mancha branca em volta dos carros | misturas com sinal (`ADDSIGNED`, `REVSUBTRACTSIGNED`) desconhecidas; agora em duas passadas | `runtime/xdk/d3d8.cpp`, `runtime/gpu/` |
| Jogo a 2x a velocidade | intervalo de apresentação de 2 vblanks ignorado | `runtime/xdk/d3d8.cpp`, `runtime/app/main.cpp` |
| Falha ao iniciar a rede | versão devolvida pelo `WSAStartup` | `runtime/xdk/xnet.cpp` |

Também: `XBE_VERBOSE` e `XBE_PERF`. No jogo: hook na leitura do contador de som em `config/game.toml` e a consulta de volume em
`src/game/files.cpp`.
